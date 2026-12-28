// SPDX-License-Identifier: GPL-3.0-or-later
// Kraous Hold SKSE plugin (KraousHold.dll). Copyright (C) 2026 Kraous
//
// This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty
// of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License along with this program (the file LICENSE).
// If not, see <https://www.gnu.org/licenses/>.
//
// Kraous Hold - what the plugin listens to. Every handler hands off to the game's main thread, except the station
// activation (see KHCraft.h: the loan must be in the player's inventory before the crafting menu is created).
#pragma once

namespace KH::Sinks
{
	template <class E, class Fn>
	class FnSink final : public RE::BSTEventSink<E>
	{
	public:
		explicit FnSink(Fn a_fn) :
			fn(std::move(a_fn)) {}
		RE::BSEventNotifyControl ProcessEvent(const E* e, RE::BSTEventSource<E>*) override
		{
			if (e && F.ok) fn(*e);
			return RE::BSEventNotifyControl::kContinue;
		}

	private:
		Fn fn;
	};
	template <class E, class Fn>
	RE::BSTEventSink<E>* Make(Fn a_fn) { return new FnSink<E, Fn>(std::move(a_fn)); }   // lives for the whole session

	inline void Register()
	{
		auto holder = RE::ScriptEventSourceHolder::GetSingleton();
		if (!holder) return;

		// a doorway was activated / a crafting station is being used
		holder->AddEventSink(Make<RE::TESActivateEvent>([](const RE::TESActivateEvent& e) {
			if (!e.objectActivated || !e.actionRef || !e.actionRef->IsPlayerRef()) return;
			const auto base = e.objectActivated->GetBaseObject();
			if (!base) return;
			if (F.exitDoor && e.objectActivated.get() == F.exitDoor) {   // v0.4.5: the vault's door
				Task([]() { Place::LeaveVault(); });
				return;
			}
			if (const auto kind = Place::KindOfBase(base); kind != Place::Kind::kNone) {
				Task([kind, h = e.objectActivated->CreateRefHandle()]() { Door::OnActivated(kind, h); });
			} else if (const auto furn = base->As<RE::TESFurniture>(); furn && Craft::IsStation(furn)) {
				const GateLock gate("a crafting station");   // v0.4.5: the one handler that works at once (KHCore.h, Gate)
				Craft::OnStationActivated(furn);   // now, not next frame: before the crafting menu is built
			}
		}));

		// the carried strongbox / urn was dropped into the world
		holder->AddEventSink(Make<RE::TESContainerChangedEvent>([](const RE::TESContainerChangedEvent& e) {
			if (e.oldContainer != kPlayerRefID || e.newContainer != 0) return;
			const auto kind = F.strongboxItem && e.baseObj == F.strongboxItem->GetFormID() ? Place::Kind::kStrongbox :
			                  F.urnItem && e.baseObj == F.urnItem->GetFormID()             ? Place::Kind::kUrn :
			                                                                                 Place::Kind::kNone;
			if (kind == Place::Kind::kNone) return;
			if (Place::IsOwnRemoval(e.itemCount)) return;   // v0.4.9: our own RemoveItem of a carried token (KHPlace.h DestroyCarried), not a drop
			// v0.4.1: the FormID the reference has right now travels along (a second way to find the item, and a fact for the log)
			RE::FormID idNow = 0;
			if (const auto ref = e.reference.get()) idNow = ref->GetFormID();
			SKSE::log::debug("drop: the player dropped {} x {:08X} (the event's reference {:08X} is {:08X} now)", e.itemCount, e.baseObj, e.reference.native_handle(), idNow);
			Task([kind, h = e.reference, idNow, n = e.itemCount]() { Place::OnDropped(kind, h, idNow, n); });
		}));

		// Call the Hold was cast; v0.4.8: or Kraous's Wardrobe
		holder->AddEventSink(Make<RE::TESSpellCastEvent>([](const RE::TESSpellCastEvent& e) {
			if (!e.object || !e.object->IsPlayerRef()) return;
			if (F.power && e.spell == F.power->GetFormID()) {
				Task([]() { Place::OnPowerCast(); });
			} else if (F.wardrobe && e.spell == F.wardrobe->GetFormID()) {
				Task([]() { Menu::OpenWardrobe(); });
			}
		}));

		// the player got up from a station
		holder->AddEventSink(Make<RE::TESFurnitureEvent>([](const RE::TESFurnitureEvent& e) {
			if (!e.actor || !e.actor->IsPlayerRef() || e.type.get() != RE::TESFurnitureEvent::FurnitureEventType::kExit) return;
			Task([]() { Craft::OnPlayerLeftFurniture(); });
		}));

		// the crafting menu opened / closed; a vault's container menu opened / closed
		if (auto ui = RE::UI::GetSingleton()) {
			ui->AddEventSink(Make<RE::MenuOpenCloseEvent>([](const RE::MenuOpenCloseEvent& e) {
				if (e.menuName == RE::CraftingMenu::MENU_NAME) {
					Task([opening = e.opening]() {
						Craft::OnCraftingMenu(opening);
						if (!opening) Racks::Notice();   // v0.5.0: a worn outfit piece that was tempered or enchanted just now is known as it is
					});
				} else if (e.menuName == RE::ContainerMenu::MENU_NAME) {
					Task([opening = e.opening]() { Menu::OnContainerMenu(opening); });
				}
			}));
		}

		// a book was read: Kraous's Ledger teaches Call the Hold
		if (auto books = RE::BooksRead::GetEventSource()) {
			books->AddEventSink(Make<RE::BooksRead::Event>([](const RE::BooksRead::Event& e) {
				if (!e.book || e.book != F.ledger) return;
				Task([]() { Place::OnBookRead(F.ledger); });
			}));
		}

		// OStim scenes (mod events sent by OStim's DLL: numArg = thread id, the player's thread is 0)
		if (auto mods = SKSE::GetModCallbackEventSource()) {
			mods->AddEventSink(Make<SKSE::ModCallbackEvent>([](const SKSE::ModCallbackEvent& e) {
				if (e.numArg != 0.0f) return;
				const std::string_view name = e.eventName.c_str() ? e.eventName.c_str() : "";
				const bool start = name == "ostim_thread_start"sv;
				if (!start && name != "ostim_thread_end"sv) return;
				Task([start]() {
					RT.ostimScene = start;
					SKSE::log::info("OStim: the player's scene {}", start ? "started - the Hold is closed" : "ended");
				});
			}));
		}
		SKSE::log::info("listeners registered");
	}

	// twice a second on the main thread
	inline void Tick()
	{
		Menu::Tick();   // also at the main menu: settings changed there are saved
		const auto pc = RE::PlayerCharacter::GetSingleton();
		// v0.4.0: "is the player's 3D there" is read from the reference's own data, so that no engine call runs before the
		// known answers (Place::SelfCheck) have been asked; SelfCheck comes first and may switch the plugin off.
		if (!F.ok || !pc || !pc->loadedData || !pc->loadedData->data3D) return;
		Place::SelfCheck();
		if (!F.ok) return;
		Craft::Tick();
		Place::Tick();
		if (!F.ok) return;
		if (!(ST.flags & kFlagLedgerRead) && F.power && pc->HasSpell(F.power)) {   // Kraous's Ledger was read
			ST.flags |= kFlagLedgerRead;
			SKSE::log::info("ledger: Call the Hold learned");
			Emit(KraousHoldAPI::kLedgerRead);
		}
		Place::GrantWardrobe();   // v0.4.8: one HasSpell until this save's player has it; a save from before v0.4.8 gains it here
	}

	// v0.4.5 (code review, finding 5): at most ONE tick waits in SKSE's queue. Up to v0.4.4 the thread queued one every half second
	// whether or not the last had run, so a 40 second load screen ended with about 80 ticks in one frame.
	inline std::atomic<bool> tickQueued{ false };

	inline void StartTicker()
	{
		if (RT.ticker) return;
		RT.ticker = true;
		std::thread([]() {
			for (;;) {
				std::this_thread::sleep_for(500ms);
				if (!tickQueued.exchange(true)) TaskThatCanWait([]() { Tick(); }, &tickQueued);   // v0.4.7: a tick that finds the lock taken is skipped (KHCore.h)
			}
		}).detach();
	}
}
