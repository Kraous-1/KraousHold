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
// Kraous Hold - core: constants, the ESP FormID contract, forms, per-save state, settings.json, rules.json, small helpers.
// Included from main.cpp (one translation unit, the same layout as Lightbringer's plugin).
#pragma once

namespace KH
{
	constexpr std::string_view kPluginFile = "Kraous Hold.esp"sv;
	constexpr const char*      kBuild = "v0.6.0 (release 1.3: three new vaults - Enchanted for enchanted gear, off by default, and Keepsakes and To Be Sold, both filled by hand; v0.5.1: outfit lists with shared pieces; v0.4.9: a dropped strongbox / urn item no longer comes back)";
	constexpr RE::FormID       kPlayerRefID = 0x14;

	using Clock = std::chrono::steady_clock;
	using Json = nlohmann::json;

	// ------------------------------------------------------------------ the engine-call check (v0.3.2; v0.4.0: the GPL library)
	// A call like pc->IsInCombat() goes through the game's own function table, by position. The position is fixed when this
	// DLL is compiled, from CommonLibSSE-NG's headers. Release 4.39.3 (the MIT one, up to v0.3.2) listed one function too many
	// in TESObjectREFR ("Unk_8C"), so every later one sat one place off until the header was patched (test 2: "in battle"
	// inside a shop). v0.4.0 is built on the GPL library (alandtse/CommonLibSSE-NG release 20.1.0, pinned by commit in
	// build.bat) so that ONE DLL runs on Skyrim 1.5.97, 1.6.x and 1.7.x; that library does not have the bad line.
	//
	// Three guards, because this plugin moves the player's items:
	//   Check()      at start-up: the table positions this DLL was really compiled with, against the positions that were proven
	//                in the game (read from SkyrimSE.exe 1.6.1179 on 2026-12-12, or seen working in Kraous's tests). A difference =
	//                wrong library headers: Kraous Hold stays idle.
	//   Hard()       known answers: an engine call whose right answer cannot differ in a working game. On a game whose file
	//                could not be read (Skyrim 1.7.x is encrypted on disk) a wrong answer switches Kraous Hold off for the
	//                session; on the audited games it is a warning. Soft() only writes to the log.
	//   the rehearsal (KHItems.h, MoveProbe): before the first real move of a session, Kraous Hold's own token is added to an
	//                Armor Rack, moved to another and removed, with every count checked. On ANY game a wrong count halts.
	// What was checked for the port: tools\gpl_port\README.txt (same table positions, member offsets and Address Library IDs
	// as the v0.3.2 build; every ID exists in the 1.7.104 address file).
	// RULE: a new virtual engine function the code depends on gets a row in Check(), and a known answer where one exists.
	namespace Engine
	{
		inline bool failed = false;   // for the whole session: Check() failed, or a Hard() answer was wrong on a game that was not audited

		// MSVC: a pointer to a virtual member function points at a "vcall" stub: mov rax,[rcx]; jmp [rax+N]. N / 8 is the position.
		// -1 = the stub was not recognised (another compiler): nothing is concluded from that.
		template <class Fn>
		inline int SlotOf(Fn a_fn)
		{
			const std::uint8_t* p = nullptr;
			std::memcpy(&p, &a_fn, sizeof(p));
			if (!p) return -1;
			if (p[0] == 0xE9) {   // an incremental-link jump in front of the stub
				std::int32_t rel = 0;
				std::memcpy(&rel, p + 1, sizeof(rel));
				p += 5 + rel;
			}
			if (p[0] != 0x48 || p[1] != 0x8B || p[2] != 0x01 || p[3] != 0xFF) return -1;
			if (p[4] == 0x20) return 0;
			if (p[4] == 0x60) return p[5] / 8;
			if (p[4] == 0xA0) {
				std::uint32_t off = 0;
				std::memcpy(&off, p + 5, sizeof(off));
				return static_cast<int>(off / 8);
			}
			return -1;
		}

		// entries of one of the game's function tables. A table ends where the next table's header begins: a pointer into the
		// game's read-only data. (Counting "while it points into the game's code" would stop early at an entry another mod hooked.)
		inline int TableSize(std::uintptr_t a_table, std::uintptr_t a_rdataLo, std::uintptr_t a_rdataHi)
		{
			if (!a_table) return -1;
			const auto* p = reinterpret_cast<const std::uintptr_t*>(a_table);
			int         n = 0;
			while (n < 0x400 && p[n] != 0 && !(p[n] >= a_rdataLo && p[n] < a_rdataHi)) ++n;
			return n;
		}

		inline std::string GameVersion() { return REL::Module::get().version().string("."sv); }

		// the games whose function tables were read from the game file itself (2026-12-12, with Lightbringer's audit).
		// 1.7.x joins this list once a Steam 1.7 test log shows every known answer right.
		inline bool Audited()
		{
			const auto ver = REL::Module::get().version();
			return ver == REL::Version(1, 6, 1179, 0) || ver == REL::Version(1, 6, 1170, 0) || ver == REL::Version(1, 5, 97, 0);
		}

		inline bool Check()
		{
			static int done = 0;   // 0 = not run, 1 = passed, 2 = failed (run once a session: the answer cannot change)
			if (done) return done == 1;
			struct Row
			{
				const char* name;
				int         built;
				int         game;
			};
			using KeywordFn = bool (RE::BGSKeywordForm::*)(const RE::BGSKeyword*) const;
			const Row rows[] = {
				// TESObjectREFR. ResetInventory is the last one before 4.39.3's bad line, GetFireNode the first after, UnequipItem the table's last.
				{ "TESObjectREFR::RemoveItem", SlotOf(&RE::TESObjectREFR::RemoveItem), 0x56 },                       // every item move
				{ "TESObjectREFR::AddObjectToContainer", SlotOf(&RE::TESObjectREFR::AddObjectToContainer), 0x5A },   // pack up, the rehearsal
				{ "TESObjectREFR::Get3D2", SlotOf(&RE::TESObjectREFR::Get3D2), 0x70 },                               // inside Get3D() / Is3DLoaded()
				{ "TESObjectREFR::Disable", SlotOf(&RE::TESObjectREFR::Disable), 0x89 },
				{ "TESObjectREFR::ResetInventory", SlotOf(&RE::TESObjectREFR::ResetInventory), 0x8A },
				{ "TESObjectREFR::GetFireNode", SlotOf(&RE::TESObjectREFR::GetFireNode), 0x8B },
				{ "TESObjectREFR::GetSaveParentCell", SlotOf(&RE::TESObjectREFR::GetSaveParentCell), 0x97 },         // inside GetParentCell()
				{ "TESObjectREFR::IsDead", SlotOf(&RE::TESObjectREFR::IsDead), 0x99 },
				{ "TESObjectREFR::UnequipItem", SlotOf(&RE::TESObjectREFR::UnequipItem), 0xA1 },
				{ "Actor::IsInCombat", SlotOf(&RE::Actor::IsInCombat), 0xE3 },
				// forms
				{ "TESForm::SetDelete", SlotOf(&RE::TESForm::SetDelete), 0x23 },
				{ "TESForm::GetFormEditorID", SlotOf(&RE::TESForm::GetFormEditorID), 0x32 },
				{ "MagicItem::IsFood", SlotOf(&RE::MagicItem::IsFood), 0x5D },
				{ "BGSKeywordForm::HasKeyword", SlotOf(static_cast<KeywordFn>(&RE::BGSKeywordForm::HasKeyword)), 0x04 },
				{ "TESFullName::GetFullName", SlotOf(&RE::TESFullName::GetFullName), 0x05 },
				// the placement rays
				{ "bhkWorld::PickObject", SlotOf(&RE::bhkWorld::PickObject), 0x33 },
			};
			bool good = true;
			int  unread = 0;
			for (const auto& r : rows) {
				if (r.built < 0) {
					++unread;
				} else if (r.built != r.game) {
					good = false;
					SKSE::log::critical("engine check: {} was built at position 0x{:X}, the game has it at 0x{:X}", r.name, r.built, r.game);
				}
			}
			if (!good) {
				SKSE::log::critical("engine check FAILED: this DLL was built with CommonLibSSE-NG headers that do not match the game (the pinned "
									"library version in build.bat was changed, or its headers were edited). Kraous Hold stays idle: it will not move anything.");
				failed = true;
				done = 2;
				return false;
			}
			if (unread) {
				SKSE::log::warn("engine check: {} of {} call positions could not be read (not a Visual Studio build?)", unread, std::size(rows));
			} else {
				SKSE::log::info("engine check: {} of {} call positions match the game", std::size(rows), std::size(rows));
			}

			// the running game's own tables (the same sizes in SE 1.5.97, Steam AE 1.6.1170, GOG AE 1.6.1179, and by its Address
			// Library file in 1.7.104). A difference is reported, not fatal: the rows above guard against wrong headers, the
			// known answers and the rehearsal guard on a game whose file could not be read.
			struct Table
			{
				const char*    name;
				std::uintptr_t address;
				int            size;
			};
			const auto  rdata = REL::Module::get().segment(REL::Segment::rdata);
			const auto  lo = rdata.address();
			const auto  hi = lo + rdata.size();
			const Table tables[] = {
				{ "TESObjectREFR", RE::VTABLE_TESObjectREFR[0].address(), 0xA2 },
				{ "Actor", RE::VTABLE_Actor[0].address(), 0x128 },
				{ "Character", RE::VTABLE_Character[0].address(), 0x12A },
				{ "PlayerCharacter", RE::VTABLE_PlayerCharacter[0].address(), 0x12F },
			};
			const bool audited = Audited();
			int        odd = 0;
			for (const auto& t : tables) {
				const int n = TableSize(t.address, lo, hi);
				if (n != t.size) {
					++odd;
					SKSE::log::warn("engine check: the game's {} table has 0x{:X} entries, the audited games have 0x{:X}", t.name, n, t.size);
				} else if (!audited) {
					SKSE::log::info("engine check: the game's {} table has 0x{:X} entries, the same as the audited games", t.name, n);
				}
			}
			if (odd) {
				SKSE::log::warn("engine check: {} of the game's tables differ from the audited games (game {}): the known answers after loading a "
								"save and the rehearsal before the first move decide; send KraousHold.log to the author", odd, GameVersion());
			} else {
				SKSE::log::info("engine check: the game's tables match (TESObjectREFR 0xA2, Actor 0x128, Character 0x12A, PlayerCharacter 0x12F); game {}{}",
					GameVersion(), audited ? "" : " (not one of the games audited from the game file, 1.5.97 / 1.6.1170 / 1.6.1179: the known answers and the rehearsal decide)");
			}
			done = 1;
			return true;
		}

		// Known answers. Main thread only. Each one is written to the log the first time it is asked in a session, and every
		// time it is wrong. Hard() returns false when Kraous Hold has to go idle (a wrong answer on a game that was not audited).
		inline bool Answer(const char* a_name, bool a_got, bool a_want, bool a_hard)
		{
			static std::unordered_set<std::string> seen;
			const bool                             first = seen.insert(a_name).second;
			if (a_got == a_want) {
				if (first) SKSE::log::info("selfcheck: {}: {} (expected)", a_name, a_got);
				return true;
			}
			if (!a_hard) {
				SKSE::log::warn("selfcheck: {}: {} (expected {}) - noted only; send KraousHold.log to the author if something looks wrong in game", a_name, a_got, a_want);
				return true;
			}
			if (Audited()) {
				SKSE::log::warn("selfcheck: {}: {} (expected {}) - unexpected on game {}; send KraousHold.log to the author", a_name, a_got, a_want, GameVersion());
				return true;
			}
			SKSE::log::critical("selfcheck FAILED on game {}: {}: {} (expected {}). Engine calls do not reach the right game functions on this game "
								"version, so Kraous Hold switches itself off for this session. Nothing was moved or deleted. Send KraousHold.log to the author.",
				GameVersion(), a_name, a_got, a_want);
			failed = true;
			return false;
		}
		inline bool Hard(const char* a_name, bool a_got, bool a_want) { return Answer(a_name, a_got, a_want, true); }
		inline void Soft(const char* a_name, bool a_got, bool a_want) { Answer(a_name, a_got, a_want, false); }
	}

	// ------------------------------------------------------------------ the ESP FormID contract
	// Local FormIDs inside "Kraous Hold.esp" (ESL-flagged, so they must stay in 0x800..0xFFF). The Python ESP builder (build
	// step 3) creates exactly these records. FROZEN after the first public release: add new IDs, never renumber.
	namespace ID
	{
		constexpr RE::FormID kHoldCell = 0x800;       // CELL  the hidden vault interior (has a door, so `coc` reaches it)
		constexpr RE::FormID kPower = 0x801;          // SPEL  Call the Hold (lesser power)
		constexpr RE::FormID kPowerEffect = 0x802;    // MGEF  its script-less effect
		constexpr RE::FormID kLedger = 0x803;         // BOOK  Kraous's Ledger (teaches the power)
		constexpr RE::FormID kEchoBase = 0x804;       // ACTI  Echo of the Hold
		constexpr RE::FormID kStrongboxBase = 0x805;  // ACTI  Kraous's Strongbox (placed)
		constexpr RE::FormID kUrnBase = 0x806;        // ACTI  Alms Urn of the Hold (placed)
		constexpr RE::FormID kStrongboxItem = 0x807;  // MISC  Kraous's Strongbox (carried)
		constexpr RE::FormID kUrnItem = 0x808;        // MISC  Alms Urn of the Hold (carried)
		constexpr RE::FormID kStrongboxRecipe = 0x809;  // COBJ
		constexpr RE::FormID kUrnRecipe = 0x80A;        // COBJ
		constexpr RE::FormID kEchoShader = 0x80B;     // EFSH  the Echo's ghost shader (optional: missing = no shader)
		// 0x80C / 0x80D / 0x80E: not used (2026-12-12: each vault and rack has its own named CONT base, 0x860.. / 0x870..;
		// the ledger is laid on Warmaiden's counter by the DLL, so the ESP never edits a vanilla cell)
		// 0x80F ECZN never-reset zone, 0x810 `coc` marker, 0x811 exit door, 0x812..0x81C floor and lights (the vault cell)
		constexpr RE::FormID kVaultFirst = 0x820;     // REFR  0x820 + category (16: 0x820..0x82F; 0x82D..0x82F are new in v0.6.0), persistent
		constexpr RE::FormID kRackFirst = 0x830;      // REFR  0x830 + rack (30: 0x830..0x84D; 0x844..0x84D since v0.4.2), persistent
		constexpr RE::FormID kEchoRef = 0x850;        // REFR  the one Echo of the Hold: persistent, starts disabled in the vault cell
		constexpr RE::FormID kExitRef = 0x88F;        // REFR  v0.4.5 (ESP v0.4.5): the vault's door, an activator (base 0x88E), no load link
		constexpr RE::FormID kWardrobe = 0x8FB;       // SPEL  v0.4.8 (ESP v0.4.9): Kraous's Wardrobe, a lesser power (optional: missing = no such power)
		// 0x8FC MGEF its script-less effect
		// 0x860..0x86F CONT the vaults' bases ("Kraous's Hold: Armor" ...; 0x86D..0x86F are new in v0.6.0),
		// 0x870..0x88D CONT the racks' bases ("Armor Rack 1" ...; 0x884..0x88D since v0.4.2)
	}

	// Skyrim.esm: where the DLL lays Kraous's Ledger (once per save, the first time the player is in Warmaiden's)
	constexpr RE::FormID kWarmaidensCell = 0x0001DB4E;   // WhiterunWarmaidens
	constexpr float      kLedgerX = -64.0f, kLedgerY = 20.0f, kLedgerZ = 142.4f, kLedgerRotZ = 4.712389f;   // on the counter

	// ------------------------------------------------------------------ categories (the order is the vault order: FROZEN)
	enum Cat : int
	{
		kArmor = 0,
		kWeapons,
		kAmmo,
		kIngredients,
		kPotions,
		kFood,
		kMaterials,
		kGems,
		kSoulGems,
		kBooks,
		kSpellTomes,
		kScrolls,
		kMisc,
		// v0.6.0 (release 1.3): three more, AFTER the old thirteen, whose numbers are in saves, in settings and in the ESP's FormIDs
		kEnchanted = 13,   // enchanted weapons, armor, clothes, jewelry and staves, while its Autosort tick is on (off by default)
		kKeepsakes,        // filled by hand: Autosort never puts anything there
		kToBeSold,         // filled by hand
		kCatCount
	};
	constexpr std::array<const char*, kCatCount> kCatKey{ "armor", "weapons", "ammo", "ingredients", "potions", "food", "materials",
		"gems", "soulgems", "books", "spelltomes", "scrolls", "misc", "enchanted", "keepsakes", "tobesold" };
	constexpr std::array<const char*, kCatCount> kCatName{ "Armor", "Weapons", "Ammo", "Ingredients", "Potions and Poisons",
		"Food and Drink", "Crafting Materials", "Gems and Jewelry", "Soul Gems", "Books", "Spell Tomes", "Scrolls", "Misc", "Enchanted", "Keepsakes",
		"To Be Sold" };
	// v0.6.0 (release 1.3, Kraous 2026-12-27): the three new vaults.
	//   Enchanted   takes enchanted weapons, armor, clothes, jewelry and staves while its Autosort tick is on (off by default, and
	//               off is exactly release 1.2). An item's KIND stays what Categorize says (KHItems.h); KHVault.h splits the copies.
	//   Keepsakes, To Be Sold   are filled by hand: Autosort never puts anything there, and they have no tick, no "keep" number
	//               and no exceptions list.
	//   None of the three lends to a crafting station.
	constexpr int kCatCore = 13;   // the vaults every Kraous Hold.esp has (0x820..0x82C); the others need the ESP of v0.6.0 or later
	static_assert(kMisc + 1 == kCatCore && kEnchanted == kCatCore, "the old thirteen keep their numbers");
	static_assert(ID::kVaultFirst + static_cast<RE::FormID>(kCatCount) <= ID::kRackFirst, "the vault FormIDs must end before the racks begin");
	// the order of every list the player sees (Kraous 2026-12-27); the numbers themselves never change
	constexpr std::array<int, kCatCount> kCatMenu{ kArmor, kWeapons, kEnchanted, kAmmo, kIngredients, kPotions, kFood, kMaterials, kGems, kSoulGems,
		kBooks, kSpellTomes, kScrolls, kMisc, kKeepsakes, kToBeSold };
	constexpr bool MenuOrderComplete()
	{
		unsigned seen = 0;
		for (const int c : kCatMenu) seen |= 1u << c;
		return seen == (1u << kCatCount) - 1u;
	}
	static_assert(MenuOrderComplete(), "the menu order names every category once");
	constexpr bool HandFilled(int a_cat) { return a_cat == kKeepsakes || a_cat == kToBeSold; }
	constexpr bool MayLend(int a_cat) { return a_cat >= 0 && a_cat < kCatCore; }

	constexpr int kRackMax = 30;    // containers in the ESP (v0.4.2, Kraous 2026-12-14: was 20; racks 21..30 are REFR 0x844..0x84D)
	constexpr int kRackMin = 20;    // an ESP from before v0.4.2 has 20: the DLL then offers 20 (Forms::rackCount)

	// v0.4.1: the Echo's sounds (vanilla sound descriptors, no new audio). settings.json holds EditorIDs; these are the defaults
	// and their Skyrim.esm FormIDs (read from Skyrim.esm 2026-12-14), used if the game does not find the default by EditorID.
	constexpr const char* kSoundAppearDefault = "MAGWardTestCastSD";
	constexpr const char* kSoundFadeDefault = "MAGWardDropSD";
	constexpr RE::FormID  kSoundAppearID = 0x0003D118;
	constexpr RE::FormID  kSoundFadeID = 0x0004FA3B;
	constexpr RE::FormID  kDwarvenScrapMetal = 0x000C886A;   // Skyrim.esm: the one smelter-only material without a material keyword
	constexpr int kRackStart = 5;   // unlocked on a new save
	constexpr int kRackFloor = 1;   // v0.4.5: "-1 rack" stops here

	// ------------------------------------------------------------------ small helpers
	inline std::string Lower(std::string_view a)
	{
		std::string s(a);
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	// case must already match (both lower-cased). '*' = any run, '?' = one character. No wildcard = exact match.
	inline bool Glob(std::string_view pat, std::string_view text)
	{
		std::size_t p = 0, t = 0, star = std::string_view::npos, mark = 0;
		while (t < text.size()) {
			if (p < pat.size() && (pat[p] == '?' || pat[p] == text[t])) {
				++p, ++t;
			} else if (p < pat.size() && pat[p] == '*') {
				star = p++;
				mark = t;
			} else if (star != std::string_view::npos) {
				p = star + 1;
				t = ++mark;
			} else {
				return false;
			}
		}
		while (p < pat.size() && pat[p] == '*') ++p;
		return p == pat.size();
	}

	inline std::string PluginOf(const RE::TESForm* a_form)   // lower-cased file name of the plugin that first defines the form ("" = made in game)
	{
		if (!a_form || a_form->IsDynamicForm()) return {};
		const auto file = a_form->GetFile(0);
		return file ? Lower(file->GetFilename()) : std::string{};
	}

	inline std::string FormKey(const RE::TESForm* a_form)   // "Skyrim.esm|0x00012EB7" (load-order independent), for logs, the CSV and rules
	{
		if (!a_form) return "none";
		const auto id = a_form->GetFormID();
		if (a_form->IsDynamicForm()) return std::format("(made in game)|0x{:08X}", id);
		const auto file = a_form->GetFile(0);
		const auto local = (id >> 24) == 0xFE ? (id & 0xFFF) : (id & 0xFFFFFF);
		return std::format("{}|0x{:06X}", file ? file->GetFilename() : "?"sv, local);
	}

	inline const char* NameOf(const RE::TESForm* a_form)
	{
		const char* n = a_form ? a_form->GetName() : nullptr;
		return n ? n : "";
	}

	// v0.4.5 (code review 2026-12-14, finding 1): ONE lock for everything this plugin keeps in memory. Kraous's log of 2026-12-14: the
	// co-save callbacks run on the main thread, and the first queued tasks after every load ran on another thread, a new one for
	// each load. Nothing showed that the two overlap, and nothing ruled it out; if they did, a task would read placed / drops /
	// Locked / the loan ledger while OnRevert and OnLoad rebuild them. So every way into the plugin's state takes the Gate first:
	// each queued task (Task below), the three co-save callbacks (KHSave.h), SKSE's messages (main.cpp) and the one event handler
	// that works at once (the crafting station, KHSinks.h). The menus' render thread never takes it (it only reads its own copy
	// under Menu::lock and queues tasks); where both are held the order is always Gate, then Menu::lock.
	// It is recursive (a task may run an engine call that sends an event back into the plugin on the same thread) and it NEVER
	// waits for ever: after 2 seconds the caller goes on without it, exactly as every version before this did, and the log says
	// so. A lock that could freeze a load would be worse than the fault it guards against.
	// v0.4.7 (the log of 2026-12-18): in the running game SKSE ran the tasks on three worker threads, and on the main thread only
	// while a menu paused the game. So "the main thread" in this source means "inside an SKSE task or a game callback".
	inline std::recursive_timed_mutex Gate;
	struct GateLock
	{
		bool held;
		// a_skips (v0.4.7): the caller does not run at all when the lock is not free (TaskThatCanWait below)
		explicit GateLock(const char* a_who, bool a_skips = false) :
			held(Gate.try_lock_for(2s))
		{
			if (!held)
				SKSE::log::error("gate: {} waited 2 s for Kraous Hold's lock and {} - send KraousHold.log to the author", a_who,
					a_skips ? "skips this run" : "goes on without it");
		}
		~GateLock()
		{
			if (held) Gate.unlock();
		}
		GateLock(const GateLock&) = delete;
		GateLock& operator=(const GateLock&) = delete;
	};

	inline void Task(std::function<void()> a_fn)
	{
		SKSE::GetTaskInterface()->AddTask([fn = std::move(a_fn)]() {
			const GateLock gate("a queued task");
			fn();
		});
	}

	// v0.4.7 (review 2026-12-18, D4): for work that loses nothing by waiting for its next turn (the half-second tick, a fade step,
	// a menu snapshot). When the Gate is not free within 2 s the task does not run, instead of going on unlocked. a_queued: the
	// caller's "one is waiting" flag; it is cleared when the task has had its turn, run or not, so the next one can be queued
	// (and none is queued while this one still waits for the lock).
	inline void TaskThatCanWait(std::function<void()> a_fn, std::atomic<bool>* a_queued = nullptr)
	{
		SKSE::GetTaskInterface()->AddTask([fn = std::move(a_fn), a_queued]() {
			const GateLock gate("a task that can wait", true);
			if (a_queued) a_queued->store(false);
			if (gate.held) fn();
		});
	}

	// ------------------------------------------------------------------ settings.json (Data\SKSE\Plugins\KraousHold\settings.json)
	inline const std::filesystem::path kConfigDir{ "Data/SKSE/Plugins/KraousHold" };
	inline constexpr int               kSummonMax = 10;   // v0.4.8 (Kraous 2026-12-20, after the first Nexus comments): was 5; the default stays 3

	struct Settings
	{
		int  summonsPerDay{ 3 };            // 1..kSummonMax
		bool protectFavorites{ true };      // favourited items are never moved by autosort, swaps or crafting returns
		bool craftFromStorage{ true };      // the crafting loan (method A)
		bool notices{ true };               // short corner messages
		bool blockWhenControlsLocked{ true };  // the OStim fallback: refuse while the player has no movement control
		bool reopenAfterVault{ true };      // closing a vault's container menu brings the Hold's dialogue back
		std::array<bool, kCatCount> autosort{};   // which categories Autosort / Unburden moves
		std::array<int, kCatCount>  keep{};       // keep this many of each item on the player (0..5)
		std::array<bool, kCatCount> lend{};       // which vaults lend to a crafting station
		float placeDistance{ 110.0f };      // how far in front of the player a doorway is placed
		float placeMaxSlopeDeg{ 30.0f };
		float placeMaxSink{ 12.0f };        // how far a doorway may sink on a slope so no corner floats
		float faceEchoDeg{ 180.0f };        // heading added to the player's (180 = the front faces the player; tuned with the meshes)
		float faceStrongboxDeg{ 180.0f };
		float faceUrnDeg{ 0.0f };
		// v0.4.1
		bool        swapShields{ false };     // Armor Racks leave a shield alone unless this is on (Kraous 2026-12-13 00:55)
		bool        lidAnimation{ true };     // the Echo's / strongbox's lid opens while the Hold's menu is up
		bool        sounds{ true };           // the Echo's appear / fade sounds
		std::string soundAppear{ kSoundAppearDefault };   // EditorID of a sound descriptor; "" = none
		std::string soundFade{ kSoundFadeDefault };
		float       soundVolume{ 1.0f };      // 0..1
		// v0.4.3
		bool  fade{ true };              // the Echo fades in when it is called and out when it is sent back (KHPlace.h)
		float fadeInSeconds{ 0.8f };     // 0.1..3
		float fadeOutSeconds{ 0.6f };    // 0.1..3
		// v0.4.5: "info" (default: start, load, every item moved, every action, every problem), "debug" (adds the lid, fade, menu
		// timing and event lines: for bug reports), "warn" (problems only)
		std::string logLevel{ "info" };
		void        ApplyLogLevel() const
		{
			const auto level = logLevel == "debug" ? spdlog::level::debug : logLevel == "warn" ? spdlog::level::warn : spdlog::level::info;
			if (const auto logger = spdlog::default_logger()) {
				logger->set_level(level);
				logger->flush_on(level == spdlog::level::debug ? spdlog::level::debug : spdlog::level::info);   // every line written is on disk at once
			}
		}

		Settings()
		{
			// defaults (master doc): ingredients, books (not spell tomes), food, crafting materials, soul gems
			autosort[kIngredients] = autosort[kBooks] = autosort[kFood] = autosort[kMaterials] = autosort[kSoulGems] = true;
			// crafting lends from the material vaults only - never from Armor, Weapons, Ammo, Potions, Books, Spell Tomes, Scrolls
			lend[kIngredients] = lend[kFood] = lend[kMaterials] = lend[kGems] = lend[kSoulGems] = lend[kMisc] = true;
		}

		[[nodiscard]] int SummonLimit() const { return std::clamp(summonsPerDay, 1, kSummonMax); }

		[[nodiscard]] Json ToJson() const
		{
			Json j;
			j["version"] = 1;
			j["summonsPerDay"] = summonsPerDay;
			j["protectFavorites"] = protectFavorites;
			j["craftFromStorage"] = craftFromStorage;
			j["logLevel"] = logLevel;
			j["notices"] = notices;
			j["blockWhenControlsLocked"] = blockWhenControlsLocked;
			j["reopenAfterVault"] = reopenAfterVault;
			for (int c = 0; c < kCatCount; ++c) {   // v0.6.0: a hand-filled vault has no Autosort tick and no "keep"; only the old thirteen may lend
				if (!HandFilled(c)) {
					j["autosort"][kCatKey[c]] = autosort[c];
					j["keepOnYou"][kCatKey[c]] = keep[c];
				}
				if (MayLend(c)) j["craftLendVaults"][kCatKey[c]] = lend[c];
			}
			j["placement"] = { { "distance", placeDistance }, { "maxSlopeDeg", placeMaxSlopeDeg }, { "maxSink", placeMaxSink },
				{ "faceEchoDeg", faceEchoDeg }, { "faceStrongboxDeg", faceStrongboxDeg }, { "faceUrnDeg", faceUrnDeg } };
			j["swapShields"] = swapShields;
			j["lidAnimation"] = lidAnimation;
			j["sounds"] = { { "enabled", sounds }, { "appear", soundAppear }, { "fade", soundFade }, { "volume", soundVolume } };
			j["fade"] = { { "enabled", fade }, { "inSeconds", fadeInSeconds }, { "outSeconds", fadeOutSeconds } };
			return j;
		}

		void FromJson(const Json& j)
		{
			summonsPerDay = std::clamp(j.value("summonsPerDay", summonsPerDay), 1, kSummonMax);
			protectFavorites = j.value("protectFavorites", protectFavorites);
			craftFromStorage = j.value("craftFromStorage", craftFromStorage);
			logLevel = Lower(j.value("logLevel", logLevel));   // v0.4.5
			if (logLevel != "debug" && logLevel != "warn") logLevel = "info";
			notices = j.value("notices", notices);
			blockWhenControlsLocked = j.value("blockWhenControlsLocked", blockWhenControlsLocked);
			reopenAfterVault = j.value("reopenAfterVault", reopenAfterVault);
			for (int c = 0; c < kCatCount; ++c) {
				// v0.6.0: the keys of a hand-filled vault, and the lend key of a vault that may not lend, are never read: whatever a
				// hand-edited file says, those stay off. A settings.json of release 1.2 has no "enchanted" key: Enchanted is then off.
				if (HandFilled(c)) {
					autosort[c] = false;
					keep[c] = 0;
				} else {
					if (j.contains("autosort")) autosort[c] = j["autosort"].value(kCatKey[c], autosort[c]);
					if (j.contains("keepOnYou")) keep[c] = std::clamp(j["keepOnYou"].value(kCatKey[c], keep[c]), 0, 5);
				}
				if (!MayLend(c))
					lend[c] = false;
				else if (j.contains("craftLendVaults"))
					lend[c] = j["craftLendVaults"].value(kCatKey[c], lend[c]);
			}
			if (j.contains("placement")) {
				const auto& p = j["placement"];
				placeDistance = std::clamp(p.value("distance", placeDistance), 40.0f, 400.0f);
				placeMaxSlopeDeg = std::clamp(p.value("maxSlopeDeg", placeMaxSlopeDeg), 5.0f, 60.0f);
				placeMaxSink = std::clamp(p.value("maxSink", placeMaxSink), 0.0f, 40.0f);
				faceEchoDeg = p.value("faceEchoDeg", faceEchoDeg);
				faceStrongboxDeg = p.value("faceStrongboxDeg", faceStrongboxDeg);
				faceUrnDeg = p.value("faceUrnDeg", faceUrnDeg);
			}
			swapShields = j.value("swapShields", swapShields);
			lidAnimation = j.value("lidAnimation", lidAnimation);
			if (j.contains("sounds") && j["sounds"].is_object()) {
				const auto& q = j["sounds"];
				sounds = q.value("enabled", sounds);
				soundAppear = q.value("appear", soundAppear);
				soundFade = q.value("fade", soundFade);
				soundVolume = std::clamp(q.value("volume", soundVolume), 0.0f, 1.0f);
			}
			if (j.contains("fade") && j["fade"].is_object()) {   // v0.4.3
				const auto& q = j["fade"];
				fade = q.value("enabled", fade);
				fadeInSeconds = std::clamp(q.value("inSeconds", fadeInSeconds), 0.1f, 3.0f);
				fadeOutSeconds = std::clamp(q.value("outSeconds", fadeOutSeconds), 0.1f, 3.0f);
			}
		}

		bool Save() const;
		void Load();
	};
	inline Settings S;

	inline bool WriteJsonFile(const std::filesystem::path& a_path, const Json& a_json)
	{
		try {
			std::error_code ec;
			std::filesystem::create_directories(a_path.parent_path(), ec);
			// write a temp file first, then swap it in: a crash mid-write never leaves half a config
			auto tmp = a_path;
			tmp += ".tmp";
			{
				std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
				if (!out) return false;
				out << a_json.dump(2, ' ', false, Json::error_handler_t::replace) << '\n';   // v0.4.7: text that is not UTF-8 (a plugin's file name) is written with a replacement mark; it used to stop every later save of the file
				if (!out.good()) return false;
			}
			std::filesystem::rename(tmp, a_path, ec);
			if (ec) {
				std::filesystem::remove(a_path, ec);
				std::filesystem::rename(tmp, a_path, ec);
			}
			return !ec;
		} catch (const std::exception& e) {
			SKSE::log::error("config: could not write {} ({})", a_path.string(), e.what());
			return false;
		}
	}

	inline std::optional<Json> ReadJsonFile(const std::filesystem::path& a_path)
	{
		std::ifstream in(a_path, std::ios::binary);
		if (!in) return std::nullopt;
		auto j = Json::parse(in, nullptr, false, true);   // no exceptions; // and /* */ comments allowed
		if (j.is_discarded() || !j.is_object()) {
			SKSE::log::error("config: {} is not valid JSON", a_path.string());   // v0.4.7: what happens next is said by KeepBadCopy
			return std::nullopt;
		}
		return j;
	}

	// v0.4.7 (review 2026-12-18, D1): a config file that could not be read is never lost. Up to v0.4.6 the built-in defaults (or a
	// half-read mix) were in memory, and the next change made in the menu wrote them over the player's own file. Now a file is
	// taken whole or not at all (Settings::Load, Rules::Load), and one that was not taken is copied to <name>.bad at once.
	inline std::string configNote;   // this session, for the Maintenance page ("" = both files were read)
	inline void        KeepBadCopy(const std::filesystem::path& a_path)
	{
		auto bad = a_path;
		bad += ".bad";
		std::error_code ec;
		std::filesystem::copy_file(a_path, bad, std::filesystem::copy_options::overwrite_existing, ec);
		const std::string name = a_path.filename().string();
		if (ec) {
			SKSE::log::error("config: {} could not be read and no copy of it could be kept ({}). The built-in defaults are in use; the file is replaced the "
			                 "next time a setting or rule is changed in the menu", name, ec.message());
		} else {
			SKSE::log::warn("config: {} could not be read - your file is kept as {}.bad. The built-in defaults are in use; {} is replaced the next time a "
			                "setting or rule is changed in the menu", name, name, name);
		}
		if (!configNote.empty()) configNote += ' ';
		configNote += name + " could not be read (see KraousHold.log): the built-in defaults are in use";
		configNote += ec ? "." : ", and your file is kept beside it as " + name + ".bad.";
	}

	// v0.4.7 (first review, finding 9): a swap that failed half way (WriteJsonFile) can leave only <name>.tmp. It was written in
	// full before the swap began, so it is the newest whole file.
	inline void RecoverTmp(const std::filesystem::path& a_path)
	{
		std::error_code ec;
		auto            tmp = a_path;
		tmp += ".tmp";
		if (std::filesystem::exists(a_path, ec) || !std::filesystem::exists(tmp, ec)) return;
		std::filesystem::rename(tmp, a_path, ec);
		SKSE::log::warn("config: {} was missing and its .tmp was there (a save of the file was cut short) - {}", a_path.filename().string(),
			ec ? "it could not be put in place" : "it is used");
	}

	inline bool Settings::Save() const { return WriteJsonFile(kConfigDir / "settings.json", ToJson()); }

	inline void Settings::Load()
	{
		*this = Settings{};
		const auto path = kConfigDir / "settings.json";
		RecoverTmp(path);   // v0.4.7
		std::error_code ec;
		if (!std::filesystem::exists(path, ec)) {
			SKSE::log::info("settings: {} not found - writing the defaults", path.string());
			Save();
			return;
		}
		bool read = false;   // v0.4.7: all of the file or none of it
		if (auto j = ReadJsonFile(path)) {
			try {
				Settings fresh;
				fresh.FromJson(*j);
				*this = fresh;
				read = true;
			} catch (const std::exception& e) {
				SKSE::log::error("settings: a value in settings.json has the wrong type ({})", e.what());
			}
		}
		if (!read) KeepBadCopy(path);
		SKSE::log::info("settings: {} summons a day, protect favourites {}, craft from storage {}, log level {}", SummonLimit(), protectFavorites, craftFromStorage,
			logLevel);
		ApplyLogLevel();   // v0.4.5
	}

	// ------------------------------------------------------------------ rules.json (Data\SKSE\Plugins\KraousHold\rules.json)
	// A matcher is one JSON object with one key:
	//   { "form": "Skyrim.esm|0x064B3D" }   one item, by plugin + local FormID
	//   { "editorID": "FoodBread" }         one item, by EditorID (item EditorIDs need powerofthree's Tweaks to be loaded)
	//   { "keyword": "VendorItemFood" }     every item with that keyword
	//   { "plugin": "MyMod.esp" }           every item from that plugin (wildcards * and ? allowed)
	//   { "name": "Bread" }                 by name, not case sensitive (wildcards * and ? allowed)
	struct Matcher
	{
		enum class Kind
		{
			kForm,
			kEditorID,
			kKeyword,
			kPlugin,
			kName
		};
		Kind        kind{ Kind::kName };
		std::string text;            // as written
		std::string lower;           // lower-cased
		RE::FormID  formID{ 0 };     // resolved for kForm / kEditorID (0 = not found in this load order)

		[[nodiscard]] Json ToJson() const
		{
			static constexpr const char* key[] = { "form", "editorID", "keyword", "plugin", "name" };
			Json j = Json::object();
			j[key[static_cast<int>(kind)]] = text;
			return j;
		}

		static std::optional<Matcher> FromJson(const Json& j)
		{
			if (!j.is_object()) return std::nullopt;
			static constexpr std::pair<const char*, Kind> keys[] = { { "form", Kind::kForm }, { "editorID", Kind::kEditorID },
				{ "keyword", Kind::kKeyword }, { "plugin", Kind::kPlugin }, { "name", Kind::kName } };
			for (const auto& [k, kind] : keys) {
				if (auto it = j.find(k); it != j.end() && it->is_string()) {
					Matcher m;
					m.kind = kind;
					m.text = it->get<std::string>();
					m.lower = Lower(m.text);
					m.Resolve();
					return m;
				}
			}
			return std::nullopt;
		}

		void Resolve()
		{
			formID = 0;
			if (kind == Kind::kForm) {
				const auto bar = text.find('|');
				if (bar == std::string::npos) return;
				const auto          mod = text.substr(0, bar);
				const std::uint32_t local = static_cast<std::uint32_t>(std::strtoul(text.substr(bar + 1).c_str(), nullptr, 16));
				if (auto dh = RE::TESDataHandler::GetSingleton()) formID = dh->LookupFormID(local, mod);
			} else if (kind == Kind::kEditorID) {
				if (auto f = RE::TESForm::LookupByEditorID(text)) formID = f->GetFormID();
			}
		}

		[[nodiscard]] bool Matches(const RE::TESBoundObject* a_obj) const
		{
			if (!a_obj) return false;
			switch (kind) {
			case Kind::kForm:
				return formID != 0 && a_obj->GetFormID() == formID;
			case Kind::kEditorID:
				if (formID != 0) return a_obj->GetFormID() == formID;
				if (const char* id = a_obj->GetFormEditorID(); id && !lower.empty()) return Lower(id) == lower;   // v0.4.7: a null pointer is no match
				return false;
			case Kind::kKeyword:
				if (auto kf = a_obj->As<RE::BGSKeywordForm>()) return kf->HasKeywordString(text);
				return false;
			case Kind::kPlugin:
				return Glob(lower, PluginOf(a_obj));
			case Kind::kName:
				return Glob(lower, Lower(NameOf(a_obj)));
			}
			return false;
		}
	};

	struct Rules
	{
		std::vector<std::string> protectedPlugins;   // lower-cased, wildcards allowed: items from these are never moved by the Hold
		std::vector<std::string> uniquePlugins;      // never autosorted / returned by crafting (outfit swaps ignore this list)
		std::array<std::vector<Matcher>, kCatCount> exceptions;   // per category: never autosorted
		std::vector<std::pair<Matcher, int>>        keepOverrides;   // per item: keep this many on the player
		// v0.4.5 (rules.json version 2): several items that count as one for "keep on you". The count is shared; the kinds are kept
		// in the order written (first = kept first). The default group keeps one SunHelm waterskin, the fullest (Kraous 2026-12-14).
		struct KeepGroup
		{
			std::string          name;
			int                  count{ 1 };
			std::vector<Matcher> forms;   // kForm matchers, in order of preference
		};
		std::vector<KeepGroup> keepGroups;

		// v0.4.6 (rules.json version 3; Kraous 2026-12-17): items that are never autosorted unless the player removes the entry
		// (Sorting rules > Exceptions by category). The Skyshards Configurator is a book of Skyshards.esp, and that mod gives the
		// player a new one on every load while none is carried: with Books autosorted (the default) every load and sort put one
		// more copy in the vault. A plugin that is not in the load order simply never matches, and is not warned about.
		struct DefaultException
		{
			int         cat;
			const char* form;   // "Plugin.esp|0xLOCAL"
		};
		static constexpr DefaultException kDefaultExceptions[] = { { kBooks, "Skyshards.esp|0x84F" } };   // DMN_SkyshardsConfigurator
		static constexpr int              kRulesVersion = 3;

		[[nodiscard]] static bool IsDefaultException(const Matcher& a_m)
		{
			if (a_m.kind != Matcher::Kind::kForm) return false;
			for (const auto& d : kDefaultExceptions)
				if (a_m.lower == Lower(d.form)) return true;
			return false;
		}

		// adds the default exceptions that the lists do not hold yet; returns how many. a_resolve: look the FormIDs up now (only
		// from kDataLoaded on - Defaults() also runs when the DLL is loaded, long before the game's data is).
		int AddDefaultExceptions(bool a_resolve)
		{
			int added = 0;
			for (const auto& d : kDefaultExceptions) {
				Matcher m{ Matcher::Kind::kForm, d.form, Lower(d.form), 0 };
				if (a_resolve) m.Resolve();
				// there already: the same text, or another spelling of the same item (an entry the player made in the menu)
				const bool have = std::any_of(exceptions[d.cat].begin(), exceptions[d.cat].end(), [&](const Matcher& e) {
					return (e.kind == m.kind && e.lower == m.lower) || (m.formID != 0 && e.formID == m.formID);
				});
				if (have) continue;
				exceptions[d.cat].push_back(std::move(m));
				++added;
			}
			return added;
		}
		std::vector<int> swapSkipSlots{ 31, 41 };    // outfit swaps leave hair-only pieces (wigs) alone
		std::uint32_t    revision{ 0 };              // bumped on every change: the per-item cache watches it

		Rules() { Defaults(); }

		void Defaults()
		{
			// Body, physics and hair plugins (Kraous's setup, checked 2026-12-12) + the usual body mods. Wildcards keep add-ons covered.
			protectedPlugins = { "cbbe.esp", "3bbb.esp", "3ba*.esp", "cbbe 3ba*.esp", "schlongs of skyrim*", "sos - *", "cbpc*",
				"kswigssmp*", "kshairdossmp*", "ashe - smp_hair*", "dint999*" };
			// uniques: kept out of autosort and crafting returns only. Outfit swaps ignore this list (Kraous 2026-12-12 13:47:
			// no set is left unswapped by default - the player's lock flag and favourites are what protect a piece).
			uniquePlugins = { "lightbringer*.esp" };
			swapSkipSlots = { 31, 41 };
			for (auto& e : exceptions) e.clear();
			AddDefaultExceptions(false);   // v0.4.6; resolved by Load()
			keepOverrides.clear();
			keepGroups.clear();
			{   // a plugin that is not in the load order simply never matches
				KeepGroup g{ "Waterskin (SunHelm)", 1, {} };
				for (const char* f : { "SunHelmSurvival.esp|0x4DE9B0", "SunHelmSurvival.esp|0x4DE9AF", "SunHelmSurvival.esp|0x4DE9AE", "SunHelmSurvival.esp|0x4DE9AD" })
					g.forms.push_back(Matcher{ Matcher::Kind::kForm, f, Lower(f), 0 });   // 3/3, 2/3, 1/3, empty; resolved by Load()
				keepGroups.push_back(std::move(g));
			}
			++revision;
		}

		[[nodiscard]] static bool InList(const std::vector<std::string>& a_list, const std::string& a_plugin)
		{
			if (a_plugin.empty()) return false;
			for (const auto& p : a_list)
				if (Glob(p, a_plugin)) return true;
			return false;
		}

		[[nodiscard]] bool IsException(int a_cat, const RE::TESBoundObject* a_obj) const
		{
			for (const auto& m : exceptions[a_cat])
				if (m.Matches(a_obj)) return true;
			return false;
		}

		[[nodiscard]] int KeepFor(const RE::TESBoundObject* a_obj, int a_default) const
		{
			for (const auto& [m, n] : keepOverrides)
				if (m.Matches(a_obj)) return n;
			return a_default;
		}

		[[nodiscard]] Json ToJson() const
		{
			Json j;
			j["version"] = kRulesVersion;   // 3 from v0.4.6 (2: keep groups, v0.4.5)
			j["protectedPlugins"] = protectedPlugins;
			j["uniquePlugins"] = uniquePlugins;
			j["swapSkipSlots"] = swapSkipSlots;
			j["exceptions"] = Json::object();
			for (int c = 0; c < kCatCount; ++c) {
				if (HandFilled(c)) continue;   // v0.6.0: Autosort never puts anything there, so there is nothing to except
				auto arr = Json::array();
				for (const auto& m : exceptions[c]) arr.push_back(m.ToJson());
				j["exceptions"][kCatKey[c]] = arr;
			}
			j["keepOnYou"] = Json::array();
			for (const auto& [m, n] : keepOverrides) {
				auto o = m.ToJson();
				o["count"] = n;
				j["keepOnYou"].push_back(o);
			}
			j["keepGroups"] = Json::array();   // v0.4.5
			for (const auto& g : keepGroups) {
				Json o = Json::object();
				o["name"] = g.name;
				o["count"] = g.count;
				o["forms"] = Json::array();
				for (const auto& m : g.forms) o["forms"].push_back(m.text);
				j["keepGroups"].push_back(o);
			}
			return j;
		}

		void FromJson(const Json& j)
		{
			auto names = [](const Json& a, std::vector<std::string>& out) {
				if (!a.is_array()) return;
				out.clear();
				for (const auto& e : a)
					if (e.is_string()) out.push_back(Lower(e.get<std::string>()));
			};
			if (j.contains("protectedPlugins")) names(j["protectedPlugins"], protectedPlugins);
			if (j.contains("uniquePlugins")) names(j["uniquePlugins"], uniquePlugins);
			if (j.contains("swapSkipSlots") && j["swapSkipSlots"].is_array()) {
				swapSkipSlots.clear();
				for (const auto& e : j["swapSkipSlots"])
					if (e.is_number_integer()) swapSkipSlots.push_back(e.get<int>());
			}
			if (j.contains("exceptions") && j["exceptions"].is_object()) {
				for (int c = 0; c < kCatCount; ++c) {
					exceptions[c].clear();
					if (HandFilled(c)) continue;   // v0.6.0
					if (auto it = j["exceptions"].find(kCatKey[c]); it != j["exceptions"].end() && it->is_array())
						for (const auto& e : *it)
							if (auto m = Matcher::FromJson(e)) exceptions[c].push_back(*m);
				}
			}
			if (j.contains("keepOnYou") && j["keepOnYou"].is_array()) {
				keepOverrides.clear();
				for (const auto& e : j["keepOnYou"])
					if (auto m = Matcher::FromJson(e)) keepOverrides.emplace_back(*m, std::clamp(e.value("count", 0), 0, 9999));
			}
			if (j.contains("keepGroups") && j["keepGroups"].is_array()) {   // v0.4.5; a file without the key (version 1) keeps the default group
				keepGroups.clear();
				for (const auto& e : j["keepGroups"]) {
					if (!e.is_object()) continue;
					KeepGroup g;
					g.name = e.value("name", std::string("group"));
					g.count = std::clamp(e.value("count", 1), 0, 9999);
					if (auto it = e.find("forms"); it != e.end() && it->is_array())
						for (const auto& f : *it)
							if (f.is_string()) g.forms.push_back(Matcher{ Matcher::Kind::kForm, f.get<std::string>(), Lower(f.get<std::string>()), 0 });
					if (!g.forms.empty()) keepGroups.push_back(std::move(g));
				}
			}
			for (auto& g : keepGroups)
				for (auto& m : g.forms) m.Resolve();
			++revision;
		}

		bool Save() const { return WriteJsonFile(kConfigDir / "rules.json", ToJson()); }

		void Load()   // call at kDataLoaded or later (matchers resolve FormIDs against the load order)
		{
			Defaults();
			for (auto& g : keepGroups)   // v0.4.5: the default group (FromJson resolves what it reads)
				for (auto& m : g.forms) m.Resolve();
			for (auto& list : exceptions)   // v0.4.6: the default exceptions
				for (auto& m : list) m.Resolve();
			const auto path = kConfigDir / "rules.json";
			RecoverTmp(path);   // v0.4.7
			std::error_code ec;
			if (!std::filesystem::exists(path, ec)) {
				SKSE::log::info("rules: {} not found - writing the defaults", path.string());
				Save();
				return;
			}
			int  fileVersion = kRulesVersion;   // a file that cannot be read, or holds a wrong type, is never rewritten here
			bool read = false;                  // v0.4.7: all of the file or none of it (FromJson empties each list before it reads it)
			if (auto j = ReadJsonFile(path)) {
				try {
					Rules fresh = *this;   // the defaults made above, resolved
					fresh.FromJson(*j);
					const int version = j->value("version", 1);
					*this = std::move(fresh);
					fileVersion = version;
					read = true;
				} catch (const std::exception& e) {
					SKSE::log::error("rules: a value in rules.json has the wrong type ({})", e.what());
				}
			}
			if (!read) KeepBadCopy(path);
			// An older file gains the newer defaults ONCE; everything in it is written back as it was read, and a default that the
			// player removes afterwards stays removed (the file is version 3 by then).
			//   version 1 (up to v0.4.4): the keep group (it has no "keepGroups" key, so the default group above stayed) and the exceptions
			//   version 2 (v0.4.5):       the default exceptions (v0.4.6)
			if (fileVersion < kRulesVersion) {
				const int added = AddDefaultExceptions(true);
				SKSE::log::info("rules: rules.json was version {} - added{} {} default exception{} (never autosorted: the Skyshards Configurator); file rewritten as version {}",
					fileVersion, fileVersion < 2 ? " the default keep group and" : "", added, added == 1 ? "" : "s", kRulesVersion);
				Save();
			}
			std::size_t ex = 0, unresolved = 0;
			for (const auto& list : exceptions)
				for (const auto& m : list) {
					++ex;
					if ((m.kind == Matcher::Kind::kForm || m.kind == Matcher::Kind::kEditorID) && m.formID == 0) {
						if (IsDefaultException(m)) continue;   // v0.4.6: a default for a mod that is not installed is no fault
						++unresolved;
						SKSE::log::warn("rules: '{}' was not found in this load order (EditorIDs of items need powerofthree's Tweaks)", m.text);
					}
				}
			SKSE::log::info("rules: {} protected plugin patterns, {} unique patterns, {} exceptions ({} not found), {} keep overrides, {} keep groups",
				protectedPlugins.size(), uniquePlugins.size(), ex, unresolved, keepOverrides.size(), keepGroups.size());
		}
	};
	inline Rules RL;

	// ------------------------------------------------------------------ forms from Kraous Hold.esp
	struct Forms
	{
		bool                 ok{ false };
		RE::SpellItem*       power{ nullptr };
		RE::SpellItem*       wardrobe{ nullptr };    // v0.4.8: null with an ESP from before v0.4.9 (then there is no wardrobe power)
		RE::TESObjectBOOK*   ledger{ nullptr };
		RE::TESBoundObject*  echoBase{ nullptr };
		RE::TESBoundObject*  strongboxBase{ nullptr };
		RE::TESBoundObject*  urnBase{ nullptr };
		RE::TESBoundObject*  strongboxItem{ nullptr };
		RE::TESBoundObject*  urnItem{ nullptr };
		RE::TESEffectShader* echoShader{ nullptr };
		RE::TESObjectREFR*   echo{ nullptr };
		RE::TESObjectCELL*   vaultCell{ nullptr };   // v0.4.5
		RE::TESObjectREFR*   exitDoor{ nullptr };    // v0.4.5: null with an ESP from before v0.4.5 (then the old load door is still there)
		std::array<RE::TESObjectREFR*, kCatCount> vault{};
		std::array<RE::TESObjectREFR*, kRackMax>  rack{};
		int                                       rackCount{ 0 };   // v0.4.2: racks 1..rackCount exist in the loaded ESP (20 or 30)

		// v0.3.1: look the record up untyped, then cast with As<T>(), which follows inheritance. CommonLib's typed
		// TESDataHandler::LookupForm<T> only accepts an exact record type, so LookupForm<TESBoundObject> never finds anything
		// (v0.3 found no Echo, strongbox, urn or carried items, and stayed idle).
		template <class T>
		static T* Get(RE::FormID a_local)
		{
			auto dh = RE::TESDataHandler::GetSingleton();
			auto form = dh ? dh->LookupForm(a_local, kPluginFile) : nullptr;
			return form ? form->As<T>() : nullptr;
		}

		static RE::TESObjectREFR* Container(RE::FormID a_local)
		{
			auto ref = Get<RE::TESObjectREFR>(a_local);
			auto base = ref ? ref->GetBaseObject() : nullptr;
			return base && base->Is(RE::FormType::Container) && !ref->IsDeleted() ? ref : nullptr;   // a doorway must never be mistaken for a vault
		}

		bool Load()
		{
			ok = false;
			if (Engine::failed) return false;     // v0.4.0: switched off for this session (a known answer was wrong on a game that was not audited)
			if (!Engine::Check()) return false;   // v0.3.2: never run with engine calls that land on the wrong function
			auto dh = RE::TESDataHandler::GetSingleton();
			if (!dh || !dh->LookupModByName(kPluginFile)) {
				SKSE::log::error("forms: {} is not loaded - Kraous Hold does nothing this session", kPluginFile);
				return false;
			}
			power = Get<RE::SpellItem>(ID::kPower);
			wardrobe = Get<RE::SpellItem>(ID::kWardrobe);   // v0.4.8: optional, not part of "ok"
			ledger = Get<RE::TESObjectBOOK>(ID::kLedger);
			echoBase = Get<RE::TESBoundObject>(ID::kEchoBase);
			strongboxBase = Get<RE::TESBoundObject>(ID::kStrongboxBase);
			urnBase = Get<RE::TESBoundObject>(ID::kUrnBase);
			strongboxItem = Get<RE::TESBoundObject>(ID::kStrongboxItem);
			urnItem = Get<RE::TESBoundObject>(ID::kUrnItem);
			echoShader = Get<RE::TESEffectShader>(ID::kEchoShader);
			echo = Get<RE::TESObjectREFR>(ID::kEchoRef);
			vaultCell = Get<RE::TESObjectCELL>(ID::kHoldCell);
			exitDoor = Get<RE::TESObjectREFR>(ID::kExitRef);
			if (exitDoor && (!exitDoor->GetBaseObject() || !exitDoor->GetBaseObject()->Is(RE::FormType::Activator))) exitDoor = nullptr;
			int vaults = 0, newVaults = 0, racks = 0;   // v0.6.0: only the old thirteen are needed for "ok"; Enchanted, Keepsakes, To Be Sold may be missing
			for (int c = 0; c < kCatCount; ++c) (c < kCatCore ? vaults : newVaults) += (vault[c] = Container(ID::kVaultFirst + c)) ? 1 : 0;
			for (int r = 0; r < kRackMax; ++r) rack[r] = Container(ID::kRackFirst + r);
			while (racks < kRackMax && rack[racks]) ++racks;          // v0.4.2: racks 1..n without a gap
			for (int r = racks; r < kRackMax; ++r) rack[r] = nullptr;
			rackCount = racks;
			// the Echo must be an activator reference - never a container (core safety rule 3: a doorway cannot hold items)
			if (echo && (!echo->GetBaseObject() || echo->GetBaseObject() != echoBase)) echo = nullptr;
			ok = power && echoBase && strongboxBase && urnBase && strongboxItem && urnItem && echo && vaults == kCatCore && racks >= kRackMin;
			SKSE::log::info("forms: power {} ledger {} echo {}/{} strongbox {}/{} urn {}/{} shader {} vaults {}/{} racks {}/{} -> {}",
				power != nullptr, ledger != nullptr, echoBase != nullptr, echo != nullptr, strongboxBase != nullptr, strongboxItem != nullptr,
				urnBase != nullptr, urnItem != nullptr, echoShader != nullptr, vaults + newVaults, static_cast<int>(kCatCount), racks, kRackMax,
				ok ? "OK" : "INCOMPLETE (is Kraous Hold.esp older than this DLL?) - Kraous Hold stays idle");
			if (ok && !exitDoor)   // v0.4.5
				SKSE::log::warn("forms: this Kraous Hold.esp has no vault door for the DLL (it is from before v0.4.5): the vault keeps its old door to Warmaiden's");
			if (ok && !wardrobe)   // v0.4.8
				SKSE::log::warn("forms: this Kraous Hold.esp has no Kraous's Wardrobe power (it is from before v0.4.9): the Armor Racks open from a doorway only");
			if (ok && newVaults < kCatCount - kCatCore)   // v0.6.0
				SKSE::log::warn("forms: this Kraous Hold.esp is from before v0.6.0: it has {} of the {} new vaults (Enchanted, Keepsakes, To Be Sold). The missing ones are "
								 "left out, and enchanted gear is sorted with its own kind; everything else works as before. They need the ESP that came with this DLL.",
					newVaults, kCatCount - kCatCore);
			if (ok && racks < kRackMax)
				SKSE::log::warn("forms: this Kraous Hold.esp has {} Armor Racks; the DLL knows {}. Racks {} to {} need the ESP that came with this DLL.", racks,
					kRackMax, racks + 1, kRackMax);
			return ok;
		}
	};
	inline Forms F;

	// ------------------------------------------------------------------ per-save state (co-save) and session state
	struct State   // 'KHST' v1 - plain data, only ever grows at the end
	{
		std::int32_t  summonDay{ -1 };               // game day number of the last summon
		std::uint32_t summonsUsed{ 0 };              // summons used on that day
		std::uint32_t flags{ 0 };                    // 1 = ledger read (kLedgerRead sent), 2 = ledger laid in Warmaiden's
		std::uint32_t racksUnlocked{ kRackStart };   // 1..30 (v0.4.5: "-1 rack"; 5 on a new save; 5..20 up to v0.4.1)
	};
	static_assert(sizeof(State) == 16);
	inline State ST;
	// v0.4.2: the racks the player can use right now = unlocked in this save, and present in the loaded ESP
	inline int RacksOpen() { return (std::min)(static_cast<int>(ST.racksUnlocked), F.rackCount); }
	constexpr std::uint32_t kFlagLedgerRead = 1;
	constexpr std::uint32_t kFlagLedgerPlaced = 2;   // the ledger was laid in Warmaiden's (once per save)

	struct Runtime   // not saved
	{
		bool        halted{ false };       // a checked move did not add up: automatic moves stop until the next load
		std::string haltWhy;
		bool        ostimScene{ false };   // the player is in an OStim scene
		bool        ticker{ false };
		bool        menuAction{ false };      // an action started from one of our menus is running (see Blocked)
		bool        settingsDirty{ false };   // settings changed in the menu: written to settings.json by the next tick
		bool        wardrobeKnown{ false };   // v0.4.8: this save's player has Kraous's Wardrobe (asked once; cleared on load)
	};
	inline Runtime RT;

	// 'KHLK': items the player flagged (config window / swap screen): never moved by autosort, swaps or crafting returns.
	// This is how a ring, necklace or other everyday piece is kept on through outfit swaps. A lock is per item (every copy of it).
	inline std::unordered_set<RE::FormID> Locked;

	// v0.4.1 'KHRN': the names the player gave to Armor Racks (per save). "" = named from what the rack holds (KHRacks.h).
	inline std::array<std::string, kRackMax> RackNames;

	inline void Notify(const std::string& a_text)
	{
		if (S.notices) RE::SendHUDMessage::ShowHUDMessage(a_text.c_str());
	}

	// v0.4.0: a known answer (Engine::Hard). false = Kraous Hold has just gone idle for this session: the caller stops at once.
	inline bool Known(const char* a_name, bool a_got, bool a_want)
	{
		if (Engine::Hard(a_name, a_got, a_want)) return true;
		if (F.ok) {
			F.ok = false;   // every listener, tick and menu action asks F.ok; Forms::Load() refuses while Engine::failed is set
			RE::DebugMessageBox("Kraous's Hold switched itself off: it does not recognise this version of Skyrim.\n\nNothing was moved or "
								"deleted, and everything stored is still in the Hold. Please send KraousHold.log to the author.");
		}
		return false;
	}

	inline void Halt(const std::string& a_why)
	{
		if (!RT.halted) {
			RT.halted = true;
			RT.haltWhy = a_why;
			SKSE::log::critical("HALT: {} - automatic moves are stopped until the next load. Nothing was deleted: every item is on the "
								"player or in a vault. Send KraousHold.log to the author.", a_why);
			RE::DebugMessageBox("Kraous's Hold stopped itself: an item move did not add up.\n\nNothing was deleted. Automatic sorting, swaps "
								"and crafting loans are off until you load a save. Please keep KraousHold.log.");
		}
	}

	// ------------------------------------------------------------------ when the Hold refuses
	enum class Block
	{
		kNone,
		kNotReady,   // the ESP is missing / incomplete, or no player yet
		kHalted,
		kCombat,
		kScene,      // OStim scene, or the player has no control
		kLoan        // a crafting loan is open (the player is at a station)
	};

	inline const char* BlockText(Block a_block)
	{
		switch (a_block) {
		case Block::kCombat:
			return "The Hold does not answer in battle.";
		case Block::kScene:
			return "The Hold does not answer right now.";
		case Block::kHalted:
			return "Kraous's Hold has stopped itself. Load a save, and keep KraousHold.log.";
		case Block::kNotReady:
			return Engine::failed ? "Kraous's Hold is switched off for this session (see KraousHold.log)." : "Kraous's Hold is not ready (is Kraous Hold.esp enabled?).";
		case Block::kLoan:
			return "Finish at the crafting station first.";
		default:
			return "";
		}
	}

	// "In battle" is the game's own combat state of the player (what stops fast travel and waiting). It has nothing to do
	// with what is equipped: a drawn or sheathed sword changes nothing here (Kraous 2026-12-12).
	inline bool InBattle(RE::PlayerCharacter* a_pc) { return a_pc && a_pc->IsInCombat(); }

	// For the log, whenever the Hold refuses: the plain facts behind the answer (v0.3.2; test 2 had nothing to go on).
	inline std::string BlockFacts()
	{
		auto pc = RE::PlayerCharacter::GetSingleton();
		auto cm = RE::ControlMap::GetSingleton();
		return std::format("ready {}, halted {}, in combat {}, OStim scene {}, movement controls {}, from our menu {}", F.ok, RT.halted,
			F.ok && InBattle(pc), RT.ostimScene, cm ? cm->IsMovementControlsEnabled() : true, RT.menuAction);   // v0.4.0: no engine call once idle
	}

	inline Block BlockedNow(bool a_combatMatters)
	{
		auto pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !pc) return Block::kNotReady;
		if (RT.halted) return Block::kHalted;
		if (a_combatMatters && InBattle(pc)) return Block::kCombat;
		if (RT.ostimScene) return Block::kScene;
		// the controls fallback is for things that happen on their own; an action the player started from our own menu
		// is not held up by it (the menu framework may lock the controls itself while its menu is open)
		if (S.blockWhenControlsLocked && !RT.menuAction) {
			if (auto cm = RE::ControlMap::GetSingleton(); cm && !cm->IsMovementControlsEnabled()) return Block::kScene;
		}
		return Block::kNone;
	}

	// Every refusal is written to the log with its facts, at most once every 5 seconds per reason. Main thread only.
	inline Block Blocked(bool a_combatMatters = true)
	{
		const Block b = BlockedNow(a_combatMatters);
		if (b != Block::kNone) {
			static std::array<Clock::time_point, 6> last{};
			const auto                              now = Clock::now();
			auto&                                   t = last[static_cast<std::size_t>(b) % last.size()];
			if (now - t > std::chrono::seconds(5)) {
				t = now;
				SKSE::log::info("refused: \"{}\" - {}", BlockText(b), BlockFacts());
			}
		}
		return b;
	}

	// ------------------------------------------------------------------ messages for other plugins (KraousHoldAPI.h)
	inline void Emit(KraousHoldAPI::MessageType a_type, KraousHoldAPI::Source a_source = KraousHoldAPI::Source::kNone, std::uint32_t a = 0,
		std::uint32_t b = 0, RE::FormID a_ref = 0)
	{
		KraousHoldAPI::Message m;
		m.source = static_cast<std::uint32_t>(a_source);
		m.a = a;
		m.b = b;
		m.refFormID = a_ref;
		// v0.4.8: with no plugin listening (no Lightbringer) SKSE answers "not delivered", and the library's Dispatch then writes
		// "Failed to dispatch message to all listeners" as a warning: one for every event, in every such player's log (seen in 1.0).
		// That is no fault. So SKSE's own function is called here, exactly as the library's Dispatch calls it (SKSE/Interfaces.cpp:
		// the interface object IS SKSE's struct), without the library's log line.
		bool heard = false;
		if (const auto msg = SKSE::GetMessagingInterface()) {
			const auto raw = reinterpret_cast<const SKSE::Impl::SKSEMessagingInterface*>(msg);
			if (raw->Dispatch) heard = raw->Dispatch(SKSE::GetPluginHandle(), a_type, &m, sizeof(m), nullptr);
		}
		SKSE::log::debug("event {} (source {}, a {}, b {}, ref {:08X}): {}", static_cast<std::uint32_t>(a_type), m.source, a, b, a_ref,
			heard ? "delivered" : "no plugin listens");
	}
}
