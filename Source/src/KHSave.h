// SPDX-License-Identifier: GPL-3.0-or-later  (the DLL source from v0.4.0 on; the ESP, meshes, textures, the ledger text and the lore are not)
// Kraous Hold - co-save. It holds ONLY: the summon count, the rack unlock count, locks, the list of placed doorways and an
// open crafting-loan ledger. No item is ever stored here - items live in real containers in the save itself.
// Losing the co-save loses none of them.
//   'KHST' v1  State (16 bytes)
//   'KHLK' v1  u32 n, n x FormID                       locked items
//   'KHPL' v1  u32 n, n x { FormID, u32 kind }         placed strongboxes / urns
//   'KHLN' v1  u32 station, u32 n, n x { FormID, u32 vault, i32 count }   open crafting loan
//   'KHRN' v1  u32 n, n x { u32 rack (0-based), u32 length, bytes }       Armor Rack names given by the player (v0.4.1)
//   'KHRT' v1  Place::ReturnSpot (24 bytes)                                     where the player last stood outside the vault (v0.4.5)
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
		Vault::WriteManifest();   // the CSV record of every vault, with every save
	}

	inline void OnRevert(SKSE::SerializationInterface*)
	{
		const GateLock gate("the co-save (revert)");   // v0.4.5
		ST = State{};
		RT.halted = false;
		RT.haltWhy.clear();
		RT.ostimScene = false;
		Locked.clear();
		Place::placed.clear();
		Place::echoShaded = nullptr;
		Place::selfChecked = false;
		Place::echoExpect = 0;   // v0.4.0: the save being loaded decides the Echo's state
		Place::FadeStop();       // v0.4.3: so does it for a fade that was running (the loaded 3D is new and whole)
		Place::Lid::Forget();    // v0.4.4: and every loaded lid is shut
		Place::drops.clear();    // v0.4.1
		Place::Lid::seen.clear();          // v0.4.5: every doorway 3D is looked at again (lids at rest)
		Place::returnSpot = Place::ReturnSpot{};   // v0.4.5
		for (auto& n : RackNames) n.clear();
		Menu::Reset();
		detail::denyCache.clear();   // v0.4.7 (first review): FormIDs of things made in game differ between saves (KHItems.h ObjectDeny)
		Craft::loan = Craft::Loan{};   // the save being loaded decides where the items are; this session's ledger is void
	}

	inline void OnLoad(SKSE::SerializationInterface* a)
	{
		const GateLock gate("the co-save (load)");   // v0.4.5
		std::uint32_t type, version, length;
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
			} else {
				SKSE::log::warn("co-save: unknown record {:08X} v{} ({} bytes) skipped", type, version, length);
			}
		}
		SKSE::log::info("co-save: day {} summons {} racks {} locks {} placed {} loan lines {}", ST.summonDay, ST.summonsUsed, ST.racksUnlocked,
			Locked.size(), Place::placed.size(), Craft::loan.lines.size());
	}
}
