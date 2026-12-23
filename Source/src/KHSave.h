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
// Kraous Hold - co-save. It holds ONLY: the summon count, the rack unlock count, locks, the list of placed doorways, an
// open crafting-loan ledger and (v0.5.0 / v0.5.1) the Armor Racks' outfit lists, which only NAME pieces.
// No item is ever stored here - items live in real containers in the save itself.
// Losing the co-save loses none of them.
//   'KHST' v1  State (16 bytes)
//   'KHLK' v1  u32 n, n x FormID                       locked items
//   'KHPL' v1  u32 n, n x { FormID, u32 kind }         placed strongboxes / urns
//   'KHLN' v1  u32 station, u32 n, n x { FormID, u32 vault, i32 count }   open crafting loan
//   'KHRN' v1  u32 n, n x { u32 rack (0-based), u32 length, bytes }       Armor Rack names given by the player (v0.4.1)
//   'KHRT' v1  Place::ReturnSpot (24 bytes)                                     where the player last stood outside the vault (v0.4.5)
//   'KHOF' v1  u32 n, n x { u32 rack (0-based), u32 flags (1 = being worn), u32 pieces, pieces x { FormID item, f32 tempering,
//              FormID enchantment, i32 soul, u32 length, bytes (name) } }      the outfit being worn (v0.5.0; n is 1: one at a time)
//              Written only while an outfit is worn. A DLL from before v0.5.0 skips it: the pieces are then simply on the player.
//              v0.5.1: the same layout; it still carries the worn rack's list, which is ALSO in 'KHOL'. On load 'KHOL' wins and
//              this copy is used only when 'KHOL' has no list for that rack (a save made with the v0.5.0 test build).
//   'KHOL' v1  u32 n, n x { u32 rack (0-based), u32 flags (0, kept for later), u32 pieces, pieces x { as in 'KHOF' } }
//              every rack's outfit list (v0.5.1: shared pieces - a piece can be in several lists). Only racks that have a list.
//              A rack with no list here takes it from the armor in its container (KHRacks.h FillLists): 1.0 / 1.1 saves.
// Layouts are frozen once released: a change gets a new version number and the old one stays readable.
#pragma once

namespace KH::Save
{
	constexpr std::uint32_t kUniqueID = 'KRHD';
	constexpr std::uint32_t kState = 'KHST';
	constexpr std::uint32_t kLocks = 'KHLK';
	constexpr std::uint32_t kPlaced = 'KHPL';
	constexpr std::uint32_t kLoan = 'KHLN';
	constexpr std::uint32_t kRackNames = 'KHRN';
	constexpr std::uint32_t kReturn = 'KHRT';
	constexpr std::uint32_t kOutfit = 'KHOF';   // v0.5.0
	constexpr std::uint32_t kOutfitWorn = 1;    // 'KHOF' flags
	constexpr std::uint32_t kLists = 'KHOL';    // v0.5.1

	// one rack's outfit list, as 'KHOF' v1 and 'KHOL' v1 hold it
	inline void WriteOutfit(SKSE::SerializationInterface* a, std::uint32_t a_rack, std::uint32_t a_flags, const std::vector<OutfitPiece>& a_list)
	{
		const std::uint32_t pieces = static_cast<std::uint32_t>((std::min)(a_list.size(), kListMax));
		a->WriteRecordData(a_rack);
		a->WriteRecordData(a_flags);
		a->WriteRecordData(pieces);
		for (std::uint32_t k = 0; k < pieces; ++k) {
			const auto&         p = a_list[k];
			const std::int32_t  soul = p.sig.soul;
			const std::uint32_t len = static_cast<std::uint32_t>((std::min)(p.sig.name.size(), std::size_t{ 512 }));
			a->WriteRecordData(p.id);
			a->WriteRecordData(p.sig.health);
			a->WriteRecordData(p.sig.ench);
			a->WriteRecordData(soul);
			a->WriteRecordData(len);
			if (len) a->WriteRecordData(p.sig.name.data(), len);
		}
	}

	// false: the record ended early or holds a size that cannot be right - the caller stops reading that record.
	// A piece whose item is no longer in the load order is left out of the list (and said so).
	inline bool ReadOutfit(SKSE::SerializationInterface* a, std::uint32_t& a_rack, std::uint32_t& a_flags, std::vector<OutfitPiece>& a_list)
	{
		std::uint32_t pieces = 0;
		a_list.clear();
		if (!a->ReadRecordData(a_rack) || !a->ReadRecordData(a_flags) || !a->ReadRecordData(pieces) || pieces > kListMax) return false;
		for (std::uint32_t k = 0; k < pieces; ++k) {
			OutfitPiece   p;
			std::int32_t  soul = 0;
			std::uint32_t len = 0;
			if (!a->ReadRecordData(p.id) || !a->ReadRecordData(p.sig.health) || !a->ReadRecordData(p.sig.ench) || !a->ReadRecordData(soul) || !a->ReadRecordData(len) || len > 512)
				return false;
			p.sig.name.assign(len, '\0');
			if (len && a->ReadRecordData(p.sig.name.data(), len) != len) return false;
			p.sig.soul = soul;
			RE::FormID now = 0;
			if (!a->ResolveFormID(p.id, now)) {
				SKSE::log::warn("co-save: a piece of the outfit of Armor Rack {} ({:08X}) is no longer in the load order - it is left out of the list", a_rack + 1, p.id);
				continue;
			}
			p.id = now;
			if (p.sig.ench && a->ResolveFormID(p.sig.ench, now)) p.sig.ench = now;   // not found: kept as written; the piece is then known by its item while worn
			a_list.push_back(std::move(p));
		}
		return true;
	}

	inline void OnSave(SKSE::SerializationInterface* a)
	{
		const GateLock gate("the co-save (save)");   // v0.4.5: KHCore.h, Gate
		if (a->OpenRecord(kState, 1)) a->WriteRecordData(ST);
		if (a->OpenRecord(kLocks, 1)) {
			const auto n = static_cast<std::uint32_t>(Locked.size());
			a->WriteRecordData(n);
			for (const auto id : Locked) a->WriteRecordData(id);
		}
		if (a->OpenRecord(kPlaced, 1)) {
			const auto n = static_cast<std::uint32_t>(Place::placed.size());
			a->WriteRecordData(n);
			for (const auto& p : Place::placed) a->WriteRecordData(p);
		}
		if (!Craft::loan.lines.empty() && a->OpenRecord(kLoan, 1)) {
			const auto n = static_cast<std::uint32_t>(Craft::loan.lines.size());
			a->WriteRecordData(Craft::loan.station);
			a->WriteRecordData(n);
			for (const auto& l : Craft::loan.lines) a->WriteRecordData(l);
		}
		std::uint32_t named = 0;
		for (const auto& n : RackNames) named += n.empty() ? 0 : 1;
		if (named && a->OpenRecord(kRackNames, 1)) {
			a->WriteRecordData(named);
			for (std::uint32_t r = 0; r < kRackMax; ++r) {
				if (RackNames[r].empty()) continue;
				const auto len = static_cast<std::uint32_t>(RackNames[r].size());
				a->WriteRecordData(r);
				a->WriteRecordData(len);
				a->WriteRecordData(RackNames[r].data(), len);
			}
		}
		if ((Place::returnSpot.cell || Place::returnSpot.world) && a->OpenRecord(kReturn, 1)) a->WriteRecordData(Place::returnSpot);   // v0.4.5
		// v0.5.1: every rack's outfit list ('KHOL'), and which rack's outfit is being worn ('KHOF', the layout of v0.5.0)
		std::uint32_t lists = 0;
		for (const auto& list : Outfits.list)
			if (!list.empty()) ++lists;
		if (lists && a->OpenRecord(kLists, 1)) {
			a->WriteRecordData(lists);
			for (std::uint32_t r = 0; r < kRackMax; ++r)
				if (!Outfits.list[r].empty()) WriteOutfit(a, r, 0, Outfits.list[r]);
		}
		if (Outfits.worn >= 0 && Outfits.worn < kRackMax && !Outfits.list[Outfits.worn].empty() && a->OpenRecord(kOutfit, 1)) {
			const std::uint32_t racks = 1;
			a->WriteRecordData(racks);
			WriteOutfit(a, static_cast<std::uint32_t>(Outfits.worn), kOutfitWorn, Outfits.list[Outfits.worn]);
		}
		Vault::WriteManifest();   // the CSV record of every vault, with every save
	}

	inline void OnRevert(SKSE::SerializationInterface*)
	{
		const GateLock gate("the co-save (revert)");   // v0.4.5
		ST = State{};
		RT.halted = false;
		RT.haltWhy.clear();
		RT.ostimScene = false;
		RT.wardrobeKnown = false;   // v0.4.8: the loaded save's player is asked again
		Locked.clear();
		Place::placed.clear();
		Place::echoShaded = nullptr;
		Place::selfChecked = false;
		Place::echoExpect = 0;   // v0.4.0: the save being loaded decides the Echo's state
		Place::FadeStop();       // v0.4.3: so does it for a fade that was running (the loaded 3D is new and whole)
		Place::Lid::Forget();    // v0.4.4: and every loaded lid is shut
		Place::drops.clear();    // v0.4.1
		Place::strays = Place::StrayWatch{};   // v0.4.9: the loaded save is looked at afresh
		Place::ownRemoval.left.store(0);
		Place::Lid::seen.clear();          // v0.4.5: every doorway 3D is looked at again (lids at rest)
		Place::returnSpot = Place::ReturnSpot{};   // v0.4.5
		for (auto& n : RackNames) n.clear();
		Outfits = OutfitBook{};   // v0.5.0 / v0.5.1: the save being loaded says what the racks' lists are and which outfit is worn
		Menu::Reset();
		detail::denyCache.clear();   // v0.4.7 (first review): FormIDs of things made in game differ between saves (KHItems.h ObjectDeny)
		Craft::loan = Craft::Loan{};   // the save being loaded decides where the items are; this session's ledger is void
	}

	inline void OnLoad(SKSE::SerializationInterface* a)
	{
		const GateLock gate("the co-save (load)");   // v0.4.5
		std::uint32_t            type, version, length;
		int                      wornRack = -1;   // v0.5.1: from 'KHOF'; settled after the loop, when 'KHOL' has been read too (either may come first)
		std::vector<OutfitPiece> wornList;
		while (a->GetNextRecordInfo(type, version, length)) {
			if (type == kState && version == 1 && length >= sizeof(State)) {
				a->ReadRecordData(ST);
				ST.racksUnlocked = std::clamp<std::uint32_t>(ST.racksUnlocked, kRackFloor, kRackMax);   // v0.4.5: down to 1 ("-1 rack"); was kRackStart
			} else if (type == kLocks && version == 1) {
				std::uint32_t n = 0;
				a->ReadRecordData(n);
				for (std::uint32_t i = 0; i < n && i < 100000; ++i) {
					RE::FormID id = 0, now = 0;
					if (!a->ReadRecordData(id)) break;
					if (a->ResolveFormID(id, now)) Locked.insert(now);
				}
			} else if (type == kPlaced && version == 1) {
				std::uint32_t n = 0;
				a->ReadRecordData(n);
				for (std::uint32_t i = 0; i < n && i < 100000; ++i) {
					Place::Placed p;
					if (!a->ReadRecordData(p)) break;
					RE::FormID now = 0;
					if (a->ResolveFormID(p.id, now)) Place::placed.push_back(Place::Placed{ now, p.kind });
				}
			} else if (type == kLoan && version == 1) {
				std::uint32_t n = 0;
				a->ReadRecordData(Craft::loan.station);
				a->ReadRecordData(n);
				for (std::uint32_t i = 0; i < n && i < 100000; ++i) {
					Craft::Line l;
					if (!a->ReadRecordData(l)) break;
					RE::FormID now = 0;
					if (a->ResolveFormID(l.id, now)) {
						l.id = now;
						Craft::loan.lines.push_back(l);
					}
				}
			} else if (type == kRackNames && version == 1) {
				std::uint32_t n = 0;
				a->ReadRecordData(n);
				for (std::uint32_t i = 0; i < n && i < kRackMax; ++i) {
					std::uint32_t r = 0, len = 0;
					if (!a->ReadRecordData(r) || !a->ReadRecordData(len) || len > 256) break;
					std::string name(len, '\0');
					if (len && a->ReadRecordData(name.data(), len) != len) break;
					if (r < kRackMax) Racks::Rename(static_cast<int>(r), std::move(name));
				}
			} else if (type == kReturn && version == 1 && length >= sizeof(Place::ReturnSpot)) {   // v0.4.5
				Place::ReturnSpot s;
				if (a->ReadRecordData(s) == sizeof(s)) {
					RE::FormID now = 0;
					if (s.cell && !a->ResolveFormID(s.cell, now)) s = Place::ReturnSpot{};
					if (s.cell) s.cell = now;
					if (s.world && !a->ResolveFormID(s.world, now)) s = Place::ReturnSpot{};
					if (s.world) s.world = now;
					Place::returnSpot = s;
				}
			} else if (type == kLists && version == 1) {   // v0.5.1: every rack's outfit list
				std::uint32_t racks = 0;
				a->ReadRecordData(racks);
				for (std::uint32_t i = 0; i < racks && i < kRackMax; ++i) {
					std::uint32_t            rack = 0, flags = 0;
					std::vector<OutfitPiece> list;
					if (!ReadOutfit(a, rack, flags, list)) {
						SKSE::log::warn("co-save: the outfit lists could not be read in full ({} of {} read) - a rack left without a list takes it from the armor it holds", i, racks);
						break;
					}
					if (rack < kRackMax) Outfits.list[rack] = std::move(list);
				}
			} else if (type == kOutfit && version == 1) {   // v0.5.0: the outfit being worn (v0.5.1: its list is in 'KHOL' too, and that one wins)
				std::uint32_t racks = 0;
				a->ReadRecordData(racks);
				for (std::uint32_t i = 0; i < racks && i < kRackMax; ++i) {
					std::uint32_t            rack = 0, flags = 0;
					std::vector<OutfitPiece> list;
					if (!ReadOutfit(a, rack, flags, list)) {
						SKSE::log::warn("co-save: the record of the worn outfit could not be read in full - no outfit counts as worn (its pieces are on the player)");
						break;
					}
					if ((flags & kOutfitWorn) && rack < kRackMax && wornRack < 0) {
						wornRack = static_cast<int>(rack);
						wornList = std::move(list);
					}
				}
			} else {
				SKSE::log::warn("co-save: unknown record {:08X} v{} ({} bytes) skipped", type, version, length);
			}
		}
		if (wornRack >= 0) {   // v0.5.1: 'KHOF' says which rack's outfit is worn; the list itself is the rack's own ('KHOL')
			auto& list = Outfits.list[static_cast<std::size_t>(wornRack)];
			if (list.empty() && !wornList.empty()) {
				SKSE::log::info("co-save: Armor Rack {} had its worn outfit only in the v0.5.0 record - those {} pieces are its list now", wornRack + 1, wornList.size());
				list = std::move(wornList);
			}
			if (!list.empty()) Outfits.worn = wornRack;
		}
		std::size_t lists = 0, listed = 0;
		for (const auto& list : Outfits.list) {
			if (!list.empty()) ++lists;
			listed += list.size();
		}
		SKSE::log::info("co-save: day {} summons {} racks {} locks {} placed {} loan lines {} outfit lists {} ({} pieces named) worn outfit {}", ST.summonDay, ST.summonsUsed,
			ST.racksUnlocked, Locked.size(), Place::placed.size(), Craft::loan.lines.size(), lists, listed,
			Outfits.worn >= 0 ? std::format("rack {} ({} pieces)", Outfits.worn + 1, Outfits.list[static_cast<std::size_t>(Outfits.worn)].size()) : std::string("none"));   // v0.5.0, v0.5.1
	}
}
