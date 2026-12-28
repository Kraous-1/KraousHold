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
// Kraous Hold - menus (build step 2), through SKSE Menu Framework (required; checked against 3.14.0.0 = Dear ImGui 1.90.8).
//   - the storage dialogue: a window opened by a doorway (Echo, strongbox) - Autosort, Search, Armor Racks, the 13 vaults,
//     Pack up; and the urn's small menu (Unburden / Pack up)
//   - the config pages in the framework's own menu: Settings, Sorting rules, Armor Racks and locks, Protected plugins, Maintenance
//
// THREADS: the framework calls the Render functions on the RENDER thread. Nothing here touches the game from a Render
// function. They only read `snap` (a copy of what the UI shows, rebuilt on the game's main thread by Refresh) and `ui`,
// both under `lock`, and send every action to the main thread with Task(). All Do...() functions run on the main thread.
//
// Only the ImGui functions listed in Load() are used. Each is looked up by name in SKSEMenuFramework.dll; the names were
// checked against the export table of 3.14.0.0 (saved in _backup\toolchain\SKSEMenuFramework_3.14.0.0_exports.txt) and the
// signatures against the framework's public header (cimgui 1.90.8). If one is missing the menus stay off and the log says which.
#pragma once

#include <cstdarg>
#include <mutex>

namespace KH::Menu
{
	// ------------------------------------------------------------------ the framework's functions
	struct ImVec2
	{
		float x{ 0.0f }, y{ 0.0f };
	};
	using RenderFn = void(__stdcall*)();
	struct WinIface   // what AddWindow returns (3.10+): open flag, and "send input to this window"
	{
		std::atomic<bool> isOpen;
		std::atomic<bool> blockInput;
	};

	struct Api
	{
		void (*addSectionItem)(const char*, RenderFn){ nullptr };
		WinIface* (*addWindow)(RenderFn){ nullptr };
		bool (*begin)(const char*, bool*, int){ nullptr };
		void (*end)(){ nullptr };
		void (*setNextWindowPos)(ImVec2, int, ImVec2){ nullptr };
		void (*setNextWindowSizeConstraints)(ImVec2, ImVec2, void*, void*){ nullptr };
		void (*setNextWindowBgAlpha)(float){ nullptr };
		void (*setNextWindowFocus)(){ nullptr };
		void (*setWindowFontScale)(float){ nullptr };
		void* (*getMainViewport)(){ nullptr };
		bool (*selectable)(const char*, bool, int, ImVec2){ nullptr };
		bool (*button)(const char*, ImVec2){ nullptr };
		bool (*checkbox)(const char*, bool*){ nullptr };
		bool (*sliderInt)(const char*, int*, int, int, const char*, int){ nullptr };
		bool (*inputTextWithHint)(const char*, const char*, char*, std::size_t, int, void*, void*){ nullptr };
		void (*sameLine)(float, float){ nullptr };
		void (*separator)(){ nullptr };
		void (*separatorText)(const char*){ nullptr };
		void (*spacing)(){ nullptr };
		void (*textWrappedV)(const char*, va_list){ nullptr };
		void (*textDisabledV)(const char*, va_list){ nullptr };
		void (*setTooltipV)(const char*, va_list){ nullptr };
		bool (*isItemHovered)(int){ nullptr };
		bool (*isItemActive)(){ nullptr };
		void (*setKeyboardFocusHere)(int){ nullptr };
		void (*navShowHighlight)(){ nullptr };   // v0.4.8: igNavRestoreHighlightAfterMove; OPTIONAL (null = not called)
		bool (*isKeyPressed)(int, bool){ nullptr };
		void (*pushID)(int){ nullptr };
		void (*popID)(){ nullptr };
		bool (*beginChild)(const char*, ImVec2, int, int){ nullptr };
		void (*endChild)(){ nullptr };
		void (*indent)(float){ nullptr };
		void (*unindent)(float){ nullptr };
		void (*setNextItemWidth)(float){ nullptr };
		bool (*collapsingHeader)(const char*, int){ nullptr };
		bool ok{ false };
	};
	inline Api G;

	// Dear ImGui key numbers. 526 / 634 are 1.90.8's (SKSE Menu Framework 3.14). v0.4.0: at start-up the two keys are looked up
	// BY NAME in the framework's own ImGui (igGetKeyName), because later ImGui versions insert keys and the numbers shift
	// (SKSE Menu Framework 3.18+, needed on Skyrim 1.7, may carry one). Written once at kDataLoaded, read by the render thread after.
	inline int keyEscape = 526;                 // ImGuiKey_Escape
	inline int keyGamepadB = 634;               // ImGuiKey_GamepadFaceRight
	constexpr int kWinFlags = 1 | 2 | 4 | 32 | 64 | 256;   // no title bar / resize / move / collapse, auto height, no saved settings
	constexpr int kCondAlways = 1;
	constexpr int kSliderClamp = 0x10;          // ImGuiSliderFlags_AlwaysClamp
	constexpr int kChildBorder = 1;             // ImGuiChildFlags_Border

	// v0.4.0: B / Esc by name, asked once on the render thread at the storage window's first frame (ImGui is certainly up then).
	// Only named keys (512 and up) are asked, and never past 655: every Dear ImGui since 1.87 has names there.
	inline const char* (*getKeyName)(int){ nullptr };
	inline std::string logWhere;   // the full path of KraousHold.log, for the Maintenance page (set once at kDataLoaded)
	inline void ResolveKeys()
	{
		static bool done = false;
		if (done) return;
		done = true;
		int esc = -1, padB = -1;
		for (int k = 512; getKeyName && k <= 655 && (esc < 0 || padB < 0); ++k) {
			const char* n = getKeyName(k);
			if (!n) continue;
			if (esc < 0 && std::strcmp(n, "Escape") == 0) esc = k;
			if (padB < 0 && std::strcmp(n, "GamepadFaceRight") == 0) padB = k;
		}
		if (esc >= 0 && padB >= 0) {
			keyEscape = esc;
			keyGamepadB = padB;
			SKSE::log::debug("menu: keys by name: Escape = {}, GamepadFaceRight (B) = {}{}", esc, padB,
				esc == 526 && padB == 634 ? " (the Dear ImGui 1.90.8 numbers)" : " (not the 1.90.8 numbers: this Dear ImGui numbers its keys differently)");
		} else {
			SKSE::log::warn("menu: the framework did not name the Escape / B keys (found {} / {}) - using the Dear ImGui 1.90.8 numbers 526 / 634", esc, padB);
		}
	}

	inline void Text(void (*a_fn)(const char*, va_list), const char* a_fmt, ...)
	{
		va_list args;
		va_start(args, a_fmt);
		a_fn(a_fmt, args);
		va_end(args);
	}
	inline void Wrapped(const std::string& s) { Text(G.textWrappedV, "%s", s.c_str()); }
	inline void Dim(const std::string& s) { Text(G.textDisabledV, "%s", s.c_str()); }
	inline void Tip(const char* a_text)
	{
		if (G.isItemHovered(0)) Text(G.setTooltipV, "%s", a_text);
	}

	// ------------------------------------------------------------------ what the UI shows (a copy; built on the main thread)
	struct GearRow   // armor and jewelry the player carries: for the lock list
	{
		RE::FormID  id{ 0 };
		std::string name;
		bool        worn{ false };
		bool        locked{ false };
		bool        fav{ false };
	};
	struct InvRow   // what the player carries: for the rule pickers
	{
		RE::FormID  id{ 0 };
		std::string name;
		std::string key;   // "Plugin.esp|0x00ABCD"
		int         cat{ 0 };
		int         count{ 0 };
		bool        made{ false };   // v0.4.7: made in game (a brewed potion): it has no plugin to name, so a rule for it goes by name
	};
	struct HitRow
	{
		RE::FormID  id{ 0 };
		std::string name;
		int         count{ 0 };
		int         cat{ -1 };
		int         rack{ -1 };
	};
	struct Snap
	{
		bool        inGame{ false };    // a save is loaded and Kraous Hold.esp is complete
		bool        halted{ false };
		bool        echoOut{ false };
		bool        scene{ false };
		int         summonsLeft{ 0 };
		int         summonLimit{ 3 };
		int         racks{ kRackStart };
		int         rackMax{ kRackMax };   // v0.4.2: racks in the loaded ESP (30; 20 with an older ESP)
		std::array<int, kCatCount> vaultCount{};
		std::array<bool, kCatCount> vaultThere{};   // v0.6.0: the loaded ESP has this vault (one from before v0.6.0 has only the old thirteen)
		std::array<int, kRackMax>  rackCount{};
		std::array<std::string, kRackMax> rackTitle;    // v0.4.1: what a rack is called in the menus (Racks::Title)
		std::array<std::string, kRackMax> rackCustom;   // v0.4.1: the name the player gave it ("" = automatic)
		// v0.5.0: outfits (KHRacks.h); v0.5.1: every rack has its own list, and a piece can be in several
		int                                wornRack{ -1 };   // the rack whose outfit is being worn (0-based), or -1
		std::array<Racks::Tally, kRackMax> outfit;           // per rack: its list, and where the pieces are now
		std::vector<std::string>          keepName;     // v0.4.1: per "keep on you" line, the item's name ("" = not one item)
		std::array<std::vector<std::string>, kCatCount> excName;   // v0.4.1: the same per exception
		std::vector<GearRow> gear;
		std::vector<InvRow>  inv;
		std::vector<std::pair<RE::FormID, std::string>> locked;
		Settings             s;
		Rules                r;
		std::vector<HitRow>  hits;
		std::string          hitQuery;
		std::string          status;    // the last action's result
		std::string          configNote;   // v0.4.7: a config file could not be read (KHCore.h KeepBadCopy)
	};

	enum class Page
	{
		kMain,
		kSearch,
		kRacks,
		kRack,
		kUrn
	};
	struct UiState
	{
		Page                page{ Page::kMain };
		std::uint32_t       serial{ 0 };      // bumps on every page change: the new page focuses its first entry
		Place::Kind         source{ Place::Kind::kNone };
		bool                wardrobe{ false };   // v0.4.8: opened by Kraous's Wardrobe: the rack pages only, no doorway
		RE::ObjectRefHandle door;
		int                 rack{ 0 };
		int                 ask{ 0 };          // v0.5.1: the rack page asked "press again" (1 = save here instead, 2 = forget)
		std::uint32_t       askSerial{ 0 };    //         ... on this visit of the page
		Clock::time_point   askAt{};           //         ... at this moment (it holds for 5 s)
		int                 selectedHit{ -1 };
		Clock::time_point   openedAt{};
	};

	inline std::mutex        lock;   // guards snap and ui
	inline Snap              snap;
	inline UiState           ui;
	inline std::atomic<int>  pendingSettings{ 0 };   // settings edits on their way to the main thread
	inline std::atomic<bool> refreshQueued{ false };
	inline std::atomic<bool> confirmReturn{ false };   // v0.4.7: Maintenance, "Really bring everything back?" is up (cleared on load)
	inline std::atomic<long long> lastRefreshMs{ 0 };

	struct Reopen   // a vault's container menu opened from the dialogue: the doorway it belongs to, until that menu closes
	{
		bool                active{ false };
		bool                comeBack{ false };  // v0.4.1: the dialogue returns when the vault closes (settings); the lid waits either way
		bool                sawMenu{ false };   // the container menu really opened
		Clock::time_point   since{};
		Place::Kind         source{ Place::Kind::kNone };
		RE::ObjectRefHandle door;
	};
	inline Reopen reopen;   // main thread only

	// v0.4.1: the lid. Open while the Hold's menus are busy at a doorway (the dialogue, or a vault opened from it); shut after.
	// Main thread only. Place::Lid::Play does nothing for a doorway without a lid (the urn) or without loaded 3D.
	inline RE::ObjectRefHandle lidDoor;
	inline WinIface*           window{ nullptr };

	// v0.4.4: the dialogue that waits for its lid. The Hold's window pauses the game, and a paused game does not move a lid: in
	// v0.4.3 the lid was started with the menu, stood still while the menu was up and opened and shut in one go afterwards (Kraous,
	// 2026-12-14 15:57). So the lid opens first, in the running game, and the window shows when the opening sequence is over.
	struct PendingOpen
	{
		bool                active{ false };
		std::uint32_t       id{ 0 };
		Place::Kind         kind{ Place::Kind::kNone };
		RE::ObjectRefHandle door;
	};
	inline PendingOpen pendingOpen;   // main thread only

	// returns the seconds the lid needs to open if it was started just now; 0 = no wait (open already, no lid, animation off)
	inline float LidOpen(RE::ObjectRefHandle a_door)
	{
		if (lidDoor && lidDoor != a_door) {
			if (const auto old = lidDoor.get()) Place::Lid::Play(old.get(), false);
		}
		lidDoor = a_door;
		float wait = 0.0f;
		if (const auto door = a_door.get()) Place::Lid::Play(door.get(), true, &wait);
		return wait;
	}

	inline void LidSettle()   // shut it once neither the dialogue nor a vault opened from it is up
	{
		if (!lidDoor) return;
		if ((window && window->isOpen.load()) || reopen.active || pendingOpen.active) return;
		if (const auto door = lidDoor.get()) Place::Lid::Play(door.get(), false);
		lidDoor.reset();
	}

	struct MenuScope   // marks "this action was started from a menu": the controls-locked fallback does not apply
	{
		MenuScope() { RT.menuAction = true; }
		~MenuScope() { RT.menuAction = false; }
	};

	inline long long NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

	// ------------------------------------------------------------------ main thread: build the snapshot
	inline void Refresh()
	{
		refreshQueued.store(false);
		lastRefreshMs.store(NowMs());
		Snap n;
		n.s = S;
		n.r = RL;
		n.halted = RT.halted;
		n.configNote = KH::configNote;   // v0.4.7
		n.scene = RT.ostimScene;
		n.summonLimit = S.SummonLimit();
		n.racks = F.ok ? RacksOpen() : static_cast<int>((std::min)(ST.racksUnlocked, static_cast<std::uint32_t>(kRackMax)));
		n.rackMax = F.ok ? F.rackCount : kRackMax;
		const auto pc = RE::PlayerCharacter::GetSingleton();
		n.inGame = F.ok && pc && pc->loadedData && pc->loadedData->data3D;   // v0.4.0: read from the reference's own data (no engine call)
		if (n.inGame) {
			n.summonsLeft = Place::SummonsLeft();
			n.echoOut = Place::EchoIsOut();
			auto total = [](RE::TESObjectREFR* a_ref) {
				int t = 0;
				for (const auto& v : ViewAll(a_ref)) t += v.total;
				return t;
			};
			for (int c = 0; c < kCatCount; ++c) {
				n.vaultThere[c] = F.vault[c] != nullptr;   // v0.6.0
				n.vaultCount[c] = total(F.vault[c]);
			}
			for (int r = 0; r < kRackMax; ++r) n.rackCount[r] = r < n.racks ? total(F.rack[r]) : 0;
			for (int r = 0; r < n.racks; ++r) n.rackTitle[r] = Racks::Title(r);   // v0.4.1
			n.wornRack = Racks::WornRack();   // v0.5.0: outfits
			{   // v0.5.1: every rack's list, looked up against the player and the racks (read once)
				const auto where = Racks::Look(pc);
				for (int r = 0; r < n.racks && r < kRackMax; ++r) n.outfit[r] = Racks::TallyOf(r, where);
			}
			for (const auto& v : ViewAll(pc)) {
				const auto deny = ObjectDeny(v.obj);
				if (deny != Deny::kNone && deny != Deny::kLocked && deny != Deny::kUnique) continue;   // never offered: keys, gold, body items...
				const int cat = Categorize(v.obj);
				n.inv.push_back(InvRow{ v.obj->GetFormID(), NameOf(v.obj), FormKey(v.obj), cat, v.total, v.obj->IsDynamicForm() });
				if (v.obj->IsArmor()) {
					GearRow g{ v.obj->GetFormID(), NameOf(v.obj), false, deny == Deny::kLocked, false };
					for (const auto& i : v.insts) {
						g.worn = g.worn || i.worn;
						g.fav = g.fav || i.fav;
					}
					n.gear.push_back(std::move(g));
				}
			}
			std::sort(n.inv.begin(), n.inv.end(), [](const InvRow& a, const InvRow& b) { return a.name < b.name; });
			std::sort(n.gear.begin(), n.gear.end(), [](const GearRow& a, const GearRow& b) { return a.worn != b.worn ? a.worn : a.name < b.name; });
		}
		// v0.4.1: names for the menus
		for (int r = 0; r < kRackMax; ++r) {
			if (n.rackTitle[r].empty()) n.rackTitle[r] = !RackNames[r].empty() ? RackNames[r] : std::format("Armor Rack {}", r + 1);
			n.rackCustom[r] = RackNames[r];
		}
		const auto itemName = [](const Matcher& m) {
			const auto form = (m.kind == Matcher::Kind::kForm || m.kind == Matcher::Kind::kEditorID) && m.formID ? RE::TESForm::LookupByID(m.formID) : nullptr;
			return std::string(form ? NameOf(form) : "");
		};
		for (const auto& [m, count] : n.r.keepOverrides) n.keepName.push_back(itemName(m));
		for (int c = 0; c < kCatCount; ++c)
			for (const auto& m : n.r.exceptions[c]) n.excName[c].push_back(itemName(m));
		for (const auto id : Locked) {
			const auto form = RE::TESForm::LookupByID(id);
			n.locked.emplace_back(id, form ? std::string(NameOf(form)) : std::format("(item {:08X}, not in this load order)", id));
		}
		std::sort(n.locked.begin(), n.locked.end(), [](const auto& a, const auto& b) { return a.second < b.second; });

		std::scoped_lock l(lock);
		n.status = std::move(snap.status);
		n.hits = std::move(snap.hits);
		n.hitQuery = std::move(snap.hitQuery);
		if (pendingSettings.load() > 0) n.s = snap.s;   // an edit is still on its way: keep what the user sees
		snap = std::move(n);
	}

	inline void SetStatus(std::string a_text)
	{
		SKSE::log::info("menu: {}", a_text);
		std::scoped_lock l(lock);
		snap.status = std::move(a_text);
	}

	// render thread: ask for a fresh snapshot, at most about once a second
	inline void RequestRefresh(long long a_everyMs = 1000)
	{
		if (NowMs() - lastRefreshMs.load() < a_everyMs) return;
		if (refreshQueued.exchange(true)) return;
		TaskThatCanWait([]() { Refresh(); }, &refreshQueued);   // v0.4.7 (KHCore.h)
	}

	// ------------------------------------------------------------------ main thread: the storage window
	inline void CloseDialogue()
	{
		if (window) window->isOpen.store(false);
	}

	inline void ShowDialogue(Place::Kind a_kind, RE::ObjectRefHandle a_door);

	// v0.4.4: the lid has had its time: show the window, unless the doorway went or the Hold closed in the meantime
	inline void FinishOpen(std::uint32_t a_id)
	{
		if (!pendingOpen.active || pendingOpen.id != a_id) return;   // overtaken (another doorway, a load)
		const auto p = pendingOpen;
		pendingOpen.active = false;
		const auto door = p.door.get();
		const bool gone = !door || door->IsDisabled() || door->IsDeleted();
		const bool leaving = p.kind == Place::Kind::kEcho && Place::echoFade.mode == 2;
		const auto block = Blocked();
		if (gone || leaving || block != Block::kNone) {
			SKSE::log::info("menu: the lid opened but the menu is not shown ({})", gone ? "the doorway is gone" : leaving ? "the Echo is leaving" : BlockText(block));
			if (block != Block::kNone && !gone && !leaving) Notify(BlockText(block));
			LidSettle();
			return;
		}
		ShowDialogue(p.kind, p.door);
	}

	inline void OpenDialogue(Place::Kind a_kind, RE::ObjectRefHandle a_door)
	{
		if (!window) return;
		if (pendingOpen.active) {
			if (pendingOpen.door == a_door) return;   // used twice while its lid opens: the menu is on its way
			pendingOpen.active = false;               // another doorway: LidOpen shuts the first one's lid
		}
		const float wait = LidOpen(a_door);   // v0.4.4: the lid first
		if (wait <= 0.0f) {                   // open already (back from a vault), no lid (the urn), or the animation is off
			ShowDialogue(a_kind, a_door);
			return;
		}
		static std::uint32_t serial = 0;
		pendingOpen = PendingOpen{ true, ++serial, a_kind, a_door };
		SKSE::log::debug("menu: waiting {:.2f} s for the lid before the menu shows", wait);
		std::thread([id = pendingOpen.id, ms = static_cast<int>(wait * 1000.0f)]() {
			std::this_thread::sleep_for(std::chrono::milliseconds(ms));
			Task([id]() { FinishOpen(id); });
		}).detach();
	}

	inline void ShowDialogue(Place::Kind a_kind, RE::ObjectRefHandle a_door)
	{
		if (!window) return;
		Racks::NoticeAll();   // v0.5.0; v0.5.1: also, a rack without a list takes it from what it holds
		Refresh();
		{
			std::scoped_lock l(lock);
			ui.page = a_kind == Place::Kind::kUrn ? Page::kUrn : Page::kMain;
			++ui.serial;
			ui.source = a_kind;
			ui.wardrobe = false;   // v0.4.8
			ui.door = a_door;
			ui.selectedHit = -1;
			ui.openedAt = Clock::now();
			snap.status.clear();
		}
		window->isOpen.store(true);
	}

	// v0.4.8 (Kraous 2026-12-20, after the first Nexus comments): Kraous's Wardrobe was cast. The window opens on the Armor Racks
	// with no doorway and no daily count: swap, keep a piece on, name a rack. Storing and taking by hand ("Open this rack") stays
	// with the doorways, so the wardrobe is not a way around the Echo's daily count. Refused as the Echo is: in battle, in a
	// scene, with locked controls, while halted. It is not a doorway: no kOpen message; "Wear this outfit" sends kRackSwap as a swap always did.
	inline void OpenWardrobe()
	{
		const auto pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !window || !pc) return;
		if (!pc->GetParentCell() || !pc->loadedData || !pc->loadedData->data3D) return;   // between places (as Place::OnPowerCast)
		if (window->isOpen.load() || pendingOpen.active || reopen.active) return;         // the Hold's window is up, or on its way
		if (const auto b = Blocked(); b != Block::kNone) {
			Notify(BlockText(b));   // Blocked() has written the reason to the log
			return;
		}
		Racks::NoticeAll();   // v0.5.0; v0.5.1: also, a rack without a list takes it from what it holds
		Refresh();
		{
			std::scoped_lock l(lock);
			ui.page = Page::kRacks;
			++ui.serial;
			ui.source = Place::Kind::kNone;
			ui.wardrobe = true;
			ui.door.reset();
			ui.selectedHit = -1;
			ui.openedAt = Clock::now();
			snap.status.clear();
		}
		SKSE::log::info("wardrobe: opened ({} racks)", RacksOpen());
		window->isOpen.store(true);
	}

	inline std::string SortText(const Vault::SortResult& r)
	{
		if (r.block != Block::kNone && r.items == 0) return BlockText(r.block);
		if (r.items == 0) return "Nothing to store.";
		return std::format("{} item{} went to the Hold.", r.items, r.items == 1 ? "" : "s");
	}

	inline void DoAutosort(Place::Kind a_source, bool a_close)
	{
		MenuScope m;
		const auto text = SortText(Vault::Autosort(a_source));
		SetStatus(text);
		if (a_close) {
			CloseDialogue();
			LidSettle();   // v0.4.1
			Notify(text);
		}
		Refresh();
	}

	inline void DoOpenContainer(int a_cat, int a_rack)
	{
		MenuScope m;
		if (const auto b = Blocked(); b != Block::kNone && b != Block::kHalted) {   // a halt stops automatic moves, not the container menu
			SetStatus(BlockText(b));
			return;
		}
		Place::Kind         source;
		RE::ObjectRefHandle door;
		{
			std::scoped_lock l(lock);
			source = ui.source;
			door = ui.door;
		}
		CloseDialogue();
		const bool opened = a_cat >= 0 ? Vault::OpenCategory(a_cat) : Vault::OpenRack(a_rack);
		reopen = Reopen{ opened && source != Place::Kind::kNone, S.reopenAfterVault, false, Clock::now(), source, door };
		if (!opened) {
			Notify("The Hold did not open.");
			LidSettle();   // v0.4.1
		}
	}

	// the container menu closed: back to the dialogue it was opened from (the doorway must still be there)
	inline void OnContainerMenu(bool a_opening)
	{
		if (!reopen.active) return;
		if (a_opening) {
			reopen.sawMenu = true;
			return;
		}
		if (!reopen.sawMenu) return;
		const auto r = reopen;
		reopen = Reopen{};
		const auto door = r.door.get();
		if (r.comeBack && door && !door->IsDisabled() && !door->IsDeleted() && Blocked() == Block::kNone) {
			OpenDialogue(r.source, r.door);   // the lid stays open
			return;
		}
		LidSettle();   // v0.4.1: the vault closed and the dialogue does not come back
	}

	inline void DoOutfit(Racks::Op a_op, int a_rack)   // v0.5.0: save / wear / update / put back on / put away (up to v0.4.9: DoSwap)
	{
		MenuScope m;
		SetStatus(Racks::Do(a_op, a_rack).note);
		Refresh();
	}

	inline void DoToggleLock(RE::FormID a_id)
	{
		if (const auto obj = RE::TESForm::LookupByID<RE::TESBoundObject>(a_id)) {
			Racks::SetLocked(obj, !Racks::IsLocked(obj));
		} else {
			Locked.erase(a_id);   // an item that is no longer in the load order can only be unlocked
		}
		Refresh();
	}

	inline void DoPackUp()
	{
		RE::ObjectRefHandle door;
		{
			std::scoped_lock l(lock);
			door = ui.door;
		}
		CloseDialogue();
		lidDoor.reset();   // v0.4.1: the doorway is about to go
		Place::Lid::Forget();   // v0.4.4
		if (const auto ref = door.get(); ref && Place::PackUp(ref.get())) Notify("Packed up.");
	}

	inline void DoDismissEcho()
	{
		CloseDialogue();
		lidDoor.reset();   // v0.4.1: it fades as it stands; its next summon loads it shut
		if (Place::EchoIsOut()) Place::DismissEcho();
	}

	inline void DoSearch(std::string a_text)
	{
		std::vector<HitRow> rows;
		for (const auto& h : Vault::Find(a_text, 150)) rows.push_back(HitRow{ h.obj->GetFormID(), h.name, h.count, h.cat, h.rack });
		std::scoped_lock l(lock);
		snap.hits = std::move(rows);
		snap.hitQuery = std::move(a_text);
		ui.selectedHit = -1;
	}

	inline void DoTake(HitRow a_hit, int a_count)
	{
		MenuScope m;
		std::string query;
		{
			std::scoped_lock l(lock);
			query = snap.hitQuery;
		}
		const auto obj = RE::TESForm::LookupByID<RE::TESBoundObject>(a_hit.id);
		const int  got = obj ? Vault::Take(Vault::Hit{ obj, a_hit.name, a_hit.count, a_hit.cat, a_hit.rack }, a_count) : 0;
		SetStatus(got > 0 ? std::format("Took {} x {}.", got, a_hit.name) : std::string(Blocked() != Block::kNone ? BlockText(Blocked()) : "Nothing was taken."));
		DoSearch(query);
		Refresh();
	}

	// ---- config actions
	inline void DoApplySettings(Settings a_new)
	{
		S = a_new;
		S.ApplyLogLevel();   // v0.4.5
		RT.settingsDirty = true;   // written to settings.json by the next Tick (not once per slider step)
		pendingSettings.fetch_sub(1);
	}

	inline void SaveRules()
	{
		if (!RL.Save()) SKSE::log::error("menu: rules.json could not be written");
		++RL.revision;
		Refresh();
	}

	inline void DoAddException(int a_cat, Matcher a_m)
	{
		if (a_cat < 0 || a_cat >= kCatCount || HandFilled(a_cat) || a_m.text.empty()) return;   // v0.6.0: a hand-filled vault has no exceptions
		a_m.lower = Lower(a_m.text);
		a_m.Resolve();
		for (const auto& e : RL.exceptions[a_cat])
			if (e.kind == a_m.kind && e.lower == a_m.lower) return;
		RL.exceptions[a_cat].push_back(std::move(a_m));
		SaveRules();
	}

	inline void DoRemoveException(int a_cat, std::size_t a_index)
	{
		if (a_cat < 0 || a_cat >= kCatCount || a_index >= RL.exceptions[a_cat].size()) return;
		RL.exceptions[a_cat].erase(RL.exceptions[a_cat].begin() + static_cast<std::ptrdiff_t>(a_index));
		SaveRules();
	}

	inline void DoSetKeep(Matcher a_m, int a_count)   // adds the override, or changes its count
	{
		if (a_m.text.empty()) return;
		a_m.lower = Lower(a_m.text);
		a_m.Resolve();
		for (auto& [m, n] : RL.keepOverrides) {
			if (m.kind == a_m.kind && m.lower == a_m.lower) {
				n = a_count;
				SaveRules();
				return;
			}
		}
		RL.keepOverrides.emplace_back(std::move(a_m), a_count);
		SaveRules();
	}

	inline void DoSetGroupKeep(std::size_t a_index, int a_count)   // v0.4.5
	{
		if (a_index >= RL.keepGroups.size()) return;
		RL.keepGroups[a_index].count = std::clamp(a_count, 0, 9999);
		SaveRules();
	}

	inline void DoRemoveGroup(std::size_t a_index)   // v0.4.5
	{
		if (a_index >= RL.keepGroups.size()) return;
		RL.keepGroups.erase(RL.keepGroups.begin() + static_cast<std::ptrdiff_t>(a_index));
		SaveRules();
	}

	inline void DoRemoveKeep(std::size_t a_index)
	{
		if (a_index >= RL.keepOverrides.size()) return;
		RL.keepOverrides.erase(RL.keepOverrides.begin() + static_cast<std::ptrdiff_t>(a_index));
		SaveRules();
	}

	inline void DoEditPlugins(bool a_unique, std::string a_pattern, bool a_add)
	{
		auto&      list = a_unique ? RL.uniquePlugins : RL.protectedPlugins;
		const auto p = Lower(a_pattern);
		if (p.empty()) return;
		const auto it = std::find(list.begin(), list.end(), p);
		if (a_add && it == list.end()) list.push_back(p);
		if (!a_add && it != list.end()) list.erase(it);
		SaveRules();
	}

	inline void DoRenameRack(int a_rack, std::string a_name)   // v0.4.1
	{
		Racks::Rename(a_rack, std::move(a_name));
		Refresh();
	}

	inline void DoUnlockRack()
	{
		Racks::UnlockNext();
		Refresh();
	}

	inline void DoLockRack()   // v0.4.5: "-1 rack"
	{
		Racks::LockLast();
		Refresh();
	}

	inline void DoReturnEverything()
	{
		MenuScope m;
		if (Craft::loan.active) {
			SetStatus(BlockText(Block::kLoan));
			return;
		}
		if (RT.halted) {   // v0.4.7: it used to answer "Stopped: 0 items returned"
			SetStatus("Kraous's Hold has stopped itself, so nothing was returned. Load a save, then return everything. The vaults still open by hand.");
			return;
		}
		const auto r = Vault::ReturnEverything();
		SetStatus(r.ok ? std::format("Returned {} items to you. {} left in the Hold.", r.items, r.left) :
		                 std::format("Stopped: {} items returned, see KraousHold.log.", r.items));
		Refresh();
	}

	inline void DoOpenLog()
	{
		const auto dir = SKSE::log::log_directory();
		const auto shell = REX::W32::GetModuleHandleW(L"shell32.dll");
		if (!dir || !shell) return;
		using fn_t = void* (*)(void*, const wchar_t*, const wchar_t*, const wchar_t*, const wchar_t*, int);
		if (const auto open = reinterpret_cast<fn_t>(REX::W32::GetProcAddress(shell, "ShellExecuteW"))) {
			const auto path = (*dir / "KraousHold.log").wstring();
			open(nullptr, L"open", path.c_str(), nullptr, nullptr, 1 /* SW_SHOWNORMAL */);
		}
	}

	// twice a second on the main thread
	inline void Tick()
	{
		if (reopen.active && !reopen.sawMenu && Clock::now() - reopen.since > 3s) reopen = Reopen{};   // the vault never opened
		LidSettle();   // v0.4.1: the safety net (the window's own close sends one too)
		if (RT.settingsDirty && pendingSettings.load() <= 0) {
			RT.settingsDirty = false;
			if (!S.Save()) SKSE::log::error("menu: settings.json could not be written");
		}
	}

	inline void Reset()   // a save is being loaded
	{
		CloseDialogue();
		reopen = Reopen{};
		lidDoor.reset();   // v0.4.1
		pendingOpen = PendingOpen{};   // v0.4.4
		confirmReturn = false;         // v0.4.7
		std::scoped_lock l(lock);
		snap.hits.clear();
		snap.hitQuery.clear();
		snap.status.clear();
	}

	// ------------------------------------------------------------------ render thread: the storage window
	inline std::uint32_t seenSerial{ 0 };      // render thread only
	inline bool          focusNext{ false };   // render thread only: the next entry takes the d-pad focus

	inline bool          inputReady{ false };  // render thread only: false for the first moments after the window opens

	// one line of the dialogue. A press only counts once the window has been open a moment: the button that activated
	// the doorway (A on a controller) is also "choose" here, and must not pick the first entry by itself.
	inline bool Entry(const std::string& a_label, bool a_selected = false)
	{
		if (focusNext) {
			G.setKeyboardFocusHere(0);
			// v0.4.8: igSetKeyboardFocusHere moves the keyboard / d-pad focus WITHOUT showing it (imgui 1.90.8 imgui.cpp: its
			// move request carries ImGuiNavMoveFlags_NoSetNavHighlight). So the first entry was selected but looked like any
			// other, and the first press of "down" then lit the SECOND entry: it looked as if the second were the default.
			// This shows the highlight (it only sets imgui's "highlight on" flags; a mouse click turns it off again, as always).
			if (G.navShowHighlight) G.navShowHighlight();
			focusNext = false;
		}
		return G.selectable(a_label.c_str(), a_selected, 0, ImVec2{}) && inputReady;
	}

	inline void GoTo(Page a_page)   // lock held
	{
		ui.page = a_page;
		++ui.serial;
	}

	inline const char* SourceName(Place::Kind k)
	{
		return k == Place::Kind::kEcho ? "Echo of the Hold" : k == Place::Kind::kStrongbox ? "Kraous's Strongbox" : k == Place::Kind::kUrn ? "Alms Urn of the Hold" : "";
	}

	void __stdcall RenderWindow()
	{
		if (!G.ok || !window) return;
		static bool          textActive = false, textWasActive = false;   // a text field has the keyboard (search, rack name)
		static char          query[64] = "";
		static std::uint32_t querySerial = 0;
		static char          rackName[49] = "";   // v0.4.1
		static std::uint32_t rackNameSerial = 0;
		bool                 textNow = false;
		std::scoped_lock     l(lock);

		ResolveKeys();
		const auto vp = static_cast<const char*>(G.getMainViewport());   // ImGuiViewport: ID, Flags, then Pos at +8 and Size at +16 (1.80 to 1.92)
		ImVec2     vpPos = *reinterpret_cast<const ImVec2*>(vp + 8), vpSize = *reinterpret_cast<const ImVec2*>(vp + 16);
		if (!(vpSize.x >= 320.0f && vpSize.x <= 16384.0f && vpSize.y >= 200.0f && vpSize.y <= 16384.0f)) {   // v0.4.0: not a screen size = another layout
			vpPos = ImVec2{ 0.0f, 0.0f };
			vpSize = ImVec2{ 1920.0f, 1080.0f };
		}
		const float  width = vpSize.x * (ui.page == Page::kSearch ? 0.40f : 0.30f);
		G.setNextWindowPos(ImVec2{ vpPos.x + vpSize.x * 0.58f, vpPos.y + vpSize.y * 0.5f }, kCondAlways, ImVec2{ 0.0f, 0.5f });
		G.setNextWindowSizeConstraints(ImVec2{ width, 0.0f }, ImVec2{ width, vpSize.y * 0.86f }, nullptr, nullptr);
		G.setNextWindowBgAlpha(0.85f);
		const bool fresh = ui.serial != seenSerial;
		seenSerial = ui.serial;
		if (fresh) G.setNextWindowFocus();
		focusNext = fresh && ui.page != Page::kSearch;   // the search page starts on its text field only when the player goes there
		inputReady = Clock::now() - ui.openedAt > 350ms;

		bool shut = false, back = false;
		if (G.begin("Kraous's Hold##KHStorage", nullptr, kWinFlags)) {
			G.setWindowFontScale(1.15f);
			const auto source = ui.source;
			switch (ui.page) {
			case Page::kUrn:
				Wrapped("Alms Urn of the Hold");
				if (!snap.status.empty()) Dim(snap.status);
				G.separator();
				if (Entry("Unburden")) Task([source]() { DoAutosort(source, true); });
				if (Entry("Pack up")) Task([]() { DoPackUp(); });
				if (Entry("Close")) shut = true;
				break;

			case Page::kMain:
				Wrapped(SourceName(source));
				if (source == Place::Kind::kEcho) Dim(std::format("{} of {} calls left today", snap.summonsLeft, snap.summonLimit));
				if (snap.halted) Wrapped("Kraous's Hold has stopped itself. The vaults still open; load a save to sort and swap again.");
				if (!snap.status.empty()) Dim(snap.status);
				G.separator();
				if (Entry("Autosort now")) Task([source]() { DoAutosort(source, false); });
				if (Entry("Search the Hold")) {
					GoTo(Page::kSearch);
					Task([]() { DoSearch({}); });
				}
				if (Entry("Armor Racks")) GoTo(Page::kRacks);
				G.separatorText("Vaults");
				for (const int c : kCatMenu)   // v0.6.0: the menu order (KHCore.h kCatMenu); a new vault that the ESP does not have is left out
					if ((c < kCatCore || snap.vaultThere[c]) && Entry(std::format("{}  ({})###vault{}", kCatName[c], snap.vaultCount[c], c))) Task([c]() { DoOpenContainer(c, -1); });
				G.separator();
				if (source == Place::Kind::kStrongbox && Entry("Pack up")) Task([]() { DoPackUp(); });
				if (source == Place::Kind::kEcho && Entry("Send the Echo back")) Task([]() { DoDismissEcho(); });
				if (Entry("Close")) shut = true;
				break;

			case Page::kRacks:
				Wrapped(ui.wardrobe ? "Kraous's Wardrobe" : "Armor Racks");   // v0.4.8
				if (!snap.status.empty()) Dim(snap.status);
				G.separator();
				for (int r = 0; r < snap.racks; ++r) {
					const int  listed = snap.outfit[r].total;   // v0.5.1: the outfit list, not what the container holds
					const auto label = r == snap.wornRack ?     // v0.5.0
						std::format("{}  (you wear it: {} piece{})###rack{}", snap.rackTitle[r], listed, listed == 1 ? "" : "s", r) :
						listed > 0 ? std::format("{}  ({} piece{})###rack{}", snap.rackTitle[r], listed, listed == 1 ? "" : "s", r) :
									 std::format("{}  (no outfit)###rack{}", snap.rackTitle[r], r);
					if (Entry(label)) {
						ui.rack = r;
						GoTo(Page::kRack);
					}
				}
				Dim(std::format("{} of {} racks unlocked (more in the config menu)", snap.racks, snap.rackMax));
				G.separator();
				if (Entry(ui.wardrobe ? "Close" : "Back")) back = true;   // v0.4.8
				break;

			case Page::kRack:
				{
					const int r = std::clamp(ui.rack, 0, kRackMax - 1);
					const bool  wearing = r == snap.wornRack;   // v0.5.0: a rack is an outfit; v0.5.1: its list is kept worn or not, a piece can be in several (KHRacks.h, "outfit lists")
					const auto& o = snap.outfit[r];
					if (o.total == 0) {
						Wrapped(std::format("{}  (no outfit)", snap.rackTitle[r]));
					} else {
						Wrapped(wearing ? std::format("{}  (you are wearing this outfit)", snap.rackTitle[r]) :
										  std::format("{}  ({} piece{})", snap.rackTitle[r], o.total, o.total == 1 ? "" : "s"));
						std::string where;   // "3 on you, 2 in this rack, 1 in other racks"
						const auto  part = [&where](int a_n, const char* a_text) {
							if (a_n <= 0) return;
							if (!where.empty()) where += ", ";
							where += std::format("{} {}", a_n, a_text);
						};
						part(o.on, "on you");
						part(o.pack, "in your pack");
						part(o.here, "in this rack");
						part(o.elsewhere, "in other racks");
						part(o.gone, "not found");
						Dim(std::format("{} piece{}: {}.", o.total, o.total == 1 ? "" : "s", where));
						for (std::size_t i = 0; i < o.names.size(); i += 3) {   // its pieces, three to a line
							std::string row = "   ";
							for (std::size_t k = i; k < o.names.size() && k < i + 3; ++k) row += (k > i ? ", " : "") + o.names[k];
							if (i + 3 >= o.names.size() && o.more > 0) row += std::format(" and {} more", o.more);
							Dim(row);
						}
						if (!o.missing.empty()) Dim(std::format("Not found (not on you, not in a rack): {}.", o.missing));
					}
					if (snap.rackCount[r] > o.here) {
						const int extra = snap.rackCount[r] - o.here;
						Dim(std::format("The rack also holds {} item{} that {} not part of its outfit.", extra, extra == 1 ? "" : "s", extra == 1 ? "is" : "are"));
					}
					if (!snap.status.empty()) Dim(snap.status);
					G.separator();
					const int ask = ui.askSerial == ui.serial && Clock::now() - ui.askAt < 5000ms ? ui.ask : 0;   // v0.5.1: "press again" (within 5 s, on this page) for the two entries that replace a list
					if (o.total == 0) {
						if (Entry("Save what I'm wearing as this outfit")) Task([r]() { DoOutfit(Racks::Op::kSave, r); });
						Dim("Nothing comes off and nothing is moved: the rack remembers what you wear.");
					} else if (wearing) {
						if (o.pack + o.here + o.elsewhere > 0 && Entry("Put its pieces back on")) Task([r]() { DoOutfit(Racks::Op::kPutOn, r); });
						if (Entry("Update: the outfit is what I wear now")) Task([r]() { DoOutfit(Racks::Op::kUpdate, r); });
						if (Entry("Put this outfit away")) Task([r]() { DoOutfit(Racks::Op::kPutAway, r); });
					} else {
						if (Entry("Wear this outfit")) Task([r]() { DoOutfit(Racks::Op::kWear, r); });
						Dim("Its pieces come from you, your pack or any rack.");
						Dim(snap.wornRack >= 0 ? "Of the outfit you wear, what this one does not use goes to its own rack." :
												 "Of what you wear, only what is in its way comes off, into your pack.");
					}
					if (!ui.wardrobe && Entry("Open this rack")) Task([r]() { DoOpenContainer(-1, r); });   // v0.4.8: by hand only at a doorway
					if (o.total > 0 && !wearing) {   // v0.5.1: these two replace this rack's list (no item moves); a second press confirms
						if (Entry(ask == 1 ? "Press again: this rack's outfit becomes what you wear now###khsaveover" : "Save what I'm wearing here instead###khsaveover")) {
							if (ask == 1) {
								ui.ask = 0;
								Task([r]() { DoOutfit(Racks::Op::kSave, r); });
							} else {
								ui.ask = 1;
								ui.askSerial = ui.serial;
								ui.askAt = Clock::now();
							}
						}
						if (Entry(ask == 2 ? "Press again: this rack forgets its outfit###khforget" : "Forget this outfit###khforget")) {
							if (ask == 2) {
								ui.ask = 0;
								Task([r]() { DoOutfit(Racks::Op::kForget, r); });
							} else {
								ui.ask = 2;
								ui.askSerial = ui.serial;
								ui.askAt = Clock::now();
							}
						}
						Dim("These two change only this rack's list. No item is moved.");
					}
					G.separatorText("What you wear: press to keep a piece on");
					int shown = 0;
					for (const auto& g : snap.gear) {
						if (!g.worn) continue;
						const auto id = g.id;
						if (Entry(std::format("{}{}{}###gear{:08X}", g.locked ? "[kept on]  " : "", g.name, g.fav && snap.s.protectFavorites ? "  (favourite: kept on)" : "", id)))
							Task([id]() { DoToggleLock(id); });
						++shown;
					}
					if (shown == 0) Dim("You are not wearing any armor.");
					G.separatorText("Name");   // v0.4.1
					if (rackNameSerial != ui.serial) {   // a new visit shows the name it has now
						rackNameSerial = ui.serial;
						const auto& have = snap.rackCustom[r];
						const auto  len = (std::min)(have.size(), sizeof(rackName) - 1);
						std::memcpy(rackName, have.data(), len);
						rackName[len] = '\0';
					}
					G.setNextItemWidth(-1.0f);
					if (G.inputTextWithHint("##khrackname", "type a name (empty = named from what it holds)", rackName, sizeof(rackName), 0, nullptr, nullptr))
						Task([r, t = std::string(rackName)]() { DoRenameRack(r, t); });
					textNow = textNow || G.isItemActive();
					G.separator();
					if (Entry("Back")) back = true;
				}
				break;

			case Page::kSearch:
				{
					Wrapped("Search the Hold");
					if (!snap.status.empty()) Dim(snap.status);
					if (querySerial != ui.serial) {   // a new visit starts empty
						querySerial = ui.serial;
						query[0] = '\0';
					}
					G.setNextItemWidth(-1.0f);
					if (G.inputTextWithHint("##khsearch", "type part of a name", query, sizeof(query), 0, nullptr, nullptr))
						Task([q = std::string(query)]() { DoSearch(q); });
					textNow = textNow || G.isItemActive();
					Dim(std::format("{} found{}", snap.hits.size(), snap.hits.size() >= 150 ? " (first 150: type more)" : ""));
					if (G.beginChild("##khhits", ImVec2{ 0.0f, vpSize.y * 0.50f }, kChildBorder, 0)) {
						for (int i = 0; i < static_cast<int>(snap.hits.size()); ++i) {
							const auto& h = snap.hits[i];
							const auto  where = h.cat >= 0 ? std::string(kCatName[h.cat]) : h.rack >= 0 && h.rack < kRackMax ? snap.rackTitle[h.rack] : std::string("Armor Rack");
							if (Entry(std::format("{}  x{}  -  {}###hit{}", h.name, h.count, where, i), ui.selectedHit == i)) ui.selectedHit = ui.selectedHit == i ? -1 : i;
							if (ui.selectedHit == i) {
								G.indent(24.0f);
								G.pushID(i);
								if (Entry("Take 1")) Task([h]() { DoTake(h, 1); });
								if (Entry("Take all")) Task([h]() { DoTake(h, 0); });
								if (Entry(h.cat >= 0 ? "Open that vault" : "Open that rack")) Task([h]() { DoOpenContainer(h.cat, h.rack); });
								G.popID();
								G.unindent(24.0f);
							}
						}
					}
					G.endChild();
					if (Entry("Back")) back = true;
				}
				break;
			}
			// B (controller) / Esc: back one page, or close. Not in the first moments (the press that opened us), and not
			// while a text field is being typed in (there B / Esc only leave the field).
			textWasActive = textActive;
			textActive = textNow;
			const bool typing = textActive || textWasActive;
			if (!typing && inputReady && (G.isKeyPressed(keyEscape, false) || G.isKeyPressed(keyGamepadB, false))) back = true;
		}
		G.end();

		if (back) {
			if (ui.page == Page::kRack) {
				GoTo(Page::kRacks);
			} else if ((ui.page == Page::kRacks && !ui.wardrobe) || ui.page == Page::kSearch) {   // v0.4.8: the wardrobe has no main page
				GoTo(Page::kMain);
			} else {
				shut = true;
			}
			snap.status.clear();
		}
		if (shut) {
			window->isOpen.store(false);
			Task([]() { LidSettle(); });   // v0.4.1: the lid shuts with the menu
		}
	}

	// ------------------------------------------------------------------ render thread: config pages (the framework's own menu)
	inline void PushSettings()   // lock held: send the edited copy to the main thread
	{
		pendingSettings.fetch_add(1);
		Task([s = snap.s]() { DoApplySettings(s); });
	}

	void __stdcall RenderSettings()
	{
		if (!G.ok) return;
		RequestRefresh();
		std::scoped_lock l(lock);
		auto&            s = snap.s;
		bool             changed = false;

		G.separatorText("Call the Hold");
		changed |= G.sliderInt("Summons per day", &s.summonsPerDay, 1, kSummonMax, "%d", kSliderClamp);   // v0.4.8: up to 10
		Tip("How many times a day the Echo of the Hold answers. The count starts again at midnight.");
		if (snap.inGame) Dim(std::format("{} of {} left today", snap.summonsLeft, snap.summonLimit));

		G.separatorText("Autosort and Unburden");
		Dim("Tick what Autosort / Unburden should store. \"Keep\" leaves that many of each item on you.");
		for (const int c : kCatMenu) {
			if (HandFilled(c)) continue;   // v0.6.0: Keepsakes and To Be Sold have no tick
			G.pushID(c);
			changed |= G.checkbox(kCatName[c], &s.autosort[c]);
			if (c == kEnchanted) Tip("Weapons, armor, clothes, jewelry and staves with an enchantment, found or your own. Off: they are sorted with their own kind.");
			G.sameLine(360.0f, -1.0f);
			G.setNextItemWidth(220.0f);
			changed |= G.sliderInt("keep", &s.keep[c], 0, 5, "%d", kSliderClamp);
			G.popID();
		}
		Dim("Keepsakes and To Be Sold are filled by hand: Autosort never puts anything there.");   // v0.6.0
		changed |= G.checkbox("Protect favourites", &s.protectFavorites);
		Tip("Favourited items are never stored by Autosort, never moved by an Armor Rack, and never taken back by a crafting loan.");

		G.separatorText("Crafting from the Hold");
		changed |= G.checkbox("Lend materials at crafting stations", &s.craftFromStorage);
		Tip("Using a station moves the materials it can use from the Hold to you, and puts back what is left when you finish.");
		Dim("Vaults that lend:");
		for (const int c : kCatMenu) {
			if (!MayLend(c)) continue;   // v0.6.0: Enchanted, Keepsakes and To Be Sold never lend
			G.pushID(100 + c);
			changed |= G.checkbox(kCatName[c], &s.lend[c]);
			G.popID();
		}

		G.separatorText("Armor Racks");   // v0.4.1
		changed |= G.checkbox("Shields are part of an outfit", &s.swapShields);   // v0.5.0: was "Swap shields too" (the setting is the same)
		Tip("Off: an Armor Rack leaves the shield you wear alone, and a shield stored in a rack stays there.");

		G.separatorText("Other");
		changed |= G.checkbox("The lid opens while the Hold's menu is up", &s.lidAnimation);
		{   // v0.4.5
			bool detailed = s.logLevel == "debug";
			if (G.checkbox("Detailed log (for bug reports)", &detailed)) {
				s.logLevel = detailed ? "debug" : "info";
				changed = true;
			}
			Tip("Off: KraousHold.log keeps the start, every load, every item moved, every action and every problem. On: also the lid, fade, menu timing and event lines.");
		}
		changed |= G.checkbox("The Echo fades in and out", &s.fade);   // v0.4.3
		Tip("Off: it appears and vanishes at once. How long the fades take: \"fade\" in settings.json (inSeconds, outSeconds).");
		changed |= G.checkbox("A sound when the Echo appears and when it fades", &s.sounds);
		Tip("Which sounds, and how loud: \"sounds\" in settings.json (EditorIDs of the game's own sounds).");
		changed |= G.checkbox("Corner messages", &s.notices);
		changed |= G.checkbox("Come back to the Hold's menu after closing a vault", &s.reopenAfterVault);
		changed |= G.checkbox("Refuse while you have no control of your character", &s.blockWhenControlsLocked);
		Tip("A fallback next to the OStim scene check. Leave it on unless the Hold refuses when it should not.");
		Dim("Changes work at once and are saved to Data\\SKSE\\Plugins\\KraousHold\\settings.json.");
		if (changed) PushSettings();
	}

	void __stdcall RenderRules()
	{
		if (!G.ok) return;
		RequestRefresh();
		static char filter[48] = "";
		static char ruleText[kCatCount][64] = {};
		static int  ruleKind[kCatCount] = {};
		static constexpr const char*   kKindName[] = { "By name", "By keyword", "By plugin", "By EditorID", "By plugin|FormID" };
		static constexpr Matcher::Kind kKind[] = { Matcher::Kind::kName, Matcher::Kind::kKeyword, Matcher::Kind::kPlugin, Matcher::Kind::kEditorID, Matcher::Kind::kForm };
		static constexpr const char*   kKindLabel[] = { "form", "EditorID", "keyword", "plugin", "name" };   // by Matcher::Kind
		std::scoped_lock l(lock);

		Wrapped("Exceptions are never stored by Autosort or Unburden. \"Keep on you\" sets how many of one item stay with you (it wins over the category's number).");

		G.separatorText("From what you carry");
		if (!snap.inGame) {
			Dim("Load a game to pick from your inventory.");
		} else {
			G.setNextItemWidth(360.0f);
			G.inputTextWithHint("##khfilter", "filter by name", filter, sizeof(filter), 0, nullptr, nullptr);
			const auto needle = Lower(filter);
			if (G.beginChild("##khcarry", ImVec2{ 0.0f, 320.0f }, kChildBorder, 0)) {
				int shown = 0;
				for (int i = 0; i < static_cast<int>(snap.inv.size()) && shown < 80; ++i) {
					const auto& r = snap.inv[i];
					if (!needle.empty() && Lower(r.name).find(needle) == std::string::npos) continue;
					++shown;
					G.pushID(i);
					// v0.4.7 (review D6): "(made in game)|0xFF..." names no plugin and never matched; such an item is ruled by its name
					const auto        kind = r.made ? Matcher::Kind::kName : Matcher::Kind::kForm;
					const std::string text = r.made ? r.name : r.key;
					if (G.button("Never store", ImVec2{})) Task([cat = r.cat, kind, text]() { DoAddException(cat, Matcher{ kind, text, {}, 0 }); });
					G.sameLine(0.0f, -1.0f);
					if (G.button("Keep 1+", ImVec2{})) Task([kind, text]() { DoSetKeep(Matcher{ kind, text, {}, 0 }, 1); });
					G.sameLine(0.0f, -1.0f);
					Text(G.textWrappedV, "%s  x%d  (%s)", r.name.c_str(), r.count, kCatName[r.cat]);
					G.popID();
				}
				if (shown == 0) Dim("Nothing matches.");
			}
			G.endChild();
		}

		G.separatorText("Keep on you (groups)");   // v0.4.5
		if (snap.r.keepGroups.empty()) Dim("None. (A group is several items that count as one, like the fills of a waterskin; they are written in rules.json.)");
		for (int i = 0; i < static_cast<int>(snap.r.keepGroups.size()); ++i) {
			const auto& g = snap.r.keepGroups[i];
			const int   count = g.count;
			G.pushID(3000 + i);
			if (G.button("-", ImVec2{ 44.0f, 0.0f }) && count > 0) Task([i, count]() { DoSetGroupKeep(static_cast<std::size_t>(i), count - 1); });
			G.sameLine(0.0f, -1.0f);
			if (G.button("+", ImVec2{ 44.0f, 0.0f }) && count < 999) Task([i, count]() { DoSetGroupKeep(static_cast<std::size_t>(i), count + 1); });
			G.sameLine(0.0f, -1.0f);
			if (G.button("Remove", ImVec2{})) Task([i]() { DoRemoveGroup(static_cast<std::size_t>(i)); });
			G.sameLine(0.0f, -1.0f);
			Text(G.textWrappedV, "keep %d  -  %s   (%d kinds count as one; the first kind in rules.json is kept first)", count, g.name.c_str(), static_cast<int>(g.forms.size()));
			G.popID();
		}

		G.separatorText("Keep on you (per item)");
		if (snap.r.keepOverrides.empty()) Dim("None yet.");
		for (int i = 0; i < static_cast<int>(snap.r.keepOverrides.size()); ++i) {
			const Matcher m = snap.r.keepOverrides[i].first;
			const int     n = snap.r.keepOverrides[i].second;
			G.pushID(1000 + i);
			if (G.button("-", ImVec2{ 44.0f, 0.0f }) && n > 0) Task([m, n]() { DoSetKeep(m, n - 1); });
			G.sameLine(0.0f, -1.0f);
			if (G.button("+", ImVec2{ 44.0f, 0.0f }) && n < 999) Task([m, n]() { DoSetKeep(m, n + 1); });
			G.sameLine(0.0f, -1.0f);
			if (G.button("Remove", ImVec2{})) Task([i]() { DoRemoveKeep(static_cast<std::size_t>(i)); });
			G.sameLine(0.0f, -1.0f);
			const bool named = i < static_cast<int>(snap.keepName.size()) && !snap.keepName[i].empty();   // v0.4.1: the item's name first
			if (named)
				Text(G.textWrappedV, "keep %d  -  %s   (%s)", n, snap.keepName[i].c_str(), m.text.c_str());
			else
				Text(G.textWrappedV, "keep %d  -  %s: %s", n, kKindLabel[static_cast<int>(m.kind)], m.text.c_str());
			G.popID();
		}

		G.separatorText("Exceptions by category");
		Wrapped("An exception under Weapons, Armor or Gems and Jewelry also covers enchanted copies. One under Enchanted covers only those.");   // v0.6.0
		for (const int c : kCatMenu) {
			if (HandFilled(c)) continue;   // v0.6.0
			const auto& list = snap.r.exceptions[c];
			if (!G.collapsingHeader(std::format("{}  ({})###exc{}", kCatName[c], list.size(), c).c_str(), 0)) continue;
			G.pushID(2000 + c);
			for (int i = 0; i < static_cast<int>(list.size()); ++i) {
				G.pushID(i);
				if (G.button("Remove", ImVec2{})) Task([c, i]() { DoRemoveException(c, static_cast<std::size_t>(i)); });
				G.sameLine(0.0f, -1.0f);
				const bool named = i < static_cast<int>(snap.excName[c].size()) && !snap.excName[c][i].empty();   // v0.4.1
				if (named)
					Text(G.textWrappedV, "%s   (%s)", snap.excName[c][i].c_str(), list[i].text.c_str());
				else
					Text(G.textWrappedV, "%s: %s%s", kKindLabel[static_cast<int>(list[i].kind)], list[i].text.c_str(),
						(list[i].kind == Matcher::Kind::kForm || list[i].kind == Matcher::Kind::kEditorID) && list[i].formID == 0 ? "   (not found in this load order)" : "");
				G.popID();
			}
			G.setNextItemWidth(200.0f);
			G.sliderInt("##kind", &ruleKind[c], 0, 4, kKindName[std::clamp(ruleKind[c], 0, 4)], kSliderClamp);
			G.sameLine(0.0f, -1.0f);
			G.setNextItemWidth(320.0f);
			G.inputTextWithHint("##rule", "Bread, VendorItemFood, MyMod.esp ... (* and ? allowed)", ruleText[c], sizeof(ruleText[c]), 0, nullptr, nullptr);
			G.sameLine(0.0f, -1.0f);
			if (G.button("Add", ImVec2{}) && ruleText[c][0] != '\0') {
				Task([c, kind = kKind[std::clamp(ruleKind[c], 0, 4)], text = std::string(ruleText[c])]() { DoAddException(c, Matcher{ kind, text, {}, 0 }); });
				ruleText[c][0] = '\0';
			}
			G.popID();
		}
		Dim("Saved to Data\\SKSE\\Plugins\\KraousHold\\rules.json. EditorIDs of items need powerofthree's Tweaks.");
	}

	void __stdcall RenderRacks()
	{
		if (!G.ok) return;
		RequestRefresh();
		std::scoped_lock l(lock);

		G.separatorText("Armor Racks");
		Wrapped(std::format("{} of {} racks unlocked.", snap.racks, snap.rackMax));
		if (!snap.inGame) {
			Dim("Load a game to change racks and locks.");
			return;
		}
		if (snap.racks < snap.rackMax) {
			if (G.button("+1 rack", ImVec2{ 160.0f, 0.0f })) Task([]() { DoUnlockRack(); });
		}
		if (snap.racks > kRackFloor) {   // v0.4.5: the last rack can go again, when it is empty
			const int last = snap.racks - 1;
			if (last == snap.wornRack) {   // v0.5.0
				Dim(std::format("To take away the last rack, put its outfit away first: you are wearing {}.", snap.rackTitle[last]));
			} else if (snap.outfit[last].total > 0) {   // v0.5.1: a rack that has an outfit list stays
				Dim(std::format("To take away the last rack, empty it at a doorway and press \"Forget this outfit\" on its page: {} has an outfit of {} piece{}.",
					snap.rackTitle[last], snap.outfit[last].total, snap.outfit[last].total == 1 ? "" : "s"));
			} else if (snap.rackCount[last] == 0) {
				if (snap.racks < snap.rackMax) G.sameLine(0.0f, -1.0f);
				if (G.button("-1 rack", ImVec2{ 160.0f, 0.0f })) Task([]() { DoLockRack(); });
			} else {
				Dim(std::format("To take away the last rack, empty it first: {} holds {} piece{}.", snap.rackTitle[last], snap.rackCount[last], snap.rackCount[last] == 1 ? "" : "s"));
			}
		}
		for (int r = 0; r < snap.racks; ++r) {
			const int listed = snap.outfit[r].total;   // v0.5.1: the outfit list
			Dim(r == snap.wornRack ? std::format("{}: you are wearing it ({} piece{})", snap.rackTitle[r], listed, listed == 1 ? "" : "s") :   // v0.5.0
				listed > 0 ? std::format("{}: {} piece{}", snap.rackTitle[r], listed, listed == 1 ? "" : "s") :
							 std::format("{}: no outfit", snap.rackTitle[r]));
		}
		Dim("A rack is named from its outfit. Give it your own name on its page (Armor Racks, then the rack).");

		G.separatorText("Kept on, whatever outfit you wear");
		Wrapped("A piece you keep on is never moved by an Armor Rack, never stored by Autosort and never taken back by a crafting loan. Use it for the ring, necklace or other piece you always wear. It covers every copy of that item.");
		if (snap.locked.empty()) Dim("Nothing is kept on yet.");
		for (int i = 0; i < static_cast<int>(snap.locked.size()); ++i) {
			G.pushID(i);
			if (G.button("Release", ImVec2{})) Task([id = snap.locked[i].first]() { DoToggleLock(id); });
			G.sameLine(0.0f, -1.0f);
			Wrapped(snap.locked[i].second);
			G.popID();
		}

		G.separatorText("Your armor and jewelry");
		int shown = 0;
		for (int i = 0; i < static_cast<int>(snap.gear.size()); ++i) {
			const auto& g = snap.gear[i];
			if (g.locked) continue;
			++shown;
			G.pushID(5000 + i);
			if (G.button("Keep on", ImVec2{})) Task([id = g.id]() { DoToggleLock(id); });
			G.sameLine(0.0f, -1.0f);
			Wrapped(std::format("{}{}{}", g.name, g.worn ? "  (worn)" : "", g.fav ? "  (favourite)" : ""));
			G.popID();
		}
		if (shown == 0) Dim("No other armor or jewelry on you.");
	}

	void __stdcall RenderPlugins()
	{
		if (!G.ok) return;
		RequestRefresh();
		static char add[2][64] = {};
		std::scoped_lock l(lock);
		Wrapped("Items from these plugins are left alone. Names are not case sensitive; * and ? are wildcards.");
		for (int which = 0; which < 2; ++which) {
			const bool  unique = which == 1;
			const auto& list = unique ? snap.r.uniquePlugins : snap.r.protectedPlugins;
			G.separatorText(unique ? "Never autosorted (still part of outfits)" : "Protected: never moved by the Hold (bodies, physics, wigs)");
			G.pushID(7000 + which);
			for (int i = 0; i < static_cast<int>(list.size()); ++i) {
				G.pushID(i);
				if (G.button("Remove", ImVec2{})) Task([unique, p = list[i]]() { DoEditPlugins(unique, p, false); });
				G.sameLine(0.0f, -1.0f);
				Wrapped(list[i]);
				G.popID();
			}
			G.setNextItemWidth(360.0f);
			G.inputTextWithHint("##plugin", "MyMod.esp or MyMod*", add[which], sizeof(add[which]), 0, nullptr, nullptr);
			G.sameLine(0.0f, -1.0f);
			if (G.button("Add", ImVec2{}) && add[which][0] != '\0') {
				Task([unique, p = std::string(add[which])]() { DoEditPlugins(unique, p, true); });
				add[which][0] = '\0';
			}
			G.popID();
		}
	}

	void __stdcall RenderMaintenance()
	{
		if (!G.ok) return;
		RequestRefresh();
		std::scoped_lock l(lock);

		G.separatorText("State");
		if (!snap.inGame) {
			Dim("No game is loaded, or Kraous Hold.esp is missing / older than the DLL (see KraousHold.log).");
		} else {
			int items = 0;
			for (const int n : snap.vaultCount) items += n;
			int pieces = 0;
			for (const int n : snap.rackCount) pieces += n;
			Wrapped(std::format("{} items in the vaults, {} in the Armor Racks. Echo of the Hold: {}. Summons left today: {} of {}.", items, pieces,
				snap.echoOut ? "out" : "away", snap.summonsLeft, snap.summonLimit));
			if (snap.scene) Dim("An OStim scene is running: the Hold is closed until it ends.");
		}
		if (snap.halted) Wrapped("Kraous's Hold has STOPPED itself: an item move did not add up. Nothing was deleted. Load a save, and keep KraousHold.log.");
		if (!snap.configNote.empty()) Wrapped(snap.configNote);   // v0.4.7
		if (!snap.status.empty()) Dim(snap.status);

		G.separatorText("Log");
		if (G.button("Open KraousHold.log", ImVec2{ 280.0f, 0.0f })) Task([]() { DoOpenLog(); });
		Tip("Opens the log in your text editor (the game stays running behind it).");
		Dim(logWhere.empty() ? std::string("KraousHold.log, in the SKSE folder under Documents\\My Games (the vaults are listed in KraousHold_vaults.csv beside it, with every save).") :
								logWhere + "   (the vaults are listed in KraousHold_vaults.csv beside it, written with every save)");

		G.separatorText("Uninstalling");
		Wrapped("\"Return everything\" moves every item from the vaults and racks back to you, each move checked. Do it before you remove the mod. You will be over-encumbered.");
		if (!snap.inGame) {
			Dim("Load a game first.");
		} else if (!confirmReturn.load()) {
			if (G.button("Return everything to me", ImVec2{ 320.0f, 0.0f })) confirmReturn = true;
		} else {
			Wrapped("Really bring everything back?");
			if (G.button("Yes, return everything", ImVec2{ 320.0f, 0.0f })) {
				confirmReturn = false;
				Task([]() { DoReturnEverything(); });
			}
			G.sameLine(0.0f, -1.0f);
			if (G.button("No", ImVec2{ 120.0f, 0.0f })) confirmReturn = false;
		}
	}

	// ------------------------------------------------------------------ setup (kDataLoaded, main thread)
	inline bool Load()
	{
		const auto mod = REX::W32::GetModuleHandleW(L"SKSEMenuFramework");
		if (!mod) {
			SKSE::log::error("menu: SKSE Menu Framework is not installed - Kraous Hold's menus are off (it is a requirement)");
			return false;
		}
		std::string missing;
#define KH_FN(member, name)                                                                   \
	G.member = reinterpret_cast<decltype(G.member)>(REX::W32::GetProcAddress(mod, name)); \
	if (!G.member) missing += std::string(name) + " ";
		KH_FN(addSectionItem, "AddSectionItem")
		KH_FN(addWindow, "AddWindow")
		KH_FN(begin, "igBegin")
		KH_FN(end, "igEnd")
		KH_FN(setNextWindowPos, "igSetNextWindowPos")
		KH_FN(setNextWindowSizeConstraints, "igSetNextWindowSizeConstraints")
		KH_FN(setNextWindowBgAlpha, "igSetNextWindowBgAlpha")
		KH_FN(setNextWindowFocus, "igSetNextWindowFocus")
		KH_FN(setWindowFontScale, "igSetWindowFontScale")
		KH_FN(getMainViewport, "igGetMainViewport")
		KH_FN(selectable, "igSelectable_Bool")
		KH_FN(button, "igButton")
		KH_FN(checkbox, "igCheckbox")
		KH_FN(sliderInt, "igSliderInt")
		KH_FN(inputTextWithHint, "igInputTextWithHint")
		KH_FN(sameLine, "igSameLine")
		KH_FN(separator, "igSeparator")
		KH_FN(separatorText, "igSeparatorText")
		KH_FN(spacing, "igSpacing")
		KH_FN(textWrappedV, "igTextWrappedV")
		KH_FN(textDisabledV, "igTextDisabledV")
		KH_FN(setTooltipV, "igSetTooltipV")
		KH_FN(isItemHovered, "igIsItemHovered")
		KH_FN(isItemActive, "igIsItemActive")
		KH_FN(setKeyboardFocusHere, "igSetKeyboardFocusHere")
		KH_FN(isKeyPressed, "igIsKeyPressed_Bool")
		KH_FN(pushID, "igPushID_Int")
		KH_FN(popID, "igPopID")
		KH_FN(beginChild, "igBeginChild_Str")
		KH_FN(endChild, "igEndChild")
		KH_FN(indent, "igIndent")
		KH_FN(unindent, "igUnindent")
		KH_FN(setNextItemWidth, "igSetNextItemWidth")
		KH_FN(collapsingHeader, "igCollapsingHeader_TreeNodeFlags")
#undef KH_FN
		// v0.4.8: optional, so a framework without it still gives the menus (the first entry is then focused without its highlight)
		G.navShowHighlight = reinterpret_cast<decltype(G.navShowHighlight)>(REX::W32::GetProcAddress(mod, "igNavRestoreHighlightAfterMove"));
		if (!G.navShowHighlight) SKSE::log::info("menu: this SKSE Menu Framework has no igNavRestoreHighlightAfterMove - a page's first entry is focused without its highlight");
		if (!missing.empty()) {
			SKSE::log::error("menu: this SKSE Menu Framework lacks: {}- Kraous Hold's menus are off (update the framework)", missing);
			return false;
		}
		using version_t = const char* (*)();
		const auto imguiVersion = reinterpret_cast<version_t>(REX::W32::GetProcAddress(mod, "igGetVersion"));
		const std::string version = imguiVersion ? imguiVersion() : "?";
		SKSE::log::info("menu: SKSE Menu Framework found (Dear ImGui {})", version);
		getKeyName = reinterpret_cast<decltype(getKeyName)>(REX::W32::GetProcAddress(mod, "igGetKeyName"));   // optional (v0.4.0)
		if (version != "1.90.8")
			SKSE::log::warn("menu: the menus were tested with Dear ImGui 1.90.8 (SKSE Menu Framework 3.14); this one is {}. B / Esc are found by name; if the "
							"storage window sits in the wrong place or a menu looks wrong, send KraousHold.log to the author", version);
		if (const auto dir = SKSE::log::log_directory()) {   // v0.4.0: the real folder (it differs between GOG and Steam)
			const auto u8 = (*dir / "KraousHold.log").u8string();
			logWhere.assign(reinterpret_cast<const char*>(u8.data()), u8.size());
		}
		G.ok = true;
		return true;
	}

	inline void Register()
	{
		if (!Load()) return;
		Refresh();
		window = G.addWindow(RenderWindow);
		if (window) {
			window->blockInput.store(true);
			Door::openUI = [](Place::Kind a_kind, RE::ObjectRefHandle a_door) { OpenDialogue(a_kind, a_door); };
		} else {
			SKSE::log::error("menu: the framework did not give a window - doorways will not open");
		}
		G.addSectionItem("Kraous's Hold/Settings", RenderSettings);
		G.addSectionItem("Kraous's Hold/Sorting rules", RenderRules);
		G.addSectionItem("Kraous's Hold/Armor Racks and locks", RenderRacks);
		G.addSectionItem("Kraous's Hold/Protected plugins", RenderPlugins);
		G.addSectionItem("Kraous's Hold/Maintenance", RenderMaintenance);
		SKSE::log::info("menu: storage window {} and 5 config pages added", window ? "ready" : "MISSING");
	}
}
