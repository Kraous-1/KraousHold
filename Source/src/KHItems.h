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
// Kraous Hold - items: categories, "never move" rules, a per-copy view of an inventory, and the CHECKED MOVE.
// Every item the Hold moves goes through Transfer(): the engine's own container-to-container move (the one the container
// menu uses), with the counts compared before and after. Items are never deleted and never re-created.
#pragma once

namespace KH
{
	// ------------------------------------------------------------------ crafting recipe index (filled once at kDataLoaded)
	namespace Recipes
	{
		inline std::unordered_map<const RE::BGSKeyword*, std::unordered_set<RE::TESBoundObject*>> byBench;   // bench keyword -> every component
		inline std::unordered_set<RE::FormID> components;   // every item some recipe consumes
		inline std::unordered_set<RE::FormID> parts;        // v0.4.1: the same, without smelter and tanning-rack recipes (see Categorize)

		inline void Build()
		{
			byBench.clear();
			components.clear();
			parts.clear();
			auto dh = RE::TESDataHandler::GetSingleton();
			if (!dh) return;
			std::size_t n = 0;
			for (auto* cobj : dh->GetFormArray<RE::BGSConstructibleObject>()) {
				if (!cobj || !cobj->benchKeyword) continue;
				++n;
				auto& set = byBench[cobj->benchKeyword];
				const auto bench = Lower(cobj->benchKeyword->GetFormEditorID());
				const bool meltDown = bench == "craftingsmelter"sv || bench == "craftingtanningrack"sv;
				cobj->requiredItems.ForEachContainerObject([&](RE::ContainerObject& a_entry) {
					if (a_entry.obj) {
						set.insert(a_entry.obj);
						components.insert(a_entry.obj->GetFormID());
						if (!meltDown) parts.insert(a_entry.obj->GetFormID());
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			SKSE::log::info("recipes: {} recipes on {} kinds of station, {} different components ({} outside the smelter and tanning rack)", n, byBench.size(),
				components.size(), parts.size());
		}
	}

	// ------------------------------------------------------------------ categories
	inline bool HasAnyKeyword(const RE::TESBoundObject* a_obj, std::initializer_list<std::string_view> a_words)
	{
		const auto kf = a_obj ? a_obj->As<RE::BGSKeywordForm>() : nullptr;
		if (!kf) return false;
		for (const auto w : a_words)
			if (kf->HasKeywordString(w)) return true;
		return false;
	}

	// v0.6.0 (release 1.3): is this item enchanted BY ITSELF - a weapon or armor record that carries an enchantment (found gear,
	// staves, enchanted jewelry and clothes)? Read from the record; no engine call. A copy the PLAYER enchanted has a plain record
	// and says so in its own data instead (Sig::ench, below). The library's InventoryEntryData::IsEnchanted() asks the same two things.
	inline bool EnchantedItself(RE::TESBoundObject* a_obj)
	{
		if (!a_obj) return false;
		if (const auto weap = a_obj->As<RE::TESObjectWEAP>()) return weap->formEnchanting != nullptr;
		if (const auto armo = a_obj->As<RE::TESObjectARMO>()) return armo->formEnchanting != nullptr;
		return false;
	}

	// The item's KIND. v0.6.0: unchanged. It never answers Enchanted, Keepsakes or To Be Sold: enchanted copies are told apart in
	// KHVault.h Autosort, and the other two are filled by hand.
	inline Cat Categorize(RE::TESBoundObject* a_obj)
	{
		switch (a_obj->GetFormType()) {
		case RE::FormType::Armor:
			return HasAnyKeyword(a_obj, { "ArmorJewelry"sv, "VendorItemJewelry"sv, "ClothingRing"sv, "ClothingNecklace"sv, "ClothingCirclet"sv }) ? kGems : kArmor;
		case RE::FormType::Weapon:
			return kWeapons;
		case RE::FormType::Ammo:
			return kAmmo;
		case RE::FormType::Ingredient:
			return kIngredients;
		case RE::FormType::AlchemyItem:
			{
				const auto alch = a_obj->As<RE::AlchemyItem>();
				return alch && alch->IsFood() ? kFood : kPotions;
			}
		case RE::FormType::SoulGem:
			return kSoulGems;
		case RE::FormType::Book:
			{
				const auto book = a_obj->As<RE::TESObjectBOOK>();
				return book && book->TeachesSpell() ? kSpellTomes : kBooks;
			}
		case RE::FormType::Scroll:
			return kScrolls;
		case RE::FormType::Misc:
			if (HasAnyKeyword(a_obj, { "VendorItemGem"sv })) return kGems;
			if (HasAnyKeyword(a_obj, { "VendorItemOreIngot"sv, "VendorItemAnimalHide"sv, "VendorItemAnimalPart"sv, "VendorItemFirewood"sv, "VendorItemFireword"sv }))
				return kMaterials;
			// v0.4.1 (Kraous, tests 3 and 4: Cast Iron Pot, Flagon and Broken Plate were filed under Crafting Materials). "Some recipe
			// uses it" was too wide: break-down mods add smelter / tanning-rack recipes for household clutter. Now: a material
			// keyword (above); or a part of a recipe at any OTHER station (forge, workbench, cooking pot, Hearthfire benches...)
			// unless the item is marked as clutter. Ores and hides have their keywords, so the smelter and rack lose nothing but
			// Dwemer scrap metal, which is named here.
			if (HasAnyKeyword(a_obj, { "VendorItemClutter"sv })) return kMisc;
			if (!a_obj->IsDynamicForm() && a_obj->GetFormID() == kDwarvenScrapMetal) return kMaterials;
			return Recipes::parts.contains(a_obj->GetFormID()) ? kMaterials : kMisc;
		default:
			return kMisc;
		}
	}

	// ------------------------------------------------------------------ "never moved" (master doc, core safety design 5)
	enum class Deny : std::uint8_t
	{
		kNone,
		kNull,
		kKey,           // keys stay on the key ring
		kCurrency,      // gold and lockpicks
		kOwn,           // Kraous Hold's own items (the strongbox, the urn, the ledger)
		kNonPlayable,   // 3BA SMP / physics / body items, script tokens
		kUnnamed,
		kProtected,     // protected-plugin list
		kUnique,        // Lightbringer / Lightwalker uniques
		kLocked         // locked by the player
	};

	inline const char* DenyText(Deny d)
	{
		static constexpr const char* t[] = { "", "no item", "key", "gold / lockpick", "Kraous Hold's own item", "non-playable", "unnamed",
			"protected plugin", "unique", "locked" };
		return t[static_cast<int>(d)];
	}

	inline bool IsNonPlayable(const RE::TESBoundObject* a_obj)
	{
		if (a_obj->formFlags & RE::TESForm::RecordFlags::kNonPlayable) return true;   // record flag 0x4 (armor, misc, ...)
		if (const auto weap = a_obj->As<RE::TESObjectWEAP>()) return weap->weaponData.flags.any(RE::TESObjectWEAP::Data::Flag::kNonPlayable);
		if (const auto ammo = a_obj->As<RE::TESAmmo>()) return ammo->GetRuntimeData().data.flags.any(RE::AMMO_DATA::Flag::kNonPlayable);
		return false;
	}

	namespace detail
	{
		inline std::unordered_map<RE::FormID, Deny> denyCache;
		inline std::uint32_t                        denyRevision{ 0 };
	}

	// the part that depends only on the item itself (cached); locks are checked live
	inline Deny ObjectDeny(RE::TESBoundObject* a_obj)
	{
		if (!a_obj) return Deny::kNull;
		const auto id = a_obj->GetFormID();
		if (Locked.contains(id)) return Deny::kLocked;
		if (detail::denyRevision != RL.revision) {
			detail::denyCache.clear();
			detail::denyRevision = RL.revision;
		}
		if (const auto it = detail::denyCache.find(id); it != detail::denyCache.end()) return it->second;
		Deny d = Deny::kNone;
		const auto plugin = PluginOf(a_obj);
		if (a_obj->IsKey()) {
			d = Deny::kKey;
		} else if (a_obj->IsGold() || a_obj->IsLockpick()) {
			d = Deny::kCurrency;
		} else if (plugin == Lower(kPluginFile)) {
			d = Deny::kOwn;
		} else if (IsNonPlayable(a_obj)) {
			d = Deny::kNonPlayable;
		} else if (NameOf(a_obj)[0] == '\0') {
			d = Deny::kUnnamed;
		} else if (Rules::InList(RL.protectedPlugins, plugin)) {
			d = Deny::kProtected;
		} else if (Rules::InList(RL.uniquePlugins, plugin)) {
			d = Deny::kUnique;
		}
		detail::denyCache.emplace(id, d);
		return d;
	}

	// ------------------------------------------------------------------ a per-copy view of an inventory
	// Copies with extra data (tempered, enchanted, renamed, worn, favourited, a filled soul gem) each have their own list;
	// the rest of a stack is "plain".
	struct Sig   // what makes one copy different from another of the same item
	{
		float       health{ 1.0f };   // tempering
		RE::FormID  ench{ 0 };        // player-made enchantment
		std::string name;             // custom / generated display name
		int         soul{ 0 };        // soul in a soul gem

		bool operator==(const Sig&) const = default;
	};

	struct Inst
	{
		RE::ExtraDataList* x{ nullptr };
		int                count{ 1 };
		bool               worn{ false };
		bool               fav{ false };
		bool               quest{ false };
		Sig                sig;
	};

	struct EntryView
	{
		RE::TESBoundObject* obj{ nullptr };
		int                 total{ 0 };   // every copy
		int                 plain{ 0 };   // copies without extra data
		std::vector<Inst>   insts;

		[[nodiscard]] bool AnyQuest() const
		{
			for (const auto& i : insts)
				if (i.quest) return true;
			return false;
		}
	};

	inline Inst MakeInst(RE::ExtraDataList* x)
	{
		Inst i;
		i.x = x;
		i.count = (std::max)(1, x->GetCount());
		i.worn = x->HasType(RE::ExtraDataType::kWorn) || x->HasType(RE::ExtraDataType::kWornLeft);
		i.fav = x->HasType(RE::ExtraDataType::kHotkey);
		i.quest = x->HasQuestObjectAlias();
		if (const auto h = x->GetByType<RE::ExtraHealth>()) i.sig.health = h->health;
		if (const auto e = x->GetByType<RE::ExtraEnchantment>(); e && e->enchantment) i.sig.ench = e->enchantment->GetFormID();
		if (const auto t = x->GetByType<RE::ExtraTextDisplayData>(); t && t->displayName.c_str()) i.sig.name = t->displayName.c_str();
		if (const auto s = x->GetByType<RE::ExtraSoul>()) i.sig.soul = static_cast<int>(s->soul.underlying());
		return i;
	}

	inline std::vector<EntryView> ViewAll(RE::TESObjectREFR* a_ref, std::function<bool(RE::TESBoundObject&)> a_filter = {})
	{
		std::vector<EntryView> out;
		if (!a_ref) return out;
		auto inv = a_filter ? a_ref->GetInventory(std::move(a_filter)) : a_ref->GetInventory();
		out.reserve(inv.size());
		for (auto& [obj, data] : inv) {
			if (!obj || data.first <= 0) continue;
			EntryView v;
			v.obj = obj;
			v.total = data.first;
			int inLists = 0;
			if (data.second && data.second->extraLists) {
				for (auto* x : *data.second->extraLists) {
					if (!x) continue;
					v.insts.push_back(MakeInst(x));
					inLists += v.insts.back().count;
				}
			}
			v.plain = (std::max)(0, v.total - inLists);
			out.push_back(std::move(v));
		}
		return out;
	}

	inline std::optional<EntryView> ViewOne(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_obj)
	{
		auto v = ViewAll(a_ref, [a_obj](RE::TESBoundObject& o) { return &o == a_obj; });
		if (v.empty()) return std::nullopt;
		return std::move(v.front());
	}

	inline int CountOf(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_obj)
	{
		if (!a_ref || !a_obj) return 0;
		const auto counts = a_ref->GetInventoryCounts([a_obj](RE::TESBoundObject& o) { return &o == a_obj; });
		const auto it = counts.find(a_obj);
		return it == counts.end() ? 0 : (std::max)(0, it->second);
	}

	inline std::string RefName(RE::TESObjectREFR* a_ref)
	{
		if (!a_ref) return "nowhere";
		if (a_ref->IsPlayerRef()) return "player";
		for (int c = 0; c < kCatCount; ++c)
			if (F.vault[c] == a_ref) return std::format("vault '{}'", kCatName[c]);
		for (int r = 0; r < kRackMax; ++r)
			if (F.rack[r] == a_ref) return std::format("Armor Rack {}", r + 1);
		return std::format("ref {:08X}", a_ref->GetFormID());
	}

	// ------------------------------------------------------------------ THE CHECKED MOVE
	// Moves a_count copies of a_obj from one inventory to another with the engine's own move (tempering, enchantments, names
	// and charge travel with the copy). Both counts are compared before and after. If they do not add up the plugin halts.
	// Only ever between the player and a Kraous Hold container: nothing else is accepted.
	inline bool IsHoldContainer(RE::TESObjectREFR* a_ref)
	{
		if (!a_ref) return false;
		for (auto* v : F.vault)
			if (v == a_ref) return true;
		for (auto* r : F.rack)
			if (r == a_ref) return true;
		return false;
	}

	// v0.4.0: THE REHEARSAL. Before the first real move of a session the same three engine calls are run on Kraous Hold's own
	// token (the carried strongbox, MISC 0x807 - never one of the player's things): add 1 to Armor Rack 20's container, move it
	// to Armor Rack 19's with the call Transfer uses, remove it again. Every count is checked. A wrong count halts the plugin
	// before anything of the player's has been touched - on every game version. On Skyrim 1.7.x, whose game file could not be
	// read, this is the proof that RemoveItem and AddObjectToContainer reach the right game functions.
	// Other objects' entries in those two containers are not touched, so a caller's inventory view stays valid.
	inline int probeState = 0;   // 0 = not run this session, 1 = passed, 2 = failed

	inline bool MoveProbe()
	{
		if (probeState == 1) return true;
		const auto fail = [](const std::string& a_why) {
			probeState = 2;
			Halt(a_why);
			return false;
		};
		if (probeState == 2) return fail("the rehearsal before the first move failed earlier in this session (see above in KraousHold.log)");
		constexpr int kProbeA = 19, kProbeB = 18;   // v0.4.2: Armor Racks 20 and 19, as in v0.4.0 / v0.4.1 (the limit is 30 now; these two are in every ESP)
		auto a = F.rack[kProbeA];
		auto b = F.rack[kProbeB];
		auto token = F.strongboxItem;
		if (!F.ok || !a || !b || !token || a == b) return false;   // not ready: nothing moves, nothing is concluded
		const int a0 = CountOf(a, token), b0 = CountOf(b, token);
		int       a1 = a0, a2 = a0, b1 = b0, b2 = b0;
		a->AddObjectToContainer(token, nullptr, 1, nullptr);
		a1 = a2 = CountOf(a, token);
		if (a1 == a0 && Engine::Audited()) {
			// The token did not arrive, so nothing could be rehearsed. On the games audited from the game file RemoveItem is proven
			// (2026-12-12) and every real move is still checked by its counts, so this is a warning there, not a stop.
			SKSE::log::warn("selfcheck: rehearsal on game {}: the token could not be added to rack {} (count stayed {}) - the rehearsal was skipped on "
							"this audited game; every real move is still checked. Send KraousHold.log to the author.", Engine::GameVersion(), kProbeA + 1, a0);
			probeState = 1;
			return true;
		}
		if (a1 == a0 + 1) {
			a->RemoveItem(token, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, b);   // container -> container, as Transfer does it
			a2 = CountOf(a, token);
			b1 = b2 = CountOf(b, token);
			if (a2 == a0 && b1 == b0 + 1) {
				b->RemoveItem(token, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);   // no target: the token is gone again
				b2 = CountOf(b, token);
			}
		}
		const bool good = a1 == a0 + 1 && a2 == a0 && b1 == b0 + 1 && b2 == b0;
		SKSE::log::info("selfcheck: rehearsal with Kraous Hold's own token on game {}: rack {} {} -> {} (add) -> {} (moved away); rack {} {} -> {} (arrived) -> {} (removed): {}",
			Engine::GameVersion(), kProbeA + 1, a0, a1, a2, kProbeB + 1, b0, b1, b2, good ? "every count is right" : "WRONG");
		if (!good)
			return fail(std::format("the rehearsal before the first move gave wrong counts on game {} (rack {}: {} / {} / {}, rack {}: {} / {} / {}). No item of "
									"yours was touched; a spare strongbox token may be left in one of those two racks",
				Engine::GameVersion(), kProbeA + 1, a0, a1, a2, kProbeB + 1, b0, b1, b2));
		probeState = 1;
		return true;
	}

	inline bool Transfer(RE::TESObjectREFR* a_from, RE::TESObjectREFR* a_to, RE::TESBoundObject* a_obj, int a_count, RE::ExtraDataList* a_extra, const char* a_why)
	{
		if (RT.halted) return false;
		if (!MoveProbe()) {   // v0.4.0: nothing of the player's moves before the rehearsal has passed
			SKSE::log::error("move refused ({}): the rehearsal has not passed", a_why);
			return false;
		}
		if (!a_from || !a_to || !a_obj || a_count <= 0 || a_from == a_to) {
			SKSE::log::error("move refused ({}): bad arguments", a_why);
			return false;
		}
		const bool fromPlayer = a_from->IsPlayerRef();
		const bool toPlayer = a_to->IsPlayerRef();
		if (!((fromPlayer && IsHoldContainer(a_to)) || (toPlayer && IsHoldContainer(a_from)))) {
			SKSE::log::error("move refused ({}): {} -> {} is not player <-> Hold", a_why, RefName(a_from), RefName(a_to));
			return false;
		}
		if (a_from->IsDeleted() || a_to->IsDeleted() || !a_to->GetContainer()) {   // never move into something that cannot hold it
			SKSE::log::error("move refused ({}): {} or {} is deleted / not a container", a_why, RefName(a_from), RefName(a_to));
			return false;
		}
		const int fromBefore = CountOf(a_from, a_obj);
		const int toBefore = CountOf(a_to, a_obj);
		if (fromBefore < a_count) {
			SKSE::log::error("move refused ({}): {} has {} x {} [{}], {} asked", a_why, RefName(a_from), fromBefore, NameOf(a_obj), FormKey(a_obj), a_count);
			return false;
		}
		// giving to a container = the container menu's "store"; taking = its "take"
		const auto reason = fromPlayer ? RE::ITEM_REMOVE_REASON::kStoreInContainer : RE::ITEM_REMOVE_REASON::kRemove;
		a_from->RemoveItem(a_obj, a_count, reason, a_extra, a_to);
		const int fromAfter = CountOf(a_from, a_obj);
		const int toAfter = CountOf(a_to, a_obj);
		if (fromAfter != fromBefore - a_count || toAfter != toBefore + a_count) {
			Halt(std::format("{}: moving {} x {} [{}] {} -> {}: source {} -> {}, destination {} -> {}", a_why, a_count, NameOf(a_obj), FormKey(a_obj),
				RefName(a_from), RefName(a_to), fromBefore, fromAfter, toBefore, toAfter));
			return false;
		}
		SKSE::log::info("move ({}): {} x {} [{}]{} {} -> {}", a_why, a_count, NameOf(a_obj), FormKey(a_obj), a_extra ? " (one copy with its own data)" : "",
			RefName(a_from), RefName(a_to));
		return true;
	}

	// v0.6.0: which copies by enchantment. "Enchanted" here is a copy the PLAYER enchanted (Sig::ench); a plain copy never is one.
	// For an item that is enchanted by itself (EnchantedItself) every copy is enchanted and none says so: move those with kAny.
	enum class Copies
	{
		kAny,
		kOrdinary,
		kEnchanted
	};

	struct Pick   // which copies a bulk move may take
	{
		bool   worn{ false };
		bool   favorites{ true };
		Copies copies{ Copies::kAny };   // v0.6.0; every Pick{ a, b } written before it means what it meant
	};

	struct Moved
	{
		int  count{ 0 };
		bool ok{ true };   // false = a checked move failed; the caller must stop
	};

	// Moves up to a_want copies: plain copies first, then copies with their own data that the policy allows. Quest copies never.
	// v0.6.0: Pick::copies. kEnchanted leaves the plain copies and takes only copies with Sig::ench; kOrdinary takes the plain
	// copies and the copies without it.
	inline Moved MoveUnits(RE::TESObjectREFR* a_from, RE::TESObjectREFR* a_to, RE::TESBoundObject* a_obj, int a_want, const Pick& a_pick, const char* a_why)
	{
		Moved m;
		for (int guard = 0; m.count < a_want && guard < 1024; ++guard) {
			const auto v = ViewOne(a_from, a_obj);   // looked up again before every move: no pointer outlives a change
			if (!v) break;
			const int left = a_want - m.count;
			if (v->plain > 0 && a_pick.copies != Copies::kEnchanted) {
				const int n = (std::min)(left, v->plain);
				if (!Transfer(a_from, a_to, a_obj, n, nullptr, a_why)) {
					m.ok = false;
					return m;
				}
				m.count += n;
				if (const auto after = ViewOne(a_from, a_obj); after && after->plain != v->plain - n)
					SKSE::log::warn("move ({}): the game picked different copies of {} than asked ({} plain before, {} after, {} moved)", a_why, NameOf(a_obj), v->plain, after->plain, n);
				continue;
			}
			const Inst* pick = nullptr;
			for (const auto& i : v->insts) {
				if (i.quest || (i.worn && !a_pick.worn) || (i.fav && !a_pick.favorites)) continue;
				if (a_pick.copies != Copies::kAny && (i.sig.ench != 0) != (a_pick.copies == Copies::kEnchanted)) continue;   // v0.6.0
				pick = &i;
				break;
			}
			if (!pick) break;
			const int n = (std::min)(left, pick->count);
			if (!Transfer(a_from, a_to, a_obj, n, pick->x, a_why)) {
				m.ok = false;
				return m;
			}
			m.count += n;
		}
		return m;
	}

	// Moves exactly one copy that looks like a_sig (unworn copies first). Used by the outfit swap.
	// v0.4.7 (review 2026-12-18, D2): a_pick as in MoveUnits. Up to v0.4.6 a favourited twin of the wanted copy (the same item with
	// the same tempering / enchantment / name) could be taken in its place: it has a data list of its own, a plain copy has none.
	inline bool MoveOneBySig(RE::TESObjectREFR* a_from, RE::TESObjectREFR* a_to, RE::TESBoundObject* a_obj, const Sig& a_sig, const Pick& a_pick, const char* a_why)
	{
		const auto v = ViewOne(a_from, a_obj);
		if (!v) return false;
		const Inst* best = nullptr;
		for (const auto& i : v->insts) {
			if (i.quest || !(i.sig == a_sig)) continue;
			if ((i.worn && !a_pick.worn) || (i.fav && !a_pick.favorites)) continue;
			if (!best || (best->worn && !i.worn)) best = &i;
		}
		if (a_sig == Sig{} && v->plain > 0 && (!best || best->worn)) return Transfer(a_from, a_to, a_obj, 1, nullptr, a_why);
		if (best) return Transfer(a_from, a_to, a_obj, 1, best->x, a_why);
		SKSE::log::warn("move ({}): no copy of {} matches on {}", a_why, NameOf(a_obj), RefName(a_from));
		return false;
	}

	// ------------------------------------------------------------------ outfit lists (v0.5.0 = release 1.2; SHARED PIECES since v0.5.1)
	// Every Armor Rack has a list: the pieces of its outfit (the item, and what tells that copy from another: Sig). The list is
	// kept whether the outfit is worn or not, and ONE PIECE CAN BE IN SEVERAL LISTS (Kraous 2026-12-21 14:30, after his test of
	// v0.5.0, where a piece was in one outfit at a time and saving a mixed outfit took the first outfit apart).
	// No item is "in" a list: a list only names things. Where a piece is - on the player, in the pack, in some rack's container -
	// is looked up each time it matters (KHRacks.h Look / Locate). Losing the lists loses no item.
	// `worn` = the rack whose outfit is being worn (one at a time), or -1.
	// Co-save: 'KHOL' (every list) and 'KHOF' (which one is worn), KHSave.h.
	// It lives here, before the vaults, because Autosort must leave listed pieces alone (KHVault.h); the work is in KHRacks.h.
	struct OutfitPiece
	{
		RE::FormID id{ 0 };   // the armor's base item
		Sig        sig;       // tempering, enchantment and name as they were when it was saved or last seen worn

		bool operator==(const OutfitPiece&) const = default;
	};

	constexpr std::size_t kListMax = 512;   // pieces in one list (what the co-save reads back)

	struct OutfitBook
	{
		int                                            worn{ -1 };   // 0-based; -1 = no rack's outfit is being worn
		std::array<std::vector<OutfitPiece>, kRackMax> list;         // per rack; empty = the rack has no list (KHRacks.h FillLists)
	};
	inline OutfitBook Outfits;

	// v0.5.1: Autosort leaves every copy of an item that some rack's list names (v0.5.0: the worn outfit's only). A piece of an
	// outfit that is not worn may well be in the pack; swept into the Armor vault it would be "not found" by its outfit.
	inline bool InAnyOutfit(const RE::TESBoundObject* a_obj)
	{
		if (!a_obj) return false;
		const auto id = a_obj->GetFormID();
		for (const auto& list : Outfits.list)
			for (const auto& p : list)
				if (p.id == id) return true;
		return false;
	}
}
