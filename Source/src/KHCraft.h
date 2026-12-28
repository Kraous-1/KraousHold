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
// Kraous Hold - crafting from storage, method A (the loan).
// When the player uses a crafting station, the materials THAT station can use are moved from the lending vaults to the
// player (checked moves, no messages) and written in a loan ledger. When the crafting menu closes, each lent item goes
// back: the lesser of what was lent and what the player now has. An item is always on the player or in a vault.
//
// Timing (differs from the master doc's "on menu open", on purpose): the loan starts when the player ACTIVATES the
// station, before the crafting menu exists, because the menu builds its recipe list as it is created - materials that
// arrive after that would not be listed. Opening a crafting menu without a station (portable crafting) is the fallback:
// the loan then starts on menu open.
//
// The ledger is also written to the co-save and settled on load, so a save made between "sat down" and "menu open"
// cannot strand a loan. Losing the ledger never loses an item: the items are simply on the player.
#pragma once

namespace KH::Craft
{
	struct Line   // 'KHLN' element
	{
		RE::FormID    id{ 0 };
		std::uint32_t cat{ 0 };     // the vault it came from
		std::int32_t  count{ 0 };
	};
	static_assert(sizeof(Line) == 12);

	struct Loan
	{
		bool              active{ false };
		bool              sawMenu{ false };
		Clock::time_point since{};
		std::uint32_t     station{ 0 };
		std::vector<Line> lines;
	};
	inline Loan loan;

	using Station = KraousHoldAPI::Station;
	using Bench = RE::TESFurniture::WorkBenchData::BenchType;

	inline bool IsStation(const RE::TESFurniture* a_furn) { return a_furn && a_furn->workBenchData.benchType.get() != Bench::kNone; }

	inline Station StationOf(const RE::TESFurniture* a_furn)
	{
		switch (a_furn->workBenchData.benchType.get()) {
		case Bench::kAlchemy:
		case Bench::kAlchemyExperiment:
			return Station::kAlchemy;
		case Bench::kEnchanting:
		case Bench::kEnchantingExperiment:
			return Station::kEnchanting;
		case Bench::kSmithingWeapon:
			return Station::kSharpeningWheel;
		case Bench::kSmithingArmor:
			return Station::kArmorTable;
		default:
			break;
		}
		if (a_furn->HasKeywordString("CraftingSmithingForge"sv) || a_furn->HasKeywordString("CraftingSmithingSkyforge"sv)) return Station::kForge;
		if (a_furn->HasKeywordString("CraftingSmelter"sv)) return Station::kSmelter;
		if (a_furn->HasKeywordString("CraftingTanningRack"sv)) return Station::kTanningRack;
		if (a_furn->HasKeywordString("CraftingCookpot"sv)) return Station::kCooking;
		if (a_furn->HasKeywordString("BYOHCraftingOven"sv)) return Station::kOven;
		if (a_furn->HasKeywordString("BYOHCarpenterTable"sv) || a_furn->HasKeywordString("isCarpenterWorkbench"sv)) return Station::kCarpenter;
		return Station::kOther;
	}

	// Gives every lent item back (the lesser of lent / on the player now). Never blocked: a loan must always be settled.
	inline void Return(const char* a_why)
	{
		if (!loan.active && loan.lines.empty()) return;
		auto pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !pc) return;   // not possible now; the ledger is kept (and saved) for the next chance
		int back = 0, used = 0;
		for (const auto& line : loan.lines) {
			auto obj = RE::TESForm::LookupByID<RE::TESBoundObject>(line.id);
			if (!obj || line.cat >= static_cast<std::uint32_t>(kCatCount) || !F.vault[line.cat]) {
				SKSE::log::warn("craft: {:08X} x {} cannot go back (item or vault missing) - it stays on the player", line.id, line.count);
				continue;
			}
			const int have = CountOf(pc, obj);
			const int want = (std::min<int>)(line.count, have);
			used += line.count - want;
			if (want <= 0 || ObjectDeny(obj) != Deny::kNone) continue;
			const auto m = MoveUnits(pc, F.vault[line.cat], obj, want, Pick{ false, !S.protectFavorites }, "craft return");
			back += m.count;
			if (!m.ok) break;   // halted: whatever was not returned is on the player
		}
		SKSE::log::info("craft: loan settled ({}): {} items back in the Hold, {} used at the station", a_why, back, used);
		loan = Loan{};
	}

	inline bool Start(const RE::TESFurniture* a_furn, const char* a_how)
	{
		if (!S.craftFromStorage || !IsStation(a_furn)) return false;
		if (loan.active) return false;                 // one loan at a time (the same station activated twice)
		if (!loan.lines.empty()) Return("stale ledger");
		if (Blocked() != Block::kNone) return false;   // combat, OStim scene, halted, ESP missing
		auto pc = RE::PlayerCharacter::GetSingleton();

		std::unordered_set<RE::TESBoundObject*> need;
		bool ingredients = false, soulGems = false;
		switch (a_furn->workBenchData.benchType.get()) {
		case Bench::kCreateObject:
		case Bench::kSmithingWeapon:
		case Bench::kSmithingArmor:
			for (const auto& [keyword, set] : Recipes::byBench)
				if (a_furn->HasKeyword(keyword)) need.insert(set.begin(), set.end());
			break;
		case Bench::kAlchemy:
		case Bench::kAlchemyExperiment:
			ingredients = true;
			break;
		case Bench::kEnchanting:
		case Bench::kEnchantingExperiment:
			soulGems = true;
			break;
		default:
			return false;
		}

		loan = Loan{};
		loan.since = Clock::now();
		loan.station = static_cast<std::uint32_t>(StationOf(a_furn));
		int total = 0;
		bool ok = true;
		for (int c = 0; c < kCatCount && ok; ++c) {
			if (!S.lend[c] || !MayLend(c) || !F.vault[c]) continue;   // v0.6.0: Enchanted, Keepsakes and To Be Sold never lend, whatever settings.json says
			for (const auto& v : ViewAll(F.vault[c])) {
				const bool wanted = need.contains(v.obj) || (ingredients && v.obj->Is(RE::FormType::Ingredient)) || (soulGems && v.obj->IsSoulGem());
				if (!wanted || ObjectDeny(v.obj) != Deny::kNone || v.AnyQuest()) continue;   // what could not be returned is never lent
				const auto m = MoveUnits(F.vault[c], pc, v.obj, v.total, Pick{ true, true }, "craft loan");
				if (m.count > 0) {
					loan.lines.push_back(Line{ v.obj->GetFormID(), static_cast<std::uint32_t>(c), m.count });
					total += m.count;
				}
				if (!m.ok) {
					ok = false;
					break;
				}
			}
		}
		loan.active = !loan.lines.empty();
		SKSE::log::info("craft: loan started ({}, station {}): {} items in {} stacks lent", a_how, loan.station, total, loan.lines.size());
		if (loan.active) Emit(KraousHoldAPI::kCraftLoan, KraousHoldAPI::Source::kNone, loan.station, static_cast<std::uint32_t>(total));
		return loan.active;
	}

	// ---- triggers (all on the main thread)
	inline void OnStationActivated(const RE::TESFurniture* a_furn)
	{
		// only when the player is on their feet: pressing Activate again to get up must not start a new loan
		const auto pc = RE::PlayerCharacter::GetSingleton();
		if (pc && pc->AsActorState()->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal) Start(a_furn, "station used");
	}

	inline void OnCraftingMenu(bool a_opening)
	{
		if (a_opening) {
			if (loan.active) {
				loan.sawMenu = true;
				return;
			}
			// no station was activated (portable crafting): lend now, from the menu's own station
			const auto ui = RE::UI::GetSingleton();
			const auto menu = ui ? ui->GetMenu<RE::CraftingMenu>() : nullptr;
			const auto sub = menu ? menu->GetCraftingSubMenu() : nullptr;
			if (sub && sub->furniture && Start(sub->furniture, "menu opened without a station")) {
				loan.sawMenu = true;
				SKSE::log::info("craft: late loan - if lent materials are missing from the list, close and reopen the menu");
			}
		} else {
			Return("menu closed");
		}
	}

	inline void OnPlayerLeftFurniture()
	{
		const auto ui = RE::UI::GetSingleton();
		if (loan.active && !(ui && ui->IsMenuOpen(RE::CraftingMenu::MENU_NAME))) Return("left the station");
	}

	// watchdog, twice a second: a loan whose menu never opened (station busy, activation refused) goes back
	inline void Tick()
	{
		if (!loan.active) return;
		const auto ui = RE::UI::GetSingleton();
		if (ui && ui->IsMenuOpen(RE::CraftingMenu::MENU_NAME)) {
			loan.sawMenu = true;
			return;
		}
		const auto pc = RE::PlayerCharacter::GetSingleton();
		const auto age = Clock::now() - loan.since;
		if (loan.sawMenu) {
			Return("menu gone");
		} else if (age > 3s && pc && pc->AsActorState()->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal) {
			Return("the menu never opened");
		} else if (age > 30s) {
			Return("timeout");
		}
	}
}
