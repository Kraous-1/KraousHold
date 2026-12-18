// SPDX-License-Identifier: GPL-3.0-or-later  (the DLL source from v0.4.0 on; the ESP, meshes, textures, the ledger text and the lore are not)
// Kraous Hold - Armor Racks: swap what you wear with what a rack holds.
// Order (master doc "Outfit swap order"): list the worn armor -> rack to player -> change clothes -> old outfit to the rack.
// Every move is a checked move. If any step fails the swap stops: each item is then on the player or in the rack, and the
// log says which. Nothing is ever "in transit".
#pragma once

namespace KH::Racks
{
	// Hair-only pieces (wigs, SMP hair) stay on. A helmet or hood that also covers the hair slot is NOT skipped:
	// only pieces whose every slot is in swapSkipSlots, and that are not headgear by keyword.
	inline bool IsHairOnly(const RE::TESObjectARMO* a_armor)
	{
		std::uint32_t skip = 0;
		for (const int s : RL.swapSkipSlots)
			if (s >= 30 && s <= 61) skip |= 1u << (s - 30);
		const auto mask = a_armor->GetSlotMask().underlying();
		if (!skip || !(mask & skip) || (mask & ~skip)) return false;
		return !HasAnyKeyword(a_armor, { "ArmorHelmet"sv, "ClothingHead"sv, "ClothingCirclet"sv });
	}

	// What keeps a piece out of a swap (Kraous 2026-12-12 13:47): the player's lock flag, favourites (when protected), and the
	// safety rules (protected plugins, non-playable, unnamed, quest). The "unique plugins" list does NOT: no outfit is left
	// unswapped by default. Racks are for armor only - weapons are never part of a swap.
	inline Deny SwapDeny(RE::TESBoundObject* a_obj)
	{
		const auto d = ObjectDeny(a_obj);
		return d == Deny::kUnique ? Deny::kNone : d;
	}

	inline bool Eligible(RE::TESBoundObject* a_obj, const Inst& a_inst)
	{
		const auto armor = a_obj->As<RE::TESObjectARMO>();
		if (!armor || SwapDeny(a_obj) != Deny::kNone) return false;
		if (a_inst.quest || (a_inst.fav && S.protectFavorites)) return false;
		if (!S.swapShields && armor->IsShield()) return false;   // v0.4.1 (Kraous 2026-12-13): shields stay unless the option is on
		return !IsHairOnly(armor);
	}

	// ------------------------------------------------------------------ rack names (v0.4.1, Kraous 2026-12-13 00:55: "auto-name from the
	// pieces inside + rename in the rack menu"). The automatic name: the words most pieces' names begin with ("Paladin Lightwalker"
	// from "Paladin Lightwalker Cuirass / Boots / Gauntlets"), shared by at least two pieces and at least half of them; else the
	// body piece's name; else the first piece's. "" = the rack holds no armor.
	inline std::string AutoName(int a_rack)
	{
		if (a_rack < 0 || a_rack >= kRackMax || !F.rack[a_rack]) return {};
		std::vector<std::string> names;
		std::string              body;
		for (const auto& v : ViewAll(F.rack[a_rack], [](RE::TESBoundObject& o) { return o.IsArmor(); })) {
			const std::string n = NameOf(v.obj);
			if (n.empty()) continue;
			names.push_back(n);
			const auto armor = v.obj->As<RE::TESObjectARMO>();
			if (armor && body.empty() && armor->GetSlotMask().any(RE::BIPED_MODEL::BipedObjectSlot::kBody)) body = n;
		}
		if (names.empty()) return {};
		std::sort(names.begin(), names.end());
		std::map<std::string, int> count;   // "word", "word word", "word word word" -> pieces whose name begins with it
		for (const auto& n : names) {
			std::size_t at = 0;
			for (int words = 0; words < 3 && at < n.size(); ++words) {
				const auto sp = n.find(' ', at);
				if (sp == std::string::npos) break;   // the whole name is never a prefix: a set shares a beginning, not a full name
				++count[n.substr(0, sp)];
				at = sp + 1;
			}
		}
		std::string best;
		int         bestN = 0;
		for (const auto& [prefix, n] : count) {
			if (n < 2 || n * 2 < static_cast<int>(names.size())) continue;
			if (n > bestN || (n == bestN && prefix.size() > best.size())) {
				best = prefix;
				bestN = n;
			}
		}
		if (!best.empty()) return best;
		return !body.empty() ? body : names.front();
	}

	// what the menus show: the player's own name, else "Rack 3: Paladin Lightwalker", else "Armor Rack 3"
	inline std::string Title(int a_rack)
	{
		if (a_rack < 0 || a_rack >= kRackMax) return {};
		if (!RackNames[a_rack].empty()) return RackNames[a_rack];
		const auto name = AutoName(a_rack);
		return name.empty() ? std::format("Armor Rack {}", a_rack + 1) : std::format("Rack {}: {}", a_rack + 1, name);
	}

	inline void Rename(int a_rack, std::string a_name)   // "" = back to the automatic name
	{
		if (a_rack < 0 || a_rack >= kRackMax) return;
		while (!a_name.empty() && a_name.back() == ' ') a_name.pop_back();
		if (a_name.size() > 48) a_name.resize(48);
		RackNames[a_rack] = std::move(a_name);
	}

	struct Piece
	{
		RE::TESBoundObject* obj{ nullptr };
		Sig                 sig;
	};

	struct SwapResult
	{
		bool        ok{ false };
		Block       block{ Block::kNone };
		int         putOn{ 0 };
		int         stored{ 0 };
		std::string note;
	};

	inline RE::ExtraDataList* FindCopy(RE::TESObjectREFR* a_ref, const Piece& a_piece, bool a_worn, bool& a_found)
	{
		a_found = false;
		const auto v = ViewOne(a_ref, a_piece.obj);
		if (!v) return nullptr;
		for (const auto& i : v->insts) {
			if (i.worn == a_worn && i.sig == a_piece.sig) {
				a_found = true;
				return i.x;
			}
		}
		if (!a_worn && a_piece.sig == Sig{} && v->plain > 0) a_found = true;   // a plain copy: no extra data to pass
		return nullptr;
	}

	inline SwapResult Swap(int a_rack)   // 0-based
	{
		SwapResult r;
		r.block = Blocked();
		if (r.block == Block::kNone && Craft::loan.active) r.block = Block::kLoan;
		if (r.block != Block::kNone) {
			r.note = BlockText(r.block);
			return r;
		}
		if (a_rack < 0 || a_rack >= kRackMax || a_rack >= static_cast<int>(ST.racksUnlocked) || !F.rack[a_rack]) {
			r.note = "That rack is not unlocked.";
			return r;
		}
		auto pc = RE::PlayerCharacter::GetSingleton();
		auto rack = F.rack[a_rack];
		auto em = RE::ActorEquipManager::GetSingleton();
		if (!em) return r;
		const auto isArmor = [](RE::TESBoundObject& o) { return o.IsArmor(); };

		// 1. the armor worn now (minus locked, favourite, protected-plugin, non-playable, quest and hair-only pieces). Armor only.
		std::vector<Piece> old;
		for (const auto& v : ViewAll(pc, isArmor))
			for (const auto& i : v.insts)
				if (i.worn && Eligible(v.obj, i)) old.push_back(Piece{ v.obj, i.sig });

		// what the rack holds (armor only: anything else the player stored there stays there)
		std::vector<Piece> fresh;
		for (const auto& v : ViewAll(rack, isArmor)) {
			if (SwapDeny(v.obj) != Deny::kNone) continue;
			if (const auto armor = v.obj->As<RE::TESObjectARMO>(); !S.swapShields && armor && armor->IsShield()) continue;   // v0.4.1: a shield in the rack stays there too
			for (int k = 0; k < v.plain; ++k) fresh.push_back(Piece{ v.obj, Sig{} });
			for (const auto& i : v.insts)
				if (!i.quest)
					for (int k = 0; k < i.count; ++k) fresh.push_back(Piece{ v.obj, i.sig });
		}
		// the same piece on both sides (same item, same tempering / enchantment / name) stays where it is
		for (auto o = old.begin(); o != old.end();) {
			auto f = std::find_if(fresh.begin(), fresh.end(), [&](const Piece& p) { return p.obj == o->obj && p.sig == o->sig; });
			if (f != fresh.end()) {
				fresh.erase(f);
				o = old.erase(o);
			} else {
				++o;
			}
		}
		SKSE::log::info("swap rack {}: {} worn pieces to store, {} pieces to put on", a_rack + 1, old.size(), fresh.size());
		if (old.empty() && fresh.empty()) {
			r.ok = true;
			r.note = "Nothing to swap.";
			return r;
		}

		// 2. rack -> player, each move checked
		for (const auto& p : fresh) {
			if (!MoveOneBySig(rack, pc, p.obj, p.sig, Pick{ true, true }, "rack to player")) {
				r.note = "The swap stopped while taking the rack's outfit. Nothing is lost: see KraousHold.log.";
				SKSE::log::error("swap rack {}: stopped at step 2 ({} of {} taken). Taken pieces are on the player, the rest is still in the rack; the worn outfit was not touched.",
					a_rack + 1, r.putOn, fresh.size());
				return r;
			}
			++r.putOn;
		}

		// 3. take the old outfit off, put the rack's outfit on (both pieces are on the player the whole time)
		for (const auto& p : old) {
			bool found = false;
			auto x = FindCopy(pc, p, true, found);
			if (found) em->UnequipObject(pc, p.obj, x, 1, nullptr, false, false, false, true);
		}
		int equipped = 0;
		for (const auto& p : fresh) {
			bool found = false;
			auto x = FindCopy(pc, p, false, found);
			if (!found) {
				SKSE::log::warn("swap rack {}: {} is on the player but its copy was not found to equip", a_rack + 1, NameOf(p.obj));
				continue;
			}
			em->EquipObject(pc, p.obj, x, 1, nullptr, false, false, false, true);
			++equipped;
		}
		{   // v0.4.0 read-back of UnequipObject / EquipObject (the log only: two rings from a rack cannot both be worn, and so on)
			int stillOn = 0, nowOn = 0;
			for (const auto& p : old) {
				bool found = false;
				FindCopy(pc, p, true, found);
				if (found) ++stillOn;
			}
			for (const auto& p : fresh) {
				bool found = false;
				FindCopy(pc, p, true, found);
				if (found) ++nowOn;
			}
			SKSE::log::info("selfcheck: swap rack {}: {} of {} old pieces still read as worn (expect 0), {} of {} rack pieces read as worn (expect {})",
				a_rack + 1, stillOn, old.size(), nowOn, fresh.size(), equipped);
			if (stillOn || nowOn != equipped) SKSE::log::warn("selfcheck: swap rack {}: the worn state is not what was asked for - noted only (slot clashes can cause it)", a_rack + 1);
		}

		// 4. old outfit -> rack, each move checked (unworn copies first, so the outfit just put on is never taken)
		for (const auto& p : old) {
			if (!MoveOneBySig(pc, rack, p.obj, p.sig, Pick{ true, !S.protectFavorites }, "player to rack")) {   // v0.4.7: never the favourited twin
				r.note = "The swap stopped while storing your old outfit. Nothing is lost: see KraousHold.log.";
				SKSE::log::error("swap rack {}: stopped at step 4 ({} of {} stored). The rack's outfit and the unstored pieces are on the player.",
					a_rack + 1, r.stored, old.size());
				return r;
			}
			++r.stored;
		}
		r.ok = true;
		SKSE::log::info("swap rack {}: done - {} put on ({} equip calls), {} stored", a_rack + 1, r.putOn, equipped, r.stored);
		Emit(KraousHoldAPI::kRackSwap, KraousHoldAPI::Source::kNone, static_cast<std::uint32_t>(a_rack + 1), static_cast<std::uint32_t>(r.putOn));
		return r;
	}

	inline bool UnlockNext()   // the config window's "+1"
	{
		if (static_cast<int>(ST.racksUnlocked) >= F.rackCount) return false;   // v0.4.2: as many as the loaded ESP has (30; 20 with an older ESP)
		++ST.racksUnlocked;
		SKSE::log::info("racks: {} unlocked", ST.racksUnlocked);
		return true;
	}

	// v0.4.5: the config window's "-1" (Kraous 2026-12-14). Only an EMPTY last rack goes: nothing can end up in a rack that is not
	// shown. Returns 0 = taken away, n > 0 = it still holds n pieces, -1 = not possible (the last one, or the Hold is not loaded).
	inline int LockLast()
	{
		const int open = RacksOpen();
		if (!F.ok || open <= kRackFloor) return -1;
		const int last = open - 1;
		int       pieces = 0;
		for (const auto& v : ViewAll(F.rack[last])) pieces += v.total;
		if (pieces > 0) return pieces;
		ST.racksUnlocked = static_cast<std::uint32_t>(last);
		RackNames[last].clear();
		SKSE::log::info("racks: Armor Rack {} taken away (it was empty); {} unlocked", last + 1, ST.racksUnlocked);
		return 0;
	}

	// v0.4.5 (code review, finding 2): after a load, no rack that holds something stays hidden. The rack count lives in the co-save;
	// a save made without the DLL, or copied without its .skse file, comes back with the count of a new game (5), and the armor in
	// racks 6 and up was neither shown nor searched until "+1 rack" was pressed for each. Now the count is raised to the highest
	// rack that holds anything. It never lowers the count.
	inline void ShowFilledRacks()
	{
		if (!F.ok) return;
		for (int r = F.rackCount - 1; r >= static_cast<int>(ST.racksUnlocked); --r) {
			if (!F.rack[r]) continue;
			int pieces = 0;
			for (const auto& v : ViewAll(F.rack[r])) pieces += v.total;
			if (pieces <= 0) continue;
			SKSE::log::warn("racks: Armor Rack {} holds {} piece{}, but this save had only {} racks unlocked (was its co-save lost?) - racks 1 to {} are shown now",
				r + 1, pieces, pieces == 1 ? "" : "s", ST.racksUnlocked, r + 1);
			ST.racksUnlocked = static_cast<std::uint32_t>(r + 1);
			return;
		}
	}

	// locking (config window / swap screen): a locked item is never moved by autosort, swaps or crafting returns
	inline void SetLocked(RE::TESBoundObject* a_obj, bool a_locked)
	{
		if (!a_obj) return;
		if (a_locked)
			Locked.insert(a_obj->GetFormID());
		else
			Locked.erase(a_obj->GetFormID());
		SKSE::log::info("lock: {} [{}] {}", NameOf(a_obj), FormKey(a_obj), a_locked ? "locked" : "unlocked");
	}

	inline bool IsLocked(const RE::TESBoundObject* a_obj) { return a_obj && Locked.contains(a_obj->GetFormID()); }
}
