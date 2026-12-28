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
// Kraous Hold - the vaults: opening one in the game's own container menu, autosort (Unburden), search / take,
// "return everything", and the CSV manifest written with every save.
#pragma once

namespace KH::Vault
{
	// Opens a vault / rack in the normal container menu (SkyUI): the engine does the transfer there, the DLL is not involved.
	// The container is a persistent reference in the hidden cell, so this works from anywhere (the same call Papyrus' Activate makes).
	inline bool Open(RE::TESObjectREFR* a_container)
	{
		auto pc = RE::PlayerCharacter::GetSingleton();
		if (!pc || !IsHoldContainer(a_container)) return false;
		SKSE::log::info("open: {}", RefName(a_container));
		return a_container->ActivateRef(pc, 0, nullptr, 1, false);
	}

	inline bool OpenCategory(int a_cat) { return a_cat >= 0 && a_cat < kCatCount && Open(F.vault[a_cat]); }

	inline bool OpenRack(int a_rack)   // 0-based
	{
		return a_rack >= 0 && a_rack < RacksOpen() && Open(F.rack[a_rack]);
	}

	// ------------------------------------------------------------------ autosort ("Autosort now" / the urn's "Unburden")
	struct SortResult
	{
		int   items{ 0 };
		int   stacks{ 0 };
		Block block{ Block::kNone };
	};

	inline SortResult Autosort(KraousHoldAPI::Source a_source)
	{
		SortResult r;
		r.block = Blocked();
		if (r.block == Block::kNone && Craft::loan.active) r.block = Block::kLoan;   // borrowed materials must not be swept up
		if (r.block != Block::kNone) return r;
		auto pc = RE::PlayerCharacter::GetSingleton();
		const auto views = ViewAll(pc);
		// v0.4.5: keep groups - the group's count is shared by its kinds, the kinds written first are kept first
		std::unordered_map<RE::FormID, int> groupKeep;
		for (const auto& g : RL.keepGroups) {
			int left = g.count;
			for (const auto& m : g.forms) {
				if (!m.formID || groupKeep.contains(m.formID)) continue;
				int have = 0;
				for (const auto& v : views)
					if (v.obj && v.obj->GetFormID() == m.formID) have = v.total;
				const int keep = (std::min)(have, left);
				groupKeep[m.formID] = keep;
				left -= keep;
			}
		}
		// v0.6.0 (release 1.3): the Enchanted vault. While its tick is on and the ESP has the chest, the enchanted copies of a weapon or
		// armor item go there and its ordinary copies go where they always went; how many of each is KHSortRule.h. While it is off,
		// `split` is false for every item, every copy counts as ordinary, and each line below does what release 1.2 did.
		const bool splitOn = S.autosort[kEnchanted] && F.vault[kEnchanted];
		for (const auto& v : views) {
			const auto type = Categorize(v.obj);   // the item's kind: never Enchanted, Keepsakes or To Be Sold
			const bool split = splitOn && (v.obj->Is(RE::FormType::Weapon) || v.obj->Is(RE::FormType::Armor));
			const bool sortOrdinary = S.autosort[type] && F.vault[type];
			if (!split && !sortOrdinary) continue;
			if (ObjectDeny(v.obj) != Deny::kNone || v.AnyQuest()) continue;
			if (RL.IsException(type, v.obj)) continue;   // v0.6.0: an exception of its kind covers its enchanted copies too
			if (InAnyOutfit(v.obj)) continue;   // v0.5.1: an item that some Armor Rack's outfit list names stays with the player (every copy of it, enchanted or not); v0.5.0: the worn outfit's only
			// an exception of Enchanted: the enchanted copies stay with the player (they do not fall back to their kind's vault)
			const bool sortEnchanted = split && !RL.IsException(kEnchanted, v.obj);
			if (!sortOrdinary && !sortEnchanted) continue;
			// the copies: ordinary or enchanted, every one of them and the ones that may move
			const bool       itself = split && EnchantedItself(v.obj);   // every copy is enchanted (such copies carry no Sig::ench)
			SortRule::Counts have;
			for (const auto& i : v.insts) {
				const bool movable = !i.worn && !i.quest && !(i.fav && S.protectFavorites);
				if (split && (itself || i.sig.ench != 0)) {
					have.enchantedTotal += i.count;
					if (movable) have.enchantedMovable += i.count;
				} else if (movable) {
					have.ordinaryMovable += i.count;
				}
			}
			if (itself) {
				have.enchantedMovable += v.plain;
				have.enchantedTotal = v.total;
			} else {
				have.ordinaryMovable += v.plain;
			}
			have.ordinaryTotal = (std::max)(0, v.total - have.enchantedTotal);   // worn copies count as kept, as before
			// a keep group's number, else the item's own "keep on you" number: shared by all copies of the item. Else each kind keeps its category's number.
			std::optional<int> sharedKeep;
			if (const auto grouped = groupKeep.find(v.obj->GetFormID()); grouped != groupKeep.end())
				sharedKeep = grouped->second;
			else if (const int own = RL.KeepFor(v.obj, -1); own >= 0)
				sharedKeep = own;
			const auto want = SortRule::Split(have, sortOrdinary, sortEnchanted, sharedKeep, S.keep[type], S.keep[kEnchanted]);
			// Ordinary copies first, then the enchanted ones. Only counts are used from here on: after a move the pointers of `views`
			// are old, and MoveUnits looks everything up again. Each part that moved counts as one stack.
			bool       ok = true;
			const auto move = [&](RE::TESObjectREFR* a_to, int a_count, Copies a_which) {
				if (!ok || a_count <= 0 || !a_to) return;
				const auto m = MoveUnits(pc, a_to, v.obj, a_count, Pick{ false, !S.protectFavorites, a_which }, "autosort");
				if (m.count > 0) {
					r.items += m.count;
					++r.stacks;
				}
				ok = m.ok;
			};
			move(F.vault[type], want.ordinary, split ? Copies::kOrdinary : Copies::kAny);
			move(F.vault[kEnchanted], want.enchanted, itself ? Copies::kAny : Copies::kEnchanted);
			if (!ok) {
				r.block = Block::kHalted;
				break;
			}
		}
		SKSE::log::info("autosort: {} items in {} stacks", r.items, r.stacks);
		Emit(KraousHoldAPI::kUnburden, a_source, static_cast<std::uint32_t>(r.items), static_cast<std::uint32_t>(r.stacks));
		return r;
	}

	// ------------------------------------------------------------------ search (the dialogue's Search page, build step 2)
	struct Hit
	{
		RE::TESBoundObject* obj{ nullptr };
		std::string         name;
		int                 count{ 0 };
		int                 cat{ -1 };    // category vault, or -1
		int                 rack{ -1 };   // Armor Rack (0-based), or -1
	};

	inline std::vector<Hit> Find(std::string_view a_text, std::size_t a_max = 200)
	{
		std::vector<Hit> hits;
		if (!F.ok) return hits;
		const auto needle = Lower(a_text);
		auto scan = [&](RE::TESObjectREFR* a_ref, int a_cat, int a_rack) {
			for (const auto& v : ViewAll(a_ref)) {
				if (hits.size() >= a_max) return;
				const std::string name = NameOf(v.obj);
				if (!needle.empty() && Lower(name).find(needle) == std::string::npos) continue;
				hits.push_back(Hit{ v.obj, name, v.total, a_cat, a_rack });
			}
		};
		for (int c = 0; c < kCatCount; ++c) scan(F.vault[c], c, -1);
		for (int r = 0; r < RacksOpen(); ++r) scan(F.rack[r], -1, r);
		std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.name < b.name; });
		return hits;
	}

	// take a_count copies (or all, with a_count <= 0) of a search hit to the player
	inline int Take(const Hit& a_hit, int a_count)
	{
		if (Blocked() != Block::kNone) return 0;
		auto pc = RE::PlayerCharacter::GetSingleton();
		auto from = a_hit.cat >= 0 && a_hit.cat < kCatCount ? F.vault[a_hit.cat] : (a_hit.rack >= 0 && a_hit.rack < kRackMax ? F.rack[a_hit.rack] : nullptr);
		if (!from || !a_hit.obj) return 0;
		const int have = CountOf(from, a_hit.obj);
		const int want = a_count <= 0 ? have : (std::min)(a_count, have);
		return MoveUnits(from, pc, a_hit.obj, want, Pick{ true, true }, "take").count;
	}

	// ------------------------------------------------------------------ "Return everything to player" (for uninstalling)
	struct ReturnResult
	{
		int  items{ 0 };
		int  left{ 0 };   // quest copies and anything a failed check left behind
		bool ok{ true };
	};

	inline ReturnResult ReturnEverything()
	{
		ReturnResult r;
		auto pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !pc || RT.halted) {
			r.ok = false;
			return r;
		}
		auto drain = [&](RE::TESObjectREFR* a_from) {
			if (!a_from || !r.ok) return;
			for (const auto& v : ViewAll(a_from)) {
				const auto m = MoveUnits(a_from, pc, v.obj, v.total, Pick{ true, true }, "return everything");
				r.items += m.count;
				r.left += v.total - m.count;
				if (!m.ok) {
					r.ok = false;
					return;
				}
			}
		};
		for (auto* v : F.vault) drain(v);
		for (auto* k : F.rack) drain(k);
		if (r.ok) {   // v0.5.1: the racks are being given up - no rack keeps a list, and what is worn is simply the player's (v0.5.0: the worn outfit's list)
			int lists = 0;
			for (auto& list : Outfits.list) {
				if (!list.empty()) ++lists;
				list.clear();
			}
			if (lists > 0 || Outfits.worn >= 0)
				SKSE::log::info("return everything: {} outfit list{} cleared{} (a list only names pieces; every piece is with the player now)", lists, lists == 1 ? "" : "s",
					Outfits.worn >= 0 ? std::format(", the outfit of Armor Rack {} no longer counts as worn", Outfits.worn + 1) : std::string{});
			Outfits.worn = -1;
		}
		SKSE::log::info("return everything: {} items returned, {} left in the Hold{}", r.items, r.left, r.ok ? "" : " (stopped by a failed check)");
		return r;
	}

	// ------------------------------------------------------------------ CSV manifest (written with every save)
	// <Documents>\My Games\<Skyrim>\SKSE\KraousHold_vaults.csv, the three before it kept as _1 / _2 / _3 (newest first).
	// It is a record for the player, not something the DLL reads back: the items themselves live in the save.
	inline std::string Csv(std::string_view a)
	{
		std::string s = "\"";
		for (const char c : a) {
			if (c == '"') s += '"';
			if (c != '\r' && c != '\n') s += c;
		}
		return s + "\"";
	}

	inline void WriteManifest()
	{
		if (!F.ok) return;
		try {
			const auto dir = SKSE::log::log_directory();
			if (!dir) return;
			const auto      path = *dir / "KraousHold_vaults.csv";
			std::error_code ec;
			for (int i = 2; i >= 0; --i) {   // _2 -> _3, _1 -> _2, current -> _1
				const auto from = i == 0 ? path : *dir / std::format("KraousHold_vaults_{}.csv", i);
				const auto to = *dir / std::format("KraousHold_vaults_{}.csv", i + 1);
				if (std::filesystem::exists(from, ec)) std::filesystem::rename(from, to, ec);
			}
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			if (!out) return;
			std::size_t rows = 0;
			out << "vault,item,form,count,tempering,enchantment,custom name,soul\n";
			auto dump = [&](RE::TESObjectREFR* a_ref) {
				if (!a_ref) return;
				const auto where = RefName(a_ref);
				for (const auto& v : ViewAll(a_ref)) {
					auto row = [&](int n, const Sig& sig) {
						const auto ench = sig.ench ? RE::TESForm::LookupByID(sig.ench) : nullptr;
						out << Csv(where) << ',' << Csv(NameOf(v.obj)) << ',' << Csv(FormKey(v.obj)) << ',' << n << ','
							<< (sig.health != 1.0f ? std::format("{:.2f}", sig.health) : std::string{}) << ',' << Csv(ench ? NameOf(ench) : "") << ','
							<< Csv(sig.name) << ',' << (sig.soul ? std::to_string(sig.soul) : std::string{}) << '\n';
						++rows;
					};
					if (v.plain > 0) row(v.plain, Sig{});
					for (const auto& i : v.insts) row(i.count, i.sig);
				}
			};
			for (auto* v : F.vault) dump(v);
			for (auto* k : F.rack) dump(k);
			// v0.5.1: every rack's outfit list. These rows NAME pieces, they are not more items (count 0): a listed piece is on the
			// player, in the pack, or in a rack - where it has its own row above. (v0.5.0: the worn outfit's pieces, count 1.)
			for (int k = 0; k < kRackMax; ++k) {
				if (Outfits.list[k].empty()) continue;
				const auto where = std::format("Armor Rack {}: outfit list{}", k + 1, k == Outfits.worn ? " (worn now)" : "");
				for (const auto& p : Outfits.list[k]) {
					const auto obj = RE::TESForm::LookupByID(p.id);
					const auto ench = p.sig.ench ? RE::TESForm::LookupByID(p.sig.ench) : nullptr;
					out << Csv(where) << ',' << Csv(NameOf(obj)) << ',' << Csv(FormKey(obj)) << ",0,"
						<< (p.sig.health != 1.0f ? std::format("{:.2f}", p.sig.health) : std::string{}) << ',' << Csv(ench ? NameOf(ench) : "") << ','
						<< Csv(p.sig.name) << ',' << (p.sig.soul ? std::to_string(p.sig.soul) : std::string{}) << '\n';
					++rows;
				}
			}
			SKSE::log::info("manifest: {} rows written to {}", rows, path.string());
		} catch (const std::exception& e) {
			SKSE::log::error("manifest: not written ({})", e.what());
		}
	}
}
