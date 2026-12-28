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
// Kraous Hold - Armor Racks: a rack is an outfit (v0.5.0, "outfit lists" below; up to v0.4.9 a rack swapped what was worn
// with what it held: src_v049\KHRacks.h Swap). v0.5.1: every rack keeps its own list and a piece can be in several
// (v0.5.0, where the list existed only while the outfit was worn and a piece was in one outfit: src_v050\KHRacks.h).
// Every move is a checked move. If any step fails the action stops: each item is then on the player or in a rack, and the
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
		const auto add = [&](const RE::TESBoundObject* a_obj) {
			const std::string n = NameOf(a_obj);
			if (n.empty()) return;
			names.push_back(n);
			const auto armor = a_obj->As<RE::TESObjectARMO>();
			if (armor && body.empty() && armor->GetSlotMask().any(RE::BIPED_MODEL::BipedObjectSlot::kBody)) body = n;
		};
		for (const auto& p : Outfits.list[a_rack])   // v0.5.1: a rack is named from its outfit list, wherever the pieces are (v0.5.0: from what it held, and the worn outfit)
			if (const auto obj = RE::TESForm::LookupByID<RE::TESBoundObject>(p.id)) add(obj);
		if (names.empty())   // no list: from the armor it holds, as in 1.0 / 1.1
			for (const auto& v : ViewAll(F.rack[a_rack], [](RE::TESBoundObject& o) { return o.IsArmor(); })) add(v.obj);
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

	// ------------------------------------------------------------------ outfit lists (v0.5.0 = release 1.2; SHARED PIECES since v0.5.1)
	// Kraous 2026-12-21, after a comment on Nexus: up to 1.1 a rack only knew "Swap with what I'm wearing". Saving an outfit that
	// way undressed the player, and changing outfits put the worn one into the OTHER rack, so sets got mixed. v0.5.0 made a rack an
	// outfit, with a piece in ONE outfit at a time. Kraous's own test showed what that does to a mixed outfit: wearing Paladin, he
	// changed two pieces and saved to another rack; the four Paladin pieces he still had on changed racks with it, and "Wear
	// Paladin" then left him in two pieces. So, v0.5.1 (Kraous 14:30, "shared pieces"):
	//   Every rack has its own LIST of pieces (KHItems.h Outfits), kept whether its outfit is worn or not. A piece can be in several.
	//   Save what I'm wearing    this rack's list is what is worn now. Nothing comes off and nothing moves, on any rack, and no
	//                            other rack's list changes. A piece that leaves the list of a rack that is saved again stays
	//                            where it is (in that rack, if it was there).
	//   Wear this outfit         every listed piece is gathered from where it is: on the body it stays on; in the pack it is put
	//                            on; in ANY rack's container it is brought (checked move) and put on. Of the outfit worn until now,
	//                            the pieces this one does not use go into THAT outfit's rack; shared pieces stay on. Of the other
	//                            things worn, only what is in the way (the same body slots) comes off, into the pack (decision 2).
	//   Update                   = Save, on the rack whose outfit is worn (decision 3: what left the outfit stays in the pack).
	//   Put its pieces back on   = Wear, on the rack whose outfit is worn.
	//   Put this outfit away     its pieces on the player go into this rack's container (the one way to end up undressed).
	//   Forget this outfit       the list is cleared. Nothing moves.
	// A rack that has no list takes it from the armor in its container (FillLists): every rack filled with 1.0 / 1.1, a rack whose
	// co-save was lost, and a rack filled by hand at a doorway. Nothing moves when the DLL is updated.
	// Where a listed piece is, is looked up each time (Look, Locate):
	//   1 the very copy that was listed (item + tempering / enchantment / name), worn      2 the same, in the pack
	//   3 the same, in a rack's container (the outfit's own rack first)
	//   4 a copy of the same ITEM that is worn now (tempered, enchanted or renamed since; or its like in its place)
	// For the outfit being worn, 4 comes before 3: what you have on in its place is the outfit's piece. An unworn copy that does
	// not match is never taken for it: such a piece is "not found" and is named, never guessed. The vaults are not searched.
	// Every item move is the checked move (KHItems.h). If a step fails the action stops: each item is then on the player or in a
	// rack. The lists only name things, so a stop cannot leave one wrong. What keeps a piece out of all this is unchanged
	// (Eligible): kept-on pieces, favourites, protected plugins, quest items, hair-only pieces, shields unless the option is on.
	// kRackSwap (KraousHoldAPI.h) is sent when "Wear this outfit" changes the outfit worn; the other actions send nothing.
	enum class Op
	{
		kWear,
		kSave,
		kUpdate,
		kPutOn,
		kPutAway,
		kForget   // v0.5.1
	};

	struct OutfitResult
	{
		bool        ok{ false };
		Block       block{ Block::kNone };
		int         putOn{ 0 };
		int         stored{ 0 };
		std::string note;
	};

	inline bool RackOpen(int a_rack) { return a_rack >= 0 && a_rack < RacksOpen() && a_rack < kRackMax && F.rack[a_rack] != nullptr; }

	// the rack whose outfit is being worn (0-based), or -1
	inline int WornRack() { return RackOpen(Outfits.worn) && !Outfits.list[Outfits.worn].empty() ? Outfits.worn : -1; }

	inline std::uint32_t SlotsOf(const RE::TESBoundObject* a_obj)
	{
		const auto armor = a_obj ? a_obj->As<RE::TESObjectARMO>() : nullptr;
		return armor ? static_cast<std::uint32_t>(armor->GetSlotMask().underlying()) : 0u;
	}

	inline std::string NameList(const std::vector<std::string>& a_names, std::size_t a_max = 4)   // "a, b, c, d and 2 more"
	{
		std::string s;
		for (std::size_t i = 0; i < a_names.size() && i < a_max; ++i) {
			if (i) s += ", ";
			s += a_names[i];
		}
		if (a_names.size() > a_max) s += std::format(" and {} more", a_names.size() - a_max);
		return s;
	}

	inline std::string Pieces(std::size_t a_n) { return std::format("{} piece{}", a_n, a_n == 1 ? "" : "s"); }

	inline const char* PieceName(const RE::TESBoundObject* a_obj) { return a_obj ? NameOf(a_obj) : "(an item that is not in this load order)"; }

	// the armor worn now that a rack may keep: what "Save" and "Update" record
	inline std::vector<Piece> WornNow(RE::PlayerCharacter* a_pc)
	{
		std::vector<Piece> out;
		for (const auto& v : ViewAll(a_pc, [](RE::TESBoundObject& o) { return o.IsArmor(); }))
			for (const auto& i : v.insts)
				if (i.worn && Eligible(v.obj, i)) out.push_back(Piece{ v.obj, i.sig });
		return out;
	}

	// the armor in a rack's container that a rack may hand out (what a rack WITHOUT a list takes as its list: FillLists)
	inline std::vector<Piece> InRack(int a_rack)
	{
		std::vector<Piece> out;
		if (!RackOpen(a_rack)) return out;
		for (const auto& v : ViewAll(F.rack[a_rack], [](RE::TESBoundObject& o) { return o.IsArmor(); })) {
			if (SwapDeny(v.obj) != Deny::kNone) continue;
			if (const auto armor = v.obj->As<RE::TESObjectARMO>(); !S.swapShields && armor && armor->IsShield()) continue;   // v0.4.1: a shield in the rack stays there
			for (int k = 0; k < v.plain; ++k) out.push_back(Piece{ v.obj, Sig{} });
			for (const auto& i : v.insts)
				if (!i.quest)
					for (int k = 0; k < i.count; ++k) out.push_back(Piece{ v.obj, i.sig });
		}
		return out;
	}

	// A rack that has no list takes it from the armor in its container. Nothing moves. Returns how many racks got a list.
	inline int FillLists(const char* a_when)
	{
		int made = 0;
		for (int r = 0; r < RacksOpen() && r < kRackMax; ++r) {
			if (!F.rack[r] || !Outfits.list[r].empty()) continue;
			const auto held = InRack(r);
			if (held.empty()) continue;
			auto& list = Outfits.list[r];
			for (const auto& p : held) {
				if (list.size() >= kListMax) break;
				list.push_back(OutfitPiece{ p.obj->GetFormID(), p.sig });
			}
			++made;
			SKSE::log::info("outfit: rack {} had no list ({}): its list is now the {} it holds. Nothing was moved.", r + 1, a_when, Pieces(list.size()));
		}
		return made;
	}

	// ---- where the pieces are
	struct Unit   // one copy of a piece of armor, where it is now
	{
		RE::TESBoundObject* obj{ nullptr };
		Sig                 sig;
		bool                worn{ false };
		bool                free{ false };   // an Armor Rack may move it and put it on (the player's: Eligible; a rack's: not kept on / protected, not a shield with the option off)
	};

	struct Where   // everything a listed piece can be found in, read once per action
	{
		std::vector<Unit>                       pc;     // the player: worn and in the pack
		std::array<std::vector<Unit>, kRackMax> rack;   // every unlocked rack's container
	};

	constexpr int kCopiesMax = 16;   // copies of one stack that are looked at one by one (no list names more of the same)

	inline Where Look(RE::PlayerCharacter* a_pc)
	{
		Where w;
		if (!a_pc) return w;
		for (const auto& v : ViewAll(a_pc, [](RE::TESBoundObject& o) { return o.IsArmor(); })) {
			for (const auto& i : v.insts) {
				if (i.quest) continue;
				const bool free = Eligible(v.obj, i);
				for (int k = 0; k < i.count && k < kCopiesMax; ++k) w.pc.push_back(Unit{ v.obj, i.sig, i.worn, free });
			}
			if (v.plain > 0) {
				const bool free = Eligible(v.obj, Inst{});
				for (int k = 0; k < v.plain && k < kCopiesMax; ++k) w.pc.push_back(Unit{ v.obj, Sig{}, false, free });
			}
		}
		for (int r = 0; r < RacksOpen() && r < kRackMax; ++r) {
			if (!F.rack[r]) continue;
			for (const auto& v : ViewAll(F.rack[r], [](RE::TESBoundObject& o) { return o.IsArmor(); })) {
				const auto armor = v.obj->As<RE::TESObjectARMO>();
				const bool free = SwapDeny(v.obj) == Deny::kNone && !(armor && armor->IsShield() && !S.swapShields);
				for (int k = 0; k < v.plain && k < kCopiesMax; ++k) w.rack[r].push_back(Unit{ v.obj, Sig{}, false, free });
				for (const auto& i : v.insts) {
					if (i.quest) continue;
					for (int k = 0; k < i.count && k < kCopiesMax; ++k) w.rack[r].push_back(Unit{ v.obj, i.sig, false, free });
				}
			}
		}
		return w;
	}

	enum class At
	{
		kMissing,   // found nowhere: sold, dropped, in a vault or a chest
		kOn,        // on the body
		kPack,      // in the pack
		kRack       // in a rack's container
	};

	struct Spot   // one listed piece, looked for now. Same order as the list.
	{
		RE::TESBoundObject* obj{ nullptr };   // null: the item is not in this load order
		Sig                 sig;              // of the copy that was found (the listed one while missing)
		At                  at{ At::kMissing };
		int                 rack{ -1 };       // kRack: which rack's container (0-based)
		int                 unit{ -1 };       // kOn / kPack: its place in Where::pc. Two lists that find the same unit share that piece.
		bool                exact{ false };   // found as the very copy that was listed
		bool                free{ false };    // an Armor Rack may move it / put it on now
	};

	// a_home: the list's own rack (searched first among the racks). a_wornFirst: the list is the outfit being worn.
	// Each copy answers for one entry of THIS list; another list is looked up afresh and may find the same copy (a shared piece).
	inline std::vector<Spot> Locate(const std::vector<OutfitPiece>& a_list, const Where& a_w, int a_home, bool a_wornFirst)
	{
		std::vector<Spot> out(a_list.size());
		for (std::size_t i = 0; i < a_list.size(); ++i) {
			out[i].obj = RE::TESForm::LookupByID<RE::TESBoundObject>(a_list[i].id);
			out[i].sig = a_list[i].sig;
		}
		std::vector<char> pcTaken(a_w.pc.size(), 0);
		const auto onPlayer = [&](bool a_worn, bool a_exact) {
			for (std::size_t i = 0; i < out.size(); ++i) {
				if (out[i].at != At::kMissing || !out[i].obj) continue;
				for (std::size_t u = 0; u < a_w.pc.size(); ++u) {
					const auto& unit = a_w.pc[u];
					if (pcTaken[u] || unit.obj != out[i].obj || unit.worn != a_worn) continue;
					if (a_exact && !(unit.sig == a_list[i].sig)) continue;
					pcTaken[u] = 1;
					out[i].at = a_worn ? At::kOn : At::kPack;
					out[i].unit = static_cast<int>(u);
					out[i].sig = unit.sig;
					out[i].exact = unit.sig == a_list[i].sig;
					out[i].free = unit.free;
					break;
				}
			}
		};
		const auto inRacks = [&]() {
			std::vector<int> order;   // the outfit's own rack, then the rack of the outfit being worn, then the others as numbered
			if (a_home >= 0 && a_home < kRackMax) order.push_back(a_home);
			if (Outfits.worn >= 0 && Outfits.worn < kRackMax && Outfits.worn != a_home) order.push_back(Outfits.worn);
			for (int r = 0; r < kRackMax; ++r)
				if (r != a_home && r != Outfits.worn) order.push_back(r);
			for (const int r : order) {
				const auto& units = a_w.rack[static_cast<std::size_t>(r)];
				if (units.empty()) continue;
				std::vector<char> taken(units.size(), 0);
				for (std::size_t i = 0; i < out.size(); ++i) {
					if (out[i].at != At::kMissing || !out[i].obj) continue;
					for (std::size_t u = 0; u < units.size(); ++u) {
						if (taken[u] || units[u].obj != out[i].obj || !(units[u].sig == a_list[i].sig)) continue;
						taken[u] = 1;
						out[i].at = At::kRack;
						out[i].rack = r;
						out[i].exact = true;
						out[i].free = units[u].free;
						break;
					}
				}
			}
		};
		onPlayer(true, true);    // 1
		onPlayer(false, true);   // 2
		if (a_wornFirst) {
			onPlayer(true, false);   // 4 before 3: while an outfit is worn, what is on in a piece's place is the outfit's piece
			inRacks();
		} else {
			inRacks();               // 3
			onPlayer(true, false);   // 4
		}
		return out;
	}

	// A piece that was found by its item only (4) is known by its present looks from now on. When no copy with the old looks is
	// left anywhere, every other list that named it by those looks follows: a shared piece stays shared after it is tempered.
	inline void Adopt(int a_rack, const std::vector<Spot>& a_spots, const Where& a_w)
	{
		if (a_rack < 0 || a_rack >= kRackMax) return;
		auto& list = Outfits.list[static_cast<std::size_t>(a_rack)];
		for (std::size_t i = 0; i < a_spots.size() && i < list.size(); ++i) {
			const auto& s = a_spots[i];
			if (s.at == At::kMissing || s.exact || !s.obj) continue;
			const OutfitPiece before = list[i];
			list[i].sig = s.sig;
			const auto old = [&](const Unit& u) { return u.obj == s.obj && u.sig == before.sig; };
			bool       left = std::any_of(a_w.pc.begin(), a_w.pc.end(), old);
			for (const auto& units : a_w.rack) left = left || std::any_of(units.begin(), units.end(), old);
			int others = 0;
			if (!left) {
				for (int r = 0; r < kRackMax; ++r) {
					if (r == a_rack) continue;
					for (auto& p : Outfits.list[static_cast<std::size_t>(r)]) {
						if (!(p == before)) continue;
						p.sig = s.sig;
						++others;
					}
				}
			}
			SKSE::log::info("outfit: rack {}: {} is worn with other tempering / enchantment / name than its list said - the list knows it as it is now{}", a_rack + 1,
				PieceName(s.obj), others > 0 ? std::format(" (and {} other list entr{} that named the same piece)", others, others == 1 ? "y" : "ies") : std::string{});
		}
	}

	inline std::string Leftovers(const std::vector<std::string>& a_missing, const std::vector<std::string>& a_stays)   // for the status line
	{
		std::string s;
		if (!a_missing.empty()) s += std::format(" Not found (not on you, not in a rack): {}.", NameList(a_missing));
		if (!a_stays.empty()) s += std::format(" Left as it is (kept on, favourite or protected): {}.", NameList(a_stays));
		return s;
	}

	inline void TakeOff(RE::PlayerCharacter* a_pc, RE::ActorEquipManager* a_em, const Piece& a_piece)
	{
		bool found = false;
		auto x = FindCopy(a_pc, a_piece, true, found);
		if (found) a_em->UnequipObject(a_pc, a_piece.obj, x, 1, nullptr, false, false, false, true);
	}

	inline bool PutOn(RE::PlayerCharacter* a_pc, RE::ActorEquipManager* a_em, const Piece& a_piece)
	{
		bool found = false;
		auto x = FindCopy(a_pc, a_piece, false, found);
		if (!found) return false;
		a_em->EquipObject(a_pc, a_piece.obj, x, 1, nullptr, false, false, false, true);
		return true;
	}

	// how many of a_pieces read as worn; a piece that has a twin in a_except (the same item and looks) is not counted
	inline int CountOn(RE::PlayerCharacter* a_pc, const std::vector<Piece>& a_pieces, const std::vector<Piece>& a_except = {})
	{
		int n = 0;
		for (const auto& p : a_pieces) {
			if (std::any_of(a_except.begin(), a_except.end(), [&](const Piece& q) { return q.obj == p.obj && q.sig == p.sig; })) continue;
			bool found = false;
			FindCopy(a_pc, p, true, found);
			if (found) ++n;
		}
		return n;
	}

	inline bool Ready(OutfitResult& a_r)
	{
		a_r.block = Blocked();
		if (a_r.block == Block::kNone && Craft::loan.active) a_r.block = Block::kLoan;
		if (a_r.block != Block::kNone) a_r.note = BlockText(a_r.block);
		return a_r.block == Block::kNone;
	}

	// Pieces go from the player into a rack, each move checked (unworn copies first, never a favourited twin).
	// If a move fails the rest stays with the player. No list changes either way: the pieces are found where they are next time.
	inline bool SendHome(RE::PlayerCharacter* a_pc, int a_rack, const std::vector<Piece>& a_pieces, int& a_stored)
	{
		for (std::size_t i = 0; i < a_pieces.size(); ++i) {
			const auto& p = a_pieces[i];
			if (MoveOneBySig(a_pc, F.rack[a_rack], p.obj, p.sig, Pick{ true, !S.protectFavorites }, "outfit to its rack")) {
				++a_stored;
				continue;
			}
			SKSE::log::error("outfit: rack {}: stopped after {} of {} pieces went into the rack. The other {} are with the player; the rack's list still names them, so they are found there.",
				a_rack + 1, i, a_pieces.size(), a_pieces.size() - i);
			return false;
		}
		return true;
	}

	// "Wear this outfit"; on the rack whose outfit is worn it is "Put its pieces back on"
	inline OutfitResult Wear(int a_rack)   // 0-based
	{
		OutfitResult r;
		if (!Ready(r)) return r;
		auto pc = RE::PlayerCharacter::GetSingleton();
		auto em = RE::ActorEquipManager::GetSingleton();
		if (!pc || !em) return r;
		if (!RackOpen(a_rack)) {
			r.note = "That rack is not unlocked.";
			return r;
		}
		FillLists("looked at to wear its outfit");
		if (Outfits.list[a_rack].empty()) {
			r.note = "This rack has no outfit to wear.";
			return r;
		}
		const int  was = WornRack();
		const bool again = was == a_rack;
		const auto w = Look(pc);
		const auto spots = Locate(Outfits.list[a_rack], w, a_rack, again);
		Adopt(a_rack, spots, w);

		// this outfit: what is on already, what is put on from the pack, what is brought from a rack first
		struct Fetch
		{
			Piece piece;
			int   rack;
		};
		std::vector<char>        used(w.pc.size(), 0);   // the player's copies this outfit uses: they stay, whatever outfit they came with
		std::vector<Piece>       wear;                   // to put on
		std::vector<Fetch>       fetch;                  // of those, the ones a rack holds
		std::vector<std::string> missing, stays;
		int                      onAlready = 0;
		for (const auto& s : spots) {
			if (s.unit >= 0) used[static_cast<std::size_t>(s.unit)] = 1;
			if (s.at == At::kMissing) {
				missing.emplace_back(PieceName(s.obj));
			} else if (s.at == At::kOn) {
				++onAlready;
			} else if (!s.free) {
				stays.emplace_back(PieceName(s.obj));
			} else {
				wear.push_back(Piece{ s.obj, s.sig });
				if (s.at == At::kRack) fetch.push_back(Fetch{ Piece{ s.obj, s.sig }, s.rack });
			}
		}
		if (wear.empty()) {
			if (onAlready > 0 && again) {
				r.ok = true;
				r.note = "Every piece of this outfit that can be found is on already." + Leftovers(missing, stays);
				return r;
			}
			if (onAlready == 0) {
				r.note = "None of this outfit's pieces can be put on now." + Leftovers(missing, stays);
				SKSE::log::info("outfit: wear rack {}: nothing to put on ({} listed: {} not found, {} left as they are). Nothing was changed.", a_rack + 1, spots.size(),
					missing.size(), stays.size());
				return r;
			}
		}

		// the outfit worn until now: its pieces that this one does not use go into its own rack; shared pieces stay on
		std::vector<Piece> homeOn, homePack;
		std::vector<char>  going(w.pc.size(), 0);
		int                shared = 0;
		if (was >= 0 && !again) {
			for (const auto& s : Locate(Outfits.list[was], w, was, true)) {
				if (s.unit < 0) continue;   // in a rack already, or found nowhere
				const auto u = static_cast<std::size_t>(s.unit);
				if (used[u]) {
					++shared;
					continue;
				}
				if (!s.free) continue;   // kept on / favourite: it stays with the player
				going[u] = 1;
				(s.at == At::kOn ? homeOn : homePack).push_back(Piece{ s.obj, s.sig });
			}
		}
		// decision 2: of the other things worn, only what sits where a piece about to be put on goes comes off, into the pack
		std::uint32_t need = 0;
		for (const auto& p : wear) need |= SlotsOf(p.obj);
		std::vector<Piece> loose;
		for (std::size_t u = 0; u < w.pc.size(); ++u) {
			const auto& unit = w.pc[u];
			if (unit.worn && unit.free && !used[u] && !going[u] && (SlotsOf(unit.obj) & need)) loose.push_back(Piece{ unit.obj, unit.sig });
		}
		SKSE::log::info("outfit: wear rack {}: {} listed - {} on already, {} to put on ({} of them from racks), {} not found, {} left as they are. The outfit worn until now: {} "
						"({} shared pieces stay on, {} on the body and {} in the pack go to its rack). {} other worn pieces are in the way and come off into the pack",
			a_rack + 1, spots.size(), onAlready, wear.size(), fetch.size(), missing.size(), stays.size(),
			again ? std::string("this one") : was >= 0 ? std::format("rack {}", was + 1) : std::string("none"), shared, homeOn.size(), homePack.size(), loose.size());

		// 1. racks -> player, each move checked. Until the first move nothing has changed.
		for (const auto& f : fetch) {
			if (!MoveOneBySig(F.rack[f.rack], pc, f.piece.obj, f.piece.sig, Pick{ true, true }, "rack to player")) {
				r.note = "Stopped while taking the outfit's pieces from the racks. Nothing is lost: see KraousHold.log.";
				SKSE::log::error("outfit: wear rack {}: stopped at step 1 ({} of {} taken). Taken pieces are in the pack, the rest is still in its rack; nothing that was worn has been "
								 "touched, and the outfit worn is the same as before.",
					a_rack + 1, r.putOn, fetch.size());
				return r;
			}
			++r.putOn;
		}

		// 2. off: the old outfit's pieces that go home, and what is in the way. On: this outfit's. (All of it is on the player the whole time.)
		for (const auto& p : homeOn) TakeOff(pc, em, p);
		for (const auto& p : loose) TakeOff(pc, em, p);
		int equipped = 0;
		for (const auto& p : wear) {
			if (PutOn(pc, em, p))
				++equipped;
			else
				SKSE::log::warn("outfit: wear rack {}: {} is on the player but its copy was not found to put on", a_rack + 1, NameOf(p.obj));
		}
		{   // read-back of UnequipObject / EquipObject (the log only: two rings cannot both be worn, and so on)
			const int stillOn = CountOn(pc, homeOn, wear) + CountOn(pc, loose, wear);
			const int nowOn = CountOn(pc, wear);
			SKSE::log::info("selfcheck: wear rack {}: {} of the pieces taken off still read as worn (expect 0), {} of {} pieces put on read as worn (expect {})", a_rack + 1,
				stillOn, nowOn, wear.size(), equipped);
			if (stillOn || nowOn != equipped) SKSE::log::warn("selfcheck: wear rack {}: the worn state is not what was asked for - noted only (slot clashes can cause it)", a_rack + 1);
		}

		// 3. this is the outfit worn now, whatever happens next; then the old outfit's own pieces -> its rack, each move checked
		Outfits.worn = a_rack;
		auto home = homeOn;
		home.insert(home.end(), homePack.begin(), homePack.end());
		const bool homeOk = home.empty() || SendHome(pc, was, home, r.stored);
		r.ok = homeOk;
		r.note = std::format("{}: {} put on", Title(a_rack), Pieces(static_cast<std::size_t>(equipped)));
		if (!fetch.empty()) r.note += std::format(" ({} from the racks)", fetch.size());
		if (onAlready > 0) r.note += std::format(", {} on already", onAlready);
		r.note += ".";
		if (!home.empty()) r.note += std::format(" {}: {} put away.", Title(was), Pieces(static_cast<std::size_t>(r.stored)));
		if (!homeOk) r.note += " Stopped while putting your old outfit away. Nothing is lost: see KraousHold.log.";
		if (!loose.empty()) r.note += std::format(" {} came off into your pack.", Pieces(loose.size()));
		r.note += Leftovers(missing, stays);
		SKSE::log::info("outfit: wear rack {}: done - {} taken from racks, {} equip calls, {} on already; {}", a_rack + 1, r.putOn, equipped, onAlready,
			again ? std::string("it was the outfit worn already") :
			was >= 0 ? std::format("{} of the outfit worn before stored in rack {}, {} shared pieces stayed on", r.stored, was + 1, shared) : std::string("no rack's outfit was worn before"));
		if (!again) Emit(KraousHoldAPI::kRackSwap, KraousHoldAPI::Source::kNone, static_cast<std::uint32_t>(a_rack + 1), static_cast<std::uint32_t>(equipped));
		return r;
	}

	// "Save what I'm wearing as this outfit" (any rack); on the rack whose outfit is worn it is "Update".
	// This rack's list becomes what is worn now. No item moves, nothing comes off, no other rack's list changes.
	inline OutfitResult SaveWorn(int a_rack)   // 0-based
	{
		OutfitResult r;
		if (!Ready(r)) return r;
		auto pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return r;
		if (!RackOpen(a_rack)) {
			r.note = "That rack is not unlocked.";
			return r;
		}
		const int  was = WornRack();
		const bool update = was == a_rack;
		const auto cur = WornNow(pc);
		if (cur.empty()) {
			r.note = update ? "You are not wearing any armor that a rack can keep. To end this outfit, put it away." : "You are not wearing any armor that a rack can keep.";
			return r;
		}
		std::vector<OutfitPiece> fresh;
		for (const auto& p : cur) fresh.push_back(OutfitPiece{ p.obj->GetFormID(), p.sig });
		// what changes in this rack's list - for the words only: nothing is moved either way
		auto&       list = Outfits.list[a_rack];
		const bool  had = !list.empty();
		auto        rest = list;   // what is left in `rest` at the end is no longer part of the outfit
		std::size_t kept = 0;
		for (const auto& p : fresh) {
			if (const auto it = std::find(rest.begin(), rest.end(), p); it != rest.end()) {
				rest.erase(it);
				++kept;
			}
		}
		std::vector<std::string> left;
		for (const auto& p : rest) left.emplace_back(PieceName(RE::TESForm::LookupByID<RE::TESBoundObject>(p.id)));
		const std::size_t added = fresh.size() - kept;
		list = std::move(fresh);
		Outfits.worn = a_rack;
		r.ok = true;
		if (update)
			r.note = std::format("Updated: this outfit is the {} you wear now{}.", Pieces(cur.size()), added ? std::format(" ({} new)", added) : std::string{});
		else
			r.note = std::format("Saved: the {} you wear are this rack's outfit now. Nothing came off, nothing was moved.", Pieces(cur.size()));
		if (!left.empty()) r.note += std::format(" No longer part of it (they stay where they are): {}.", NameList(left));
		if (was >= 0 && !update) r.note += std::format(" {} keeps its own list.", Title(was));
		SKSE::log::info("outfit: rack {} {}: its list is the {} worn now ({} as before, {} new); {} left the list. No item was moved or taken off, no other rack's list was changed.{}",
			a_rack + 1, update ? "updated" : had ? "saved again" : "saved", Pieces(cur.size()), kept, added, left.size(),
			was >= 0 && !update ? std::format(" The outfit worn until now was rack {}; rack {} is the one worn now.", was + 1, a_rack + 1) : std::string{});
		for (const auto& p : cur) SKSE::log::info("outfit: rack {} lists {} [{}]", a_rack + 1, NameOf(p.obj), FormKey(p.obj));
		return r;
	}

	// "Put this outfit away": its pieces on the player are taken off and go into this rack's container, each move checked
	inline OutfitResult PutAway()
	{
		OutfitResult r;
		if (!Ready(r)) return r;
		auto pc = RE::PlayerCharacter::GetSingleton();
		auto em = RE::ActorEquipManager::GetSingleton();
		const int was = WornRack();
		if (!pc || !em || was < 0) {
			r.note = "You are not wearing a rack's outfit.";
			return r;
		}
		const auto w = Look(pc);
		const auto spots = Locate(Outfits.list[was], w, was, true);
		Adopt(was, spots, w);
		std::vector<Piece>       on, inPack;
		std::vector<std::string> missing, stays;
		int                      inRacks = 0;
		for (const auto& s : spots) {
			if (s.at == At::kMissing)
				missing.emplace_back(PieceName(s.obj));
			else if (s.at == At::kRack)
				++inRacks;
			else if (!s.free)
				stays.emplace_back(PieceName(s.obj));
			else
				(s.at == At::kOn ? on : inPack).push_back(Piece{ s.obj, s.sig });
		}
		SKSE::log::info("outfit: put away rack {}: {} on the body and {} in the pack go into the rack; {} are in a rack already, {} not found, {} left as they are", was + 1,
			on.size(), inPack.size(), inRacks, missing.size(), stays.size());
		for (const auto& p : on) TakeOff(pc, em, p);
		if (const int stillOn = CountOn(pc, on))
			SKSE::log::warn("selfcheck: put away rack {}: {} of {} pieces still read as worn after UnequipObject - noted only (the move takes them off)", was + 1, stillOn, on.size());
		auto home = on;
		home.insert(home.end(), inPack.begin(), inPack.end());
		if (!SendHome(pc, was, home, r.stored)) {
			r.note = "Stopped while putting the outfit away. Nothing is lost: see KraousHold.log.";
			return r;   // it still counts as the outfit worn: what was not moved is on the player
		}
		Outfits.worn = -1;
		r.ok = true;
		r.note = std::format("{}: {} put away.", Title(was), Pieces(static_cast<std::size_t>(r.stored)));
		if (inRacks > 0) r.note += std::format(" {} in a rack already.", inRacks == 1 ? std::string("1 was") : std::format("{} were", inRacks));
		r.note += Leftovers(missing, stays);
		SKSE::log::info("outfit: put away rack {}: done - {} stored; no outfit is being worn now. The rack's list is unchanged.", was + 1, r.stored);
		return r;
	}

	// "Forget this outfit": the rack's list is cleared. Nothing moves. Armor that is still in the rack is its outfit again at
	// once (FillLists): so this also means "the outfit is what the rack holds", and on an emptied rack it leaves no outfit.
	inline OutfitResult Forget(int a_rack)   // 0-based
	{
		OutfitResult r;
		if (!Ready(r)) return r;
		if (!RackOpen(a_rack)) {
			r.note = "That rack is not unlocked.";
			return r;
		}
		if (a_rack == WornRack()) {
			r.note = "You are wearing this outfit. Put it away first.";
			return r;
		}
		auto& list = Outfits.list[a_rack];
		if (list.empty()) {
			r.note = "This rack has no outfit.";
			return r;
		}
		const auto n = list.size();
		list.clear();
		if (Outfits.worn == a_rack) Outfits.worn = -1;
		SKSE::log::info("outfit: rack {}: its list of {} was forgotten. No item was moved.", a_rack + 1, Pieces(n));
		FillLists("its list was forgotten and it still holds armor");
		r.ok = true;
		r.note = list.empty() ? "Forgotten: this rack has no outfit now. No item was moved." :
								std::format("Forgotten. The rack still holds {}: that is its outfit now. No item was moved.", Pieces(list.size()));
		return r;
	}

	inline OutfitResult Do(Op a_op, int a_rack)   // what the menus call
	{
		if (a_op == Op::kWear) return Wear(a_rack);
		if (a_op == Op::kSave) return SaveWorn(a_rack);
		if (a_op == Op::kForget) return Forget(a_rack);
		if (a_rack != WornRack()) {   // the page was drawn before something changed
			OutfitResult r;
			r.note = "That is not the outfit you are wearing now.";
			return r;
		}
		return a_op == Op::kUpdate ? SaveWorn(a_rack) : a_op == Op::kPutOn ? Wear(a_rack) : PutAway();
	}

	// A worn piece that was tempered, enchanted or renamed is known by its new looks from then on, so that it is still recognised
	// after it is taken off. Looked at when a crafting menu closes (KHSinks.h); the actions above look for themselves.
	// No timer: nothing here reads an inventory while the player is simply playing.
	inline void Notice()
	{
		if (!F.ok) return;
		const int was = WornRack();
		if (was < 0) return;
		const auto pc = RE::PlayerCharacter::GetSingleton();
		if (!pc) return;
		const auto w = Look(pc);
		Adopt(was, Locate(Outfits.list[was], w, was, true), w);
	}

	// When the Hold's window opens (KHMenu.h): also, a rack without a list takes it from what it holds (a rack filled by hand).
	inline void NoticeAll()
	{
		if (!F.ok) return;
		FillLists("the Hold's window opened");
		Notice();
	}

	// what a rack's page shows about its outfit
	struct Tally
	{
		int                      total{ 0 };   // pieces in its list
		int                      on{ 0 }, pack{ 0 }, here{ 0 }, elsewhere{ 0 }, gone{ 0 };   // on you, in your pack, in this rack, in other racks, not found
		std::vector<std::string> names;        // its pieces (the first twelve)
		int                      more{ 0 };    // ... and how many are not named
		std::string              missing;      // the ones that were not found
	};

	inline Tally TallyOf(int a_rack, const Where& a_w)
	{
		Tally t;
		if (a_rack < 0 || a_rack >= kRackMax) return t;
		std::vector<std::string> missing;
		for (const auto& s : Locate(Outfits.list[a_rack], a_w, a_rack, a_rack == WornRack())) {
			++t.total;
			if (t.names.size() < 12)
				t.names.emplace_back(PieceName(s.obj));
			else
				++t.more;
			switch (s.at) {
			case At::kOn:
				++t.on;
				break;
			case At::kPack:
				++t.pack;
				break;
			case At::kRack:
				++(s.rack == a_rack ? t.here : t.elsewhere);
				break;
			default:
				++t.gone;
				missing.emplace_back(PieceName(s.obj));
				break;
			}
		}
		t.missing = NameList(missing);
		return t;
	}

	inline bool UnlockNext()   // the config window's "+1"
	{
		if (static_cast<int>(ST.racksUnlocked) >= F.rackCount) return false;   // v0.4.2: as many as the loaded ESP has (30; 20 with an older ESP)
		++ST.racksUnlocked;
		SKSE::log::info("racks: {} unlocked", ST.racksUnlocked);
		return true;
	}

	// v0.4.5: the config window's "-1" (Kraous 2026-12-14). Only an EMPTY last rack goes: nothing can end up in a rack that is not
	// shown. Returns 0 = taken away, n > 0 = it still holds n pieces, -1 = not possible (the last one, the Hold is not loaded, or
	// - v0.5.1 - the rack has an outfit list: put the outfit away, empty the rack, "Forget this outfit").
	inline int LockLast()
	{
		const int open = RacksOpen();
		if (!F.ok || open <= kRackFloor) return -1;
		const int last = open - 1;
		if (last == Outfits.worn || (last < kRackMax && !Outfits.list[last].empty())) return -1;   // v0.5.1: a rack that has an outfit list stays (v0.5.0: the rack whose outfit is worn)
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
		for (int r = F.rackCount - 1; r >= static_cast<int>(ST.racksUnlocked); --r) {   // v0.5.1: the same for a rack that has an outfit list (v0.5.0: the rack of the worn outfit)
			if (r >= kRackMax || !F.rack[r] || Outfits.list[r].empty()) continue;
			SKSE::log::warn("racks: Armor Rack {} has an outfit list ({} pieces), but this save had only {} racks unlocked - racks 1 to {} are shown now", r + 1,
				Outfits.list[r].size(), ST.racksUnlocked, r + 1);
			ST.racksUnlocked = static_cast<std::uint32_t>(r + 1);
			break;
		}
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
