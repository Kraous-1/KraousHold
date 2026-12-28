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
// Kraous Hold - doorways in the world: level placement, the Echo of the Hold (summon + daily count), the strongbox and
// the urn (drop to place, pack up), and what happens when a doorway is activated.
// Doorways are ACTIVATORS: they can never hold an item. They only open the Hold.
#pragma once

namespace KH::Place
{
	using Kind = KraousHoldAPI::Source;   // kEcho / kStrongbox / kUrn

	struct Footprint
	{
		float halfX;   // half width (left-right)
		float halfY;   // half depth (front-back)
	};
	// half sizes from the meshes' bounds (v0.4.1: Kraous Hold's own meshes v4g, 2026-12-13: Echo 81.8 x 58.4, strongbox 51.4 x 39.3,
	// urn 35.6 x 35.6; up to v0.4.0 the vanilla stand-ins' sizes were still here: 136 x 48, 28 x 18, 96 x 96)
	inline Footprint FootprintOf(Kind k)
	{
		switch (k) {
		case Kind::kEcho:
			return { 41.0f, 29.0f };
		case Kind::kStrongbox:
			return { 26.0f, 20.0f };
		case Kind::kUrn:
			return { 18.0f, 18.0f };
		default:
			return { 30.0f, 30.0f };
		}
	}
	inline float     FacingOf(Kind k) { return (k == Kind::kEcho ? S.faceEchoDeg : k == Kind::kStrongbox ? S.faceStrongboxDeg : S.faceUrnDeg) * 0.01745329252f; }

	// ------------------------------------------------------------------ ray casts (Havok, static world only)
	inline bool Ray(RE::TESObjectCELL* a_cell, RE::PlayerCharacter* a_pc, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, float& a_fraction)
	{
		auto world = a_cell ? a_cell->GetbhkWorld() : nullptr;
		if (!world) return false;
		const float     scale = RE::bhkWorld::GetWorldScale();
		RE::bhkPickData pick;
		pick.rayInput.from = RE::hkVector4(a_from.x * scale, a_from.y * scale, a_from.z * scale, 0.0f);
		pick.rayInput.to = RE::hkVector4(a_to.x * scale, a_to.y * scale, a_to.z * scale, 0.0f);
		pick.rayInput.enableShapeCollectionFilter = false;
		RE::CFilter own;
		a_pc->GetCollisionFilterInfo(own);   // the player's collision group, so the ray ignores the player
		pick.rayInput.filterInfo.filter = (own.filter & 0xFFFF0000) | static_cast<std::uint32_t>(RE::COL_LAYER::kLOS);
		{
			RE::BSReadLockGuard lock(world->worldLock);
			world->PickObject(pick);
		}
		if (!pick.rayOutput.HasHit()) return false;
		a_fraction = pick.rayOutput.hitFraction;
		return true;
	}

	struct Spot
	{
		RE::NiPoint3 pos;
		float        heading{ 0.0f };
		bool         level{ false };   // false = the fallback at the player's feet
	};

	// Master doc "Placing level": pitch and roll always 0, heading from the player. Height from downward rays at the centre
	// and the four corners; sits at the centre hit, sinking a little on slopes so no corner floats. Slope over the limit,
	// water, or any ray missing -> at the player's feet.
	inline Spot Find(RE::PlayerCharacter* a_pc, Kind a_kind)
	{
		Spot spot;
		const auto  p = a_pc->GetPosition();
		const float h = a_pc->GetAngleZ();
		spot.pos = p;
		spot.heading = h;
		auto cell = a_pc->GetParentCell();
		if (!cell) return spot;

		const RE::NiPoint3 fwd{ std::sin(h), std::cos(h), 0.0f };
		const RE::NiPoint3 right{ std::cos(h), -std::sin(h), 0.0f };
		const auto         fp = FootprintOf(a_kind);

		// is the way to the spot clear? (a wall, a counter) - if not, come closer
		float              dist = S.placeDistance;
		const RE::NiPoint3 chest{ p.x, p.y, p.z + 70.0f };
		float              f = 1.0f;
		if (Ray(cell, a_pc, chest, chest + fwd * (dist + fp.halfY), f)) dist = (dist + fp.halfY) * f - fp.halfY - 12.0f;
		if (dist < 45.0f) {
			SKSE::log::info("place: no room in front of the player - at the feet");
			return spot;
		}

		const RE::NiPoint3 c = p + fwd * dist;
		const float        top = p.z + 110.0f, bottom = p.z - 260.0f;
		auto down = [&](const RE::NiPoint3& at, float& z) {
			float fr = 1.0f;
			if (!Ray(cell, a_pc, RE::NiPoint3{ at.x, at.y, top }, RE::NiPoint3{ at.x, at.y, bottom }, fr)) return false;
			z = top + (bottom - top) * fr;
			return true;
		};
		float              zc = 0.0f;
		std::array<float, 4> zk{};
		const RE::NiPoint3 corner[4] = { c + right * fp.halfX + fwd * fp.halfY, c + right * fp.halfX - fwd * fp.halfY,
			c - right * fp.halfX + fwd * fp.halfY, c - right * fp.halfX - fwd * fp.halfY };
		if (!down(c, zc)) {
			SKSE::log::info("place: no ground under the spot - at the feet");
			return spot;
		}
		if (std::abs(zc - p.z) > 90.0f) {   // a ledge above or a drop below: out of reach
			SKSE::log::info("place: the ground there is {:.0f} units away in height - at the feet", zc - p.z);
			return spot;
		}
		float lowest = zc, worst = 0.0f;
		for (int i = 0; i < 4; ++i) {
			if (!down(corner[i], zk[i])) {
				SKSE::log::info("place: no ground under a corner - at the feet");
				return spot;
			}
			lowest = (std::min)(lowest, zk[i]);
			worst = (std::max)(worst, std::abs(zk[i] - zc));
		}
		const float slope = std::atan2(worst, std::sqrt(fp.halfX * fp.halfX + fp.halfY * fp.halfY)) * 57.29577951f;
		if (slope > S.placeMaxSlopeDeg) {
			SKSE::log::info("place: slope {:.0f} degrees - at the feet", slope);
			return spot;
		}
		float water = 0.0f;
		if (cell->GetWaterHeight(RE::NiPoint3{ c.x, c.y, zc }, water) && water > zc + 4.0f) {
			SKSE::log::info("place: the spot is under water - at the feet");
			return spot;
		}
		spot.pos = RE::NiPoint3{ c.x, c.y, (std::max)(lowest, zc - S.placeMaxSink) };
		spot.level = true;
		return spot;
	}

	// the engine's "move this reference there" (what Papyrus MoveTo / SetPosition end in). IDs from CommonLibSSE-NG's own
	// TESObjectREFR::MoveTo_Impl (SE 56227 / AE 56626), which is private there (still private in the GPL library, release 20.1.0;
	// AE 56626 exists in the 1.6.1170, 1.6.1179 and 1.7.104 address files: tools\gpl_port\results\ids17_out.txt).
	inline void MoveRef(RE::TESObjectREFR* a_ref, RE::TESObjectCELL* a_cell, RE::TESWorldSpace* a_world, const RE::NiPoint3& a_pos, const RE::NiPoint3& a_rot)
	{
		using func_t = void (*)(RE::TESObjectREFR*, const RE::ObjectRefHandle&, RE::TESObjectCELL*, RE::TESWorldSpace*, const RE::NiPoint3&, const RE::NiPoint3&);
		static REL::Relocation<func_t> func{ RELOCATION_ID(56227, 56626) };
		func(a_ref, RE::ObjectRefHandle(), a_cell, a_world, a_pos, a_rot);
	}

	// ------------------------------------------------------------------ sounds (v0.4.1: the Echo appears / fades)
	// Vanilla sound descriptors, found by the EditorID in settings.json ("" = no sound). The defaults also have their Skyrim.esm
	// FormIDs, in case the game does not keep sound EditorIDs. Built and played the way Lightbringer plays her voice
	// (BSAudioManager::GetSoundHandle, BSSoundHandle::Play): engine functions by Address Library ID, no table positions.
	inline RE::BGSSoundDescriptorForm* SoundOf(const std::string& a_editorID, const char* a_defaultName, RE::FormID a_defaultID)
	{
		if (a_editorID.empty()) return nullptr;
		RE::BGSSoundDescriptorForm* snd = nullptr;
		if (const auto f = RE::TESForm::LookupByEditorID(a_editorID)) snd = f->As<RE::BGSSoundDescriptorForm>();
		if (!snd && a_editorID == a_defaultName) {
			const auto dh = RE::TESDataHandler::GetSingleton();
			const auto f = dh ? dh->LookupForm(a_defaultID, "Skyrim.esm"sv) : nullptr;
			if (f) snd = f->As<RE::BGSSoundDescriptorForm>();
		}
		if (!snd) {
			static std::unordered_set<std::string> told;
			if (told.insert(a_editorID).second) SKSE::log::warn("sound: no sound descriptor is called '{}' (settings.json, \"sounds\") - that sound is skipped", a_editorID);
		}
		return snd;
	}

	// The sound is placed at a_pos and follows the player's own 3D, as Lightbringer's lines do (a doorway that has just been
	// enabled has no 3D yet, and one that is being dismissed is about to lose it; both stand a few steps from the player).
	inline void PlayEchoSound(const char* a_what, const std::string& a_editorID, const char* a_defaultName, RE::FormID a_defaultID, const RE::NiPoint3& a_pos)
	{
		if (!S.sounds || a_editorID.empty()) return;
		const auto am = RE::BSAudioManager::GetSingleton();
		const auto pc = RE::PlayerCharacter::GetSingleton();
		const auto snd = SoundOf(a_editorID, a_defaultName, a_defaultID);
		if (!am || !pc || !snd) return;
		RE::BSSoundHandle h;
		if (!am->GetSoundHandle(h, static_cast<RE::BSISoundDescriptor*>(snd))) {
			SKSE::log::warn("sound: the game did not build '{}' ({})", a_editorID, a_what);
			return;
		}
		h.SetPosition(a_pos);
		if (const auto root = pc->Get3D()) h.SetObjectToFollow(root);
		h.SetVolume(S.soundVolume);
		const bool playing = h.Play();
		h.SetVolume(S.soundVolume);   // again once it plays (Lightbringer v0.8: set before Play alone, the volume did not take)
		SKSE::log::debug("sound: {} '{}' [{:08X}] {}", a_what, a_editorID, snd->GetFormID(), playing ? "played" : "did NOT start");
	}

	// ------------------------------------------------------------------ the lid (v0.4.1)
	// The Echo's and the strongbox's meshes (v4+) carry three sequences: "Idle" (shut; first, so the game holds the lid shut when
	// the mesh loads), "Open" and "Close" (with the vanilla chest sounds as text keys). The DLL plays Open when the Hold's menu
	// opens at that doorway and Close when it is done, with the engine function vanilla doors and chests use
	// (TESObjectREFR::PlayAnimation, Address Library 14189 / 14297).
	// No virtual call is added: the controller manager is recognised by the ADDRESS of its function table, and the sequences are
	// read from it by name. The urn has no lid: nothing is found, nothing happens.
	namespace Lid
	{
		inline RE::NiControllerManager* ManagerOf(RE::TESObjectREFR* a_ref)
		{
			const auto node = a_ref && !a_ref->IsDisabled() && !a_ref->IsDeleted() && a_ref->Is3DLoaded() ? a_ref->Get3D() : nullptr;
			if (!node) return nullptr;
			static const std::uintptr_t table = RE::VTABLE_NiControllerManager[0].address();
			for (auto c = node->GetControllers(); c; c = c->GetNext()) {
				std::uintptr_t own = 0;
				std::memcpy(&own, static_cast<const void*>(c), sizeof(own));   // the object's own table address, read as data
				if (own == table) return static_cast<RE::NiControllerManager*>(c);
			}
			return nullptr;
		}

		// v0.4.4: the lid this DLL opened and has not shut since: the reference and the very 3D it was opened on. Needed because a
		// sequence that has played to its end reads "off" again (log of v0.4.3: 3 s after a Close all three read off), so once the
		// lid opens in a running game (v0.4.4) "open off" no longer means "shut". A reloaded 3D is a new address: its lid is shut.
		inline RE::FormID  heldRef{ 0 };
		inline const void* heldNode{ nullptr };   // only compared, never used
		inline void        Forget()
		{
			heldRef = 0;
			heldNode = nullptr;
		}

		// true = the sequence was started. Closing only ever follows an open lid (else the lid would jump open first).
		// a_seconds (v0.4.4): set to the length of the opening sequence when it was started just now (else left alone).
		// v0.4.2 (Kraous's test of v0.4.1, 2026-12-14: "not opening consistently, getting stuck while opening, bouncing"): the log
		// showed the lid open at moments when this DLL had not opened it. Up to meshes v4g the sequences were called "Open" and
		// "Close", and the GAME plays sequences of those names by itself when an activator is activated; two drivers, one lid.
		// Meshes v4h call them "KHOpen" / "KHClose", which the game does not look for. The old names are still accepted (an old
		// mesh keeps working, with that fault, and the log says so). Every call writes what the three sequences were doing.
		inline bool Play(RE::TESObjectREFR* a_ref, bool a_open, float* a_seconds = nullptr)
		{
			if (!S.lidAnimation || !F.ok || !a_ref) return false;
			const auto mgr = ManagerOf(a_ref);
			if (!mgr) return false;
			const void* node = a_ref->Get3D();   // ManagerOf has just found it loaded
			const bool  held = heldRef == a_ref->GetFormID() && heldNode == node;   // v0.4.4: this DLL opened this very 3D's lid
			auto       open = mgr->GetSequenceByName("KHOpen"sv);
			auto       shut = mgr->GetSequenceByName("KHClose"sv);
			const bool own = open && shut;
			if (!own) {
				open = mgr->GetSequenceByName("Open"sv);
				shut = mgr->GetSequenceByName("Close"sv);
			}
			const auto idle = mgr->GetSequenceByName("Idle"sv);
			if (!open || !shut) return false;
			if (!own) {
				static bool told = false;
				if (!told) {
					told = true;
					SKSE::log::warn("lid: this mesh has the old sequence names (meshes before v4h): the game moves this lid too, so it may stick or bounce");
				}
			}
			const auto word = [](RE::NiControllerSequence* a_seq) { return !a_seq ? "none" : a_seq->Inactive() ? "off" : "on"; };
			const auto states = [&]() { return std::format("Idle {}, open {}, close {}", word(idle), word(open), word(shut)); };
			const auto before = states();
			const char* what = a_open ? "Open" : "Close";
			RE::NiControllerSequence* to = a_open ? open : shut;
			RE::NiControllerSequence* from = nullptr;
			if (a_open) {
				if (!open->Inactive() || held) {   // already open (or opening); v0.4.4: or opened by us and played to its end
					SKSE::log::debug("lid: {} on {:08X}: nothing to do, it is open ({}{})", what, a_ref->GetFormID(), before, held ? "; held open" : "");
					return false;
				}
				from = shut->Inactive() ? (idle ? idle : shut) : shut;
			} else {
				const bool shutting = !shut->Inactive();
				if ((open->Inactive() && !held) || shutting) {    // not open (v0.4.4: and not held open by us), or shutting already
					SKSE::log::debug("lid: {} on {:08X}: nothing to do, it is {} ({})", what, a_ref->GetFormID(), shutting ? "shutting" : "shut", before);
					if (held) Forget();
					return false;
				}
				from = open;
			}
			a_ref->PlayAnimation(mgr, to, from);
			if (a_open) {   // v0.4.4
				heldRef = a_ref->GetFormID();
				heldNode = node;
				const float len = to->endKeyTime - to->beginKeyTime;
				if (a_seconds) *a_seconds = len > 0.05f && len < 3.0f ? len : 0.6f;
			} else {
				Forget();
			}
			SKSE::log::debug("lid: {} on {:08X} (from {}; before: {}; now: {})", what, a_ref->GetFormID(), from == idle ? "Idle" : from == open ? "open" : "close", before,
				states());
			return true;
		}

		// v0.4.5: after a load a lid could stand open (Kraous 2026-12-14: quicksave with the lid open). Every doorway 3D is put to the
		// mesh's own start the first time it is seen, once per 3D: the silent "Idle" sequence holds the lid shut. A fresh 3D plays
		// Idle by itself (nothing to do); a lid this DLL holds open for a menu is left alone.
		inline std::unordered_map<RE::FormID, const void*> seen;   // reference -> the 3D that was looked at (only compared)
		inline void Rest(RE::TESObjectREFR* a_ref)
		{
			if (!S.lidAnimation || !F.ok || !a_ref || a_ref->IsDisabled() || a_ref->IsDeleted() || !a_ref->Is3DLoaded()) return;
			const void* node = a_ref->Get3D();
			if (!node) return;
			auto& last = seen[a_ref->GetFormID()];
			if (last == node) return;
			last = node;
			if (heldRef == a_ref->GetFormID() && heldNode == node) return;
			const auto mgr = ManagerOf(a_ref);
			if (!mgr) return;
			const auto idle = mgr->GetSequenceByName("Idle"sv);
			auto       open = mgr->GetSequenceByName("KHOpen"sv);
			if (!open) open = mgr->GetSequenceByName("Open"sv);
			auto       shut = mgr->GetSequenceByName("KHClose"sv);
			if (!shut) shut = mgr->GetSequenceByName("Close"sv);
			if (!idle || !open || !shut) return;   // no lid (the urn)
			if (!idle->Inactive() || !open->Inactive() || !shut->Inactive()) return;   // at its start, or moving right now
			a_ref->PlayAnimation(mgr, idle, open);
			SKSE::log::debug("lid: {:08X} put to rest (Idle) on a 3D seen for the first time", a_ref->GetFormID());
		}
	}

	// ------------------------------------------------------------------ the Echo of the Hold (Call the Hold)
	inline const RE::NiAVObject* echoShaded{ nullptr };   // the 3D the ghost shader was last put on

	inline int Today()   // game day number; changes at 00:00
	{
		const auto cal = RE::Calendar::GetSingleton();
		if (!cal) return 0;
		return static_cast<int>(std::lround(cal->GetDaysPassed() - cal->GetHour() / 24.0f));
	}

	inline int SummonsLeft()
	{
		const int used = ST.summonDay == Today() ? static_cast<int>(ST.summonsUsed) : 0;
		return (std::max)(0, S.SummonLimit() - used);
	}

	inline bool EchoIsOut() { return F.echo && !F.echo->IsDisabled(); }

	// v0.4.0 read-back of Disable() / Enable(): a second later (Tick) the Echo must read as disabled / enabled.
	inline int               echoExpect{ 0 };   // 0 = nothing to check, 1 = must be disabled, 2 = must be enabled
	inline Clock::time_point echoExpectAt{};
	inline void ExpectEcho(int a_what)
	{
		echoExpect = a_what;
		echoExpectAt = Clock::now() + 1s;
	}

	// ------------------------------------------------------------------ the Echo fades in and out (v0.4.3, Kraous 2026-12-14)
	// "when you call it now, it is abruptly there, can it fade in and out". Read from the game file (GOG 1.6.1179, 2026-12-14;
	// the notes and the small disassembly tools are in tools\code_batch_v043\fade_research\):
	//  - Papyrus Enable(abFadeIn = true) does nothing for a chest that this DLL's Enable() does not already do. A 3D that is new
	//    and near is switched to fully visible the first time it is drawn, by the fade node's own step (Address Library AE 105486).
	//    Disable(abFadeOut = true) works through Papyrus' own wait queue. Neither can be borrowed without private engine functions.
	//  - What every Skyrim has is the alpha channel of a reference's 3D, the one Actor.SetAlpha writes: NiAVObject::fadeAmount.
	//    1 = rest. A value of 2 + a means "be at alpha a NOW" (SetAlpha(a, abFade = false) adds the same 2 and the fade node's
	//    step takes it off again); at alpha 0 the node is not drawn.
	// So the DLL moves the alpha itself: it writes ONE float on the Echo's root node, at most once per frame, for the length of
	// the fade (settings.json "fade"), then writes 1 again. No engine function is called for it, no hook is set, no pointer is
	// kept (the node is asked for on every step). Before the first write the node is checked: its function table must be the
	// fade node's (read as data, no virtual call) and its value must read 1. If a check fails, or the 3D was already drawn,
	// the Echo appears / vanishes at once exactly as it did up to v0.4.2, and the log says why.
	// Fading in: the 3D of an enabled reference arrives a little later (the game loads it in the background). A small pump
	// thread asks the main thread every few ms until it is there; in that moment the alpha is set to 0 and the fade begins.
	// The log line "fade: the Echo's 3D is here" tells whether that was before its first drawn frame.
	// Fading out: sound and corner message come at once, the alpha goes to 0, THEN the Echo is disabled.
	struct EchoFade
	{
		int               mode{ 0 };            // 0 = none, 1 = in, 2 = out
		float             a{ 1.0f };            // the alpha written last
		float             from{ 1.0f };         // fade out: the alpha it started from
		const void*       seen{ nullptr };      // the 3D the alpha is being written on (only compared, never used)
		Clock::time_point t0{};                 // start of the run (fade in: the moment the 3D was seen)
		Clock::time_point armedAt{};            // fade in: the moment of Enable()
		Clock::time_point settleAt{};           // fade in: when the last write (1 = rest) is due
		bool              settling{ false };
	};
	inline EchoFade                echoFade;
	inline std::atomic<bool>       fadeBusy{ false };     // the pump works while this is set
	inline std::atomic<bool>       fadeQueued{ false };   // one step is waiting for the main thread
	inline std::mutex              fadeMutex;
	inline std::condition_variable fadeWake;
	inline void                    FadeStep();

	// Called when a fade starts. The thread is made once and sleeps between fades. At most one step waits in SKSE's task queue
	// (if the game does not run tasks for a while, nothing piles up).
	inline void FadePump()
	{
		{
			const std::lock_guard lock(fadeMutex);
			fadeBusy = true;
		}
		static std::once_flag once;
		std::call_once(once, []() {
			std::thread([]() {
				for (;;) {
					{
						std::unique_lock lock(fadeMutex);
						fadeWake.wait(lock, []() { return fadeBusy.load(); });
					}
					if (!fadeQueued.exchange(true)) TaskThatCanWait([]() { FadeStep(); }, &fadeQueued);   // v0.4.7 (KHCore.h)
					std::this_thread::sleep_for(4ms);
				}
			}).detach();
		});
		fadeWake.notify_one();
	}

	inline void FadeStop()   // no write: the 3D is gone, about to go, or at rest
	{
		echoFade = EchoFade{};
		fadeBusy = false;
	}

	inline RE::NiAVObject* EchoNode()
	{
		return F.echo && !F.echo->IsDisabled() && !F.echo->IsDeleted() && F.echo->Is3DLoaded() ? F.echo->Get3D() : nullptr;
	}

	inline bool IsFadeNode(const RE::NiAVObject* a_node)   // by the ADDRESS of its function table (as Lid::ManagerOf does)
	{
		static const std::uintptr_t table = RE::VTABLE_BSFadeNode[0].address();
		std::uintptr_t              own = 0;
		std::memcpy(&own, static_cast<const void*>(a_node), sizeof(own));
		return own == table;
	}

	inline void FadeWrite(RE::NiAVObject* a_node, float a_alpha) { a_node->GetFadeAmount() = 2.0f + std::clamp(a_alpha, 0.0f, 1.0f); }
	inline void FadeRest(RE::NiAVObject* a_node) { a_node->GetFadeAmount() = 1.0f; }

	inline void FadeInArm()   // right after Enable()
	{
		FadeStop();
		if (!S.fade) return;
		echoFade.mode = 1;
		echoFade.a = 0.0f;
		echoFade.armedAt = Clock::now();
		FadePump();
	}

	inline void FinishDismiss()   // the Echo goes (what DismissEcho did up to v0.4.2, from Disable() on)
	{
		FadeStop();
		if (!F.echo) return;
		if (!F.echo->IsDisabled()) F.echo->Disable();
		if (Lid::heldRef == F.echo->GetFormID()) Lid::Forget();   // v0.4.4: its next 3D loads shut
		ExpectEcho(1);
		echoShaded = nullptr;
		SKSE::log::info("echo: dismissed");
		Emit(KraousHoldAPI::kDismiss, Kind::kEcho, 0, 0, F.echo->GetFormID());
	}

	inline void FadeStep()   // main thread, about once per frame while a fade runs
	{
		auto& f = echoFade;
		if (f.mode == 0 || !F.ok || !F.echo) {
			FadeStop();
			return;
		}
		const auto now = Clock::now();
		const auto node = EchoNode();
		if (f.mode == 2) {
			if (!node || node != f.seen) {   // its 3D went (the cell unloaded, or something else disabled it): it is gone
				FinishDismiss();
				return;
			}
			const float t = std::chrono::duration<float>(now - f.t0).count() / (std::max)(0.05f, S.fadeOutSeconds * f.from);
			if (t >= 1.0f) {
				FadeWrite(node, 0.0f);
				FinishDismiss();
				return;
			}
			f.a = f.from * (1.0f - t);
			FadeWrite(node, f.a);
			return;
		}
		// fading in
		if (F.echo->IsDisabled() || F.echo->IsDeleted()) {
			FadeStop();
			return;
		}
		if (!node) {
			if (f.seen) {   // the 3D it was fading went (the cell unloaded): its next 3D is whole
				FadeStop();
			} else if (now - f.armedAt > 10s) {
				SKSE::log::debug("fade: no 3D within 10 s of Enable() - no fade in");
				FadeStop();
			}
			return;
		}
		if (!f.seen) {   // the 3D is here: this is the moment
			const bool  fadeNode = IsFadeNode(node);
			const float rest = node->GetFadeAmount();
			const float drawn = fadeNode ? static_cast<RE::BSFadeNode*>(node)->GetRuntimeData().currentFade : -1.0f;
			const auto  ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - f.armedAt).count();
			if (!fadeNode || rest != 1.0f || drawn > 0.0f) {
				SKSE::log::warn("fade: no fade in - the Echo's 3D is here {} ms after Enable(), but {} (fade value {:.2f}, currentFade {:.2f})", ms,
					!fadeNode ? "its root is not a fade node" : rest != 1.0f ? "its fade value does not read 1" : "it was drawn before the fade could begin", rest, drawn);
				FadeStop();
				return;
			}
			SKSE::log::debug("fade: the Echo's 3D is here {} ms after Enable(), not drawn yet (currentFade {:.2f}); in over {:.2f} s", ms, drawn, S.fadeInSeconds);
			f.seen = node;
			f.t0 = now;
			f.a = 0.0f;
			FadeWrite(node, 0.0f);
			return;
		}
		if (node != f.seen) {   // another 3D (it was reloaded): leave that one alone
			FadeStop();
			return;
		}
		if (f.settling) {   // alpha 1 has been written as "now" for a moment; the resting value ends the fade
			FadeWrite(node, 1.0f);
			if (now >= f.settleAt) {
				FadeRest(node);
				SKSE::log::debug("fade: in, done");
				FadeStop();
			}
			return;
		}
		const float t = std::chrono::duration<float>(now - f.t0).count() / (std::max)(0.05f, S.fadeInSeconds);
		if (t >= 1.0f) {
			f.a = 1.0f;
			f.settling = true;
			f.settleAt = now + 150ms;
		} else {
			f.a = t;
		}
		FadeWrite(node, f.a);
	}

	inline void DismissEcho()
	{
		if (!F.echo) return;
		if (echoFade.mode == 2) return;   // v0.4.3: it is already leaving
		PlayEchoSound("the Echo fades", S.soundFade, kSoundFadeDefault, kSoundFadeID, F.echo->GetPosition());   // v0.4.1
		Notify("The Echo of the Hold fades.");
		// v0.4.3: the alpha goes to 0 first (FadeStep), then FinishDismiss() disables it
		const auto node = S.fade ? EchoNode() : nullptr;
		const bool mine = node && echoFade.mode == 1 && echoFade.seen == node;   // it was still fading in: go on from that alpha
		if (node && IsFadeNode(node) && (mine || node->GetFadeAmount() == 1.0f)) {
			const float from = mine ? (std::max)(echoFade.a, 0.01f) : 1.0f;
			echoFade = EchoFade{};
			echoFade.mode = 2;
			echoFade.a = echoFade.from = from;
			echoFade.seen = node;
			echoFade.t0 = Clock::now();
			SKSE::log::debug("fade: out, from alpha {:.2f} over {:.2f} s", from, S.fadeOutSeconds * from);
			FadePump();
			return;
		}
		if (S.fade)
			SKSE::log::debug("fade: no fade out ({})", !node ? "the Echo has no 3D here" : !IsFadeNode(node) ? "its root is not a fade node" : "its fade value does not read 1");
		FinishDismiss();
	}

	// the power was cast: the Echo appears, or vanishes if it already stands near the player
	inline void OnPowerCast()
	{
		auto pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !pc) return;
		if (!pc->GetParentCell() || !pc->loadedData || !pc->loadedData->data3D) {   // v0.4.7 (review D3): cast in the last frame before a load door
			SKSE::log::info("echo: the power was cast while the player was between places - nothing done, no summon used");
			return;
		}
		if (echoFade.mode == 2) FinishDismiss();   // v0.4.3: it was still fading out; that ends now, and this cast is a new summon
		const bool out = EchoIsOut();
		const bool nearby = out && F.echo->Is3DLoaded() && F.echo->GetPosition().GetDistance(pc->GetPosition()) < 2000.0f;
		if (nearby) {   // "Cast again: it vanishes." Dismissing does not give a summon back.
			DismissEcho();
			return;
		}
		if (const auto b = Blocked(); b != Block::kNone) {
			Notify(BlockText(b));   // Blocked() has written the reason to the log
			return;
		}
		const int today = Today();
		if (ST.summonDay != today) {
			ST.summonDay = today;
			ST.summonsUsed = 0;
		}
		const int limit = S.SummonLimit();
		if (static_cast<int>(ST.summonsUsed) >= limit) {
			Notify(std::format("The hymn is spent for today ({} of {}). The Hold answers again after midnight.", ST.summonsUsed, limit));
			SKSE::log::info("echo: refused, {} of {} summons used today", ST.summonsUsed, limit);
			return;
		}
		const auto         spot = Find(pc, Kind::kEcho);
		const RE::NiPoint3 rot{ 0.0f, 0.0f, spot.heading + FacingOf(Kind::kEcho) };
		FadeStop();                   // v0.4.3: whatever fade ran belongs to the 3D that is about to go
		if (out) F.echo->Disable();   // it was left somewhere else: it comes here (this is a new summon)
		MoveRef(F.echo, pc->GetParentCell(), pc->GetWorldspace(), spot.pos, rot);
		F.echo->Enable(false);
		FadeInArm();   // v0.4.3: its 3D comes in at alpha 0 and fades in (settings.json "fade")
		ExpectEcho(2);
		Engine::Soft("the Echo stands where it was sent (MoveTo)", F.echo->GetPosition().GetDistance(spot.pos) < 1.0f, true);   // v0.4.0
		echoShaded = nullptr;
		PlayEchoSound("the Echo appears", S.soundAppear, kSoundAppearDefault, kSoundAppearID, spot.pos);   // v0.4.1
		++ST.summonsUsed;
		SKSE::log::info("echo: summoned ({} of {} today) at {:.0f} {:.0f} {:.0f}{}", ST.summonsUsed, limit, spot.pos.x, spot.pos.y, spot.pos.z,
			spot.level ? "" : " (at the feet)");
		Notify(std::format("The Echo of the Hold answers ({} of {} today).", ST.summonsUsed, limit));
		Emit(KraousHoldAPI::kSummon, Kind::kEcho, ST.summonsUsed, static_cast<std::uint32_t>(limit), F.echo->GetFormID());
	}

	// ------------------------------------------------------------------ strongbox and urn: drop to place, pack up
	struct Placed   // 'KHPL' element
	{
		RE::FormID    id{ 0 };
		std::uint32_t kind{ 0 };
	};
	static_assert(sizeof(Placed) == 8);
	inline std::vector<Placed> placed;

	inline RE::TESBoundObject* ItemOf(Kind k) { return k == Kind::kStrongbox ? F.strongboxItem : k == Kind::kUrn ? F.urnItem : nullptr; }
	inline RE::TESBoundObject* BaseOf(Kind k) { return k == Kind::kStrongbox ? F.strongboxBase : k == Kind::kUrn ? F.urnBase : k == Kind::kEcho ? F.echoBase : nullptr; }

	inline Kind KindOfBase(const RE::TESBoundObject* a_base)
	{
		if (!a_base || !F.ok) return Kind::kNone;
		if (a_base == F.echoBase) return Kind::kEcho;
		if (a_base == F.strongboxBase) return Kind::kStrongbox;
		if (a_base == F.urnBase) return Kind::kUrn;
		return Kind::kNone;
	}

	// ------------------------------------------------------------------ drop to place (v0.4.1)
	// v0.4.0 looked the dropped item up once, from the reference in the drop event, on the next frame; in Kraous's game that gave
	// nothing four times out of four (log of 2026-12-13 23:40: "was not found in the world"), and the log could not say why.
	// Now a drop is kept as PENDING and looked for three ways, at once and then twice a second (Tick): (1) the event's
	// reference, (2) the FormID that reference had at the moment of the event, (3) the nearest loose copy of the item near the
	// player. Every step is written to the log. Time spent in a paused menu (the inventory) does not count toward giving up.
	struct Drop
	{
		Kind                kind{ Kind::kNone };
		RE::ObjectRefHandle handle;
		RE::FormID          idAtEvent{ 0 };
		int                 count{ 1 };
		int                 tries{ 0 };
		int                 liveTries{ 0 };   // tries while the game was not paused
	};
	inline std::vector<Drop> drops;   // main thread only; cleared on load (KHSave.h)
	constexpr float kDropSearchRadius = 400.0f;

	inline bool UsableDrop(const RE::TESObjectREFR* a_ref, const RE::TESBoundObject* a_item)
	{
		return a_ref && a_ref->GetBaseObject() == a_item && !a_ref->IsDisabled() && !a_ref->IsDeleted();
	}

	inline std::string RefFacts(const RE::TESObjectREFR* a_ref, const RE::TESBoundObject* a_item)
	{
		if (!a_ref) return "none";
		const auto base = a_ref->GetBaseObject();
		return std::format("{:08X} (base {:08X}{}, flags {:08X}{}{})", a_ref->GetFormID(), base ? base->GetFormID() : 0, base == a_item ? " = the item" : " NOT the item",
			a_ref->GetFormFlags(), a_ref->IsDisabled() ? ", disabled" : "", a_ref->IsDeleted() ? ", deleted" : "");
	}

	// the nearest loose copy of the item in the player's cell; with a_log every copy found is written to the log, usable or not
	inline RE::TESObjectREFR* LooseItemNear(RE::PlayerCharacter* a_pc, const RE::TESBoundObject* a_item, bool a_log, bool a_need3D = false)
	{
		const auto cell = a_pc->GetParentCell();
		if (!cell) return nullptr;
		const auto         p = a_pc->GetPosition();
		RE::TESObjectREFR* best = nullptr;
		float              bestD = 0.0f;
		int                seen = 0;
		cell->ForEachReferenceInRange(p, kDropSearchRadius, [&](RE::TESObjectREFR* a_ref) {
			if (a_ref && a_ref->GetBaseObject() == a_item) {
				++seen;
				const float d = a_ref->GetPosition().GetDistance(p);
				if (a_log) SKSE::log::debug("drop: in the cell: {} at {:.0f} units", RefFacts(a_ref, a_item), d);
				if (UsableDrop(a_ref, a_item) && (!a_need3D || a_ref->Is3DLoaded()) && (!best || d < bestD)) {   // v0.4.9: a_need3D
					best = a_ref;
					bestD = d;
				}
			}
			return RE::BSContainer::ForEachResult::kContinue;
		});
		if (a_log && seen == 0) SKSE::log::debug("drop: no copy of the item lies within {:.0f} units of the player in cell {:08X}", kDropSearchRadius, cell->GetFormID());
		return best;
	}

	// ------------------------------------------------------------------ v0.4.9: a carried token leaves the world the game's own way
	// 1.0 and 1.1 (DLL v0.4.7 / v0.4.8) removed the item the player had dropped with Disable() + SetDelete(true), at once, before
	// the game had loaded its 3D. Such an item CAME BACK: after the next load, or the next time its cell was loaded, it lay on the
	// floor again and could be taken, time after time (2026-12-20: a comment on Nexus, then Kraous in Breezehome). It is a
	// reference the player dropped, and flagging it by hand a moment after the drop is not how the game ends one.
	// Now: the item is picked up exactly as the player would pick it up (ActivateRef with the player as the one who activates:
	// the game's own "Take", what Papyrus Activate() does), once its 3D is there, and the copy that then arrives in the pack is
	// removed with RemoveItem (the call every item move uses). Each step is counted; nothing is flagged by this DLL.
	struct OwnRemoval   // read by the drop listener (KHSinks.h), which may run on another thread
	{
		std::atomic<int>          left{ 0 };
		std::atomic<std::int64_t> untilMs{ 0 };
	};
	inline OwnRemoval   ownRemoval;
	inline std::int64_t NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

	// the drop listener asks: is this "a carried token left the player's pack" our own RemoveItem (DestroyCarried), not a drop?
	inline bool IsOwnRemoval(int a_count)
	{
		if (ownRemoval.left.load() <= 0) return false;
		if (NowMs() > ownRemoval.untilMs.load()) {
			ownRemoval.left.store(0);
			return false;
		}
		ownRemoval.left.fetch_sub((std::max)(1, a_count));
		return true;
	}

	// The game's own pick-up of an item that lies in the world. Returns how many copies arrived in the player's pack.
	inline int TakeFromWorld(RE::PlayerCharacter* a_pc, RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_item, int a_count)
	{
		const int had = CountOf(a_pc, a_item);
		a_ref->ActivateRef(a_pc, 0, nullptr, a_count, true);   // true: the item's own action only (a script cannot block it)
		return CountOf(a_pc, a_item) - had;
	}

	// a_count carried tokens end here (one became a doorway, or they were strays). True = the pack holds exactly that many fewer.
	// (a_pc as a TESObjectREFR: RemoveItem is then the very call, table position 0x56, that Engine::Check and every item move use)
	inline bool DestroyCarried(RE::TESObjectREFR* a_pc, RE::TESBoundObject* a_item, int a_count)
	{
		const int had = CountOf(a_pc, a_item);
		ownRemoval.untilMs.store(NowMs() + 1000);   // the listener hears this removal during the call; one second is the margin
		ownRemoval.left.store(a_count);
		a_pc->RemoveItem(a_item, a_count, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
		return CountOf(a_pc, a_item) == had - a_count;
	}

	// The dropped item becomes the fixed doorway, level, in front of the player.
	// v0.4.9, in this order: (1) the game picks the item up (above); if it does not, nothing is placed and the item stays where it
	// lies. (2) One copy is removed from the pack; if that does not add up, nothing is placed and the item stays in the pack.
	// (3) The doorway is made; if the game does not make it, the copy is given back. So there is never an item AND its doorway,
	// and never neither.
	inline bool PlaceDropped(Kind a_kind, RE::TESObjectREFR* a_dropped, const char* a_how)
	{
		auto pc = RE::PlayerCharacter::GetSingleton();
		auto dh = RE::TESDataHandler::GetSingleton();
		auto item = ItemOf(a_kind);
		auto base = BaseOf(a_kind);
		if (!F.ok || !pc || !dh || !item || !base || !UsableDrop(a_dropped, item)) return false;
		const RE::NiPointer<RE::TESObjectREFR> keep(a_dropped);   // it is read once more after the pick-up
		const int                              stack = (std::max)(1, static_cast<int>(a_dropped->extraList.GetCount()));
		const auto                             droppedID = a_dropped->GetFormID();
		const bool                             had3D = a_dropped->Is3DLoaded();
		const int                              got = TakeFromWorld(pc, a_dropped, item, stack);
		if (got <= 0) {
			SKSE::log::error("place: the game did not pick the dropped {} up ({}; 3D {}) - nothing placed, it stays where it lies", NameOf(item),
				RefFacts(a_dropped, item), had3D ? "loaded" : "not loaded");
			Notify("The Hold did not answer where it fell. Pick it up and set it down again.");
			return false;
		}
		Engine::Soft("a dropped token arrives in the pack by the game's own pick-up (ActivateRef)", got == stack, true);
		Engine::Soft("a picked-up token reads as disabled or deleted", a_dropped->IsDisabled() || a_dropped->IsDeleted(), true);
		if (!DestroyCarried(pc, item, 1)) {
			SKSE::log::error("place: the picked-up {} did not leave the pack (RemoveItem) - nothing placed, it is in the pack", NameOf(item));
			Notify(std::format("The Hold did not answer here. {} is back in your pack.", NameOf(item)));
			return false;
		}
		const auto         spot = Find(pc, a_kind);
		const RE::NiPoint3 rot{ 0.0f, 0.0f, spot.heading + FacingOf(a_kind) };
		const auto handle = dh->CreateReferenceAtLocation(base, spot.pos, rot, pc->GetParentCell(), pc->GetWorldspace(), nullptr, nullptr, RE::ObjectRefHandle(), true, true);
		const auto door = handle.get();
		if (!door) {
			pc->AddObjectToContainer(item, nullptr, 1, nullptr);   // as Pack up gives it back
			SKSE::log::error("place: the game did not create the {} - the item is back in the pack", NameOf(base));
			Notify(std::format("The Hold did not answer here. {} is back in your pack.", NameOf(item)));
			return false;
		}
		placed.push_back(Placed{ door->GetFormID(), static_cast<std::uint32_t>(a_kind) });
		SKSE::log::info("place: {} {:08X} at {:.0f} {:.0f} {:.0f}{} - the dropped item {:08X} ({}, stack of {}, 3D {}) was picked up the game's own way and one copy "
		                "removed from the pack; it reads {}{} ({} placed in all)",
			NameOf(base), door->GetFormID(), spot.pos.x, spot.pos.y, spot.pos.z, spot.level ? "" : " (at the feet)", droppedID, a_how, stack, had3D ? "loaded" : "not loaded",
			a_dropped->IsDisabled() ? "disabled" : "enabled", a_dropped->IsDeleted() ? ", deleted" : "", placed.size());
		Emit(KraousHoldAPI::kPlace, a_kind, 0, 0, door->GetFormID());
		return true;
	}

	inline void ResolveDrops(bool a_fromTick)
	{
		if (drops.empty()) return;
		auto pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !pc) {
			drops.clear();
			return;
		}
		if (!pc->GetParentCell()) return;   // v0.4.7 (review D3): between places - the drops wait, and these tries do not count
		const auto ui = RE::UI::GetSingleton();
		const bool paused = ui && ui->GameIsPaused();
		for (std::size_t i = 0; i < drops.size();) {
			auto&      d = drops[i];
			const auto item = ItemOf(d.kind);
			++d.tries;
			if (a_fromTick && !paused) ++d.liveTries;
			const bool first = d.tries == 1;
			const bool last = d.liveTries >= 10;   // five seconds of unpaused game
			const auto byHandle = d.handle.get();
			const auto byID = d.idAtEvent ? RE::TESForm::LookupByID<RE::TESObjectREFR>(d.idAtEvent) : nullptr;
			std::string facts;   // v0.4.7 (review D5): the last try writes them with its warning, whatever the log level
			if (first || last) {
				facts = std::format("the event's reference {:08X} gives {}; by its FormID at the event ({:08X}): {}", d.handle.native_handle(),
					RefFacts(byHandle.get(), item), d.idAtEvent, RefFacts(byID, item));
				SKSE::log::debug("drop: {} try {} (game {}): {}", NameOf(item), d.tries, paused ? "paused" : "running", facts);
			}
			RE::TESObjectREFR* ref = nullptr;
			const char*        how = "";
			// v0.4.9: the item is picked up the game's own way, so it must be what the player could pick up: its 3D is loaded. Until
			// then the drop waits (a tenth of a second at a time, OnDropped). The last try takes it as it is.
			const auto ready = [&](RE::TESObjectREFR* a_ref) { return UsableDrop(a_ref, item) && (last || a_ref->Is3DLoaded()); };
			if (ready(byHandle.get())) {
				ref = byHandle.get();
				how = "the drop event's reference";
			} else if (ready(byID)) {
				ref = byID;
				how = "by the FormID it had at the drop";
			} else if (const auto loose = LooseItemNear(pc, item, first || last, !last)) {
				ref = loose;
				how = "found lying near the player";
			}
			bool done = false;
			if (ref) {
				PlaceDropped(d.kind, ref, how);   // false = logged there; the item stays where it is
				done = true;
			} else if (last) {
				SKSE::log::warn("place: the dropped {} was not found after {} tries - nothing placed. {}; no usable copy lies within {:.0f} units of the player",
					NameOf(item), d.tries, facts, kDropSearchRadius);
				Notify("The Hold did not answer where it fell. Pick it up and set it down again.");
				done = true;
			}
			if (done)
				drops.erase(drops.begin() + static_cast<std::ptrdiff_t>(i));
			else
				++i;
		}
	}

	// the drop event (KHSinks.h), on the main thread
	inline void OnDropped(Kind a_kind, RE::ObjectRefHandle a_dropped, RE::FormID a_idAtEvent, int a_count)
	{
		if (!F.ok || !ItemOf(a_kind)) return;
		if (drops.size() >= 16) {
			SKSE::log::warn("drop: more than 16 drops are waiting - this one is ignored");
			return;
		}
		drops.push_back(Drop{ a_kind, a_dropped, a_idAtEvent, a_count, 0, 0 });
		ResolveDrops(false);
		// v0.4.9: the item is taken once its 3D is loaded, which is a few frames after the drop. The half-second tick alone would
		// let it lie for up to half a second, so for the next 1.5 s it is looked for every tenth of a second. One such run at a time.
		static std::atomic<bool> poking{ false };
		if (!drops.empty() && !poking.exchange(true)) {
			std::thread([]() {
				for (int i = 0; i < 15; ++i) {
					std::this_thread::sleep_for(100ms);
					Task([]() { ResolveDrops(false); });
				}
				poking.store(false);
			}).detach();
		}
	}

	// "Pack up" (strongbox / urn menus): the doorway goes, the carried item comes back
	inline bool PackUp(RE::TESObjectREFR* a_door)
	{
		auto pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !pc || !a_door) return false;
		// v0.4.5 (code review, finding 3): packed up already. "Pack up" pressed twice queued two tasks; the second still found the
		// doorway (flagged deleted, not gone yet) and gave a second carried item.
		if (a_door->IsDeleted() || a_door->IsDisabled()) return false;
		const auto kind = KindOfBase(a_door->GetBaseObject());
		const auto item = ItemOf(kind);
		if (!item) return false;   // the Echo is dismissed, not packed
		const auto id = a_door->GetFormID();
		const int  had = CountOf(pc, item);
		pc->AddObjectToContainer(item, nullptr, 1, nullptr);
		a_door->Disable();
		a_door->SetDelete(true);
		Engine::Soft("pack up gave the carried item back (AddObjectToContainer)", CountOf(pc, item) == had + 1, true);   // v0.4.0
		Engine::Soft("the packed-up doorway reads as deleted (SetDelete)", a_door->IsDeleted(), true);
		std::erase_if(placed, [id](const Placed& p) { return p.id == id; });
		SKSE::log::info("pack up: {} {:08X} ({} still placed)", NameOf(item), id, placed.size());
		Emit(KraousHoldAPI::kPackUp, kind, 0, 0, id);
		return true;
	}

	// after a load: forget doorways that no longer exist (packed up in a later save, or the ESP was reinstalled)
	inline void ValidatePlaced()
	{
		const auto before = placed.size();
		std::erase_if(placed, [](const Placed& p) {
			const auto ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(p.id);
			return !ref || ref->IsDeleted() || KindOfBase(ref->GetBaseObject()) == Kind::kNone;
		});
		SKSE::log::info("placed: {} doorways known ({} forgotten)", placed.size(), before - placed.size());
	}

	// ------------------------------------------------------------------ v0.4.9: what 1.0 and 1.1 left behind
	// Every strongbox / urn item dropped with 1.0 or 1.1 may still be in its cell: flagged deleted by those versions, but shown
	// and takeable again whenever the cell is loaded. A reference with that flag is never an item the player left lying: the
	// game does not show such a reference, and only this plugin's old versions made one. So, when the player arrives in a cell:
	//  - every carried token lying there is written to the log once a session, with its flags (the facts, whatever they are);
	//  - a token that is flagged deleted, not disabled and has its 3D: the flag is taken off and the game picks it up its own way
	//    (TakeFromWorld), so that the game ends it as it ends any item; the copies that arrive in the pack are removed, counted;
	//  - if the same token is there again later in the session, it is only hidden (Disable), without a sound;
	//  - a doorway (strongbox / urn) that is flagged deleted and shows again is hidden and logged.
	// A token WITHOUT the flag is left alone, always: it may be the player's.
	struct StrayWatch   // main thread only; cleared on load (KHSave.h)
	{
		RE::FormID                     cell{ 0 };
		int                            scansLeft{ 0 };
		std::unordered_set<RE::FormID> listed;   // written to the log this session
		std::unordered_set<RE::FormID> tried;    // picked up once this session
	};
	inline StrayWatch strays;

	inline void StrayTick()
	{
		auto       pc = RE::PlayerCharacter::GetSingleton();
		const auto cell = pc ? pc->GetParentCell() : nullptr;
		if (!F.ok || RT.halted || !cell) return;
		if (cell->GetFormID() != strays.cell) {
			strays.cell = cell->GetFormID();
			strays.scansLeft = 6;   // on arrival and five more ticks (2.5 s): a reference's 3D may come a moment after the player
		}
		if (strays.scansLeft <= 0) return;
		--strays.scansLeft;
		std::vector<RE::NiPointer<RE::TESObjectREFR>> found;   // handled after the walk: the cell's list is locked during it
		cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
			const auto base = a_ref ? a_ref->GetBaseObject() : nullptr;
			if (base && (base == F.strongboxItem || base == F.urnItem || ((base == F.strongboxBase || base == F.urnBase) && a_ref->IsDeleted()))) found.emplace_back(a_ref);
			return RE::BSContainer::ForEachResult::kContinue;
		});
		for (const auto& held : found) {
			const auto ref = held.get();
			const auto base = ref->GetBaseObject();
			const auto id = ref->GetFormID();
			const bool token = base == F.strongboxItem || base == F.urnItem;
			if (strays.listed.insert(id).second)
				SKSE::log::info("stray check: in cell {:08X} lies {} {}, 3D {}", strays.cell, NameOf(base), RefFacts(ref, base), ref->Is3DLoaded() ? "loaded" : "not loaded");
			if (!ref->IsDeleted() || ref->IsDisabled()) continue;   // without the flag it may be the player's; a hidden one stays hidden
			if (token && !strays.tried.contains(id)) {
				if (!ref->Is3DLoaded()) continue;   // its turn comes with its 3D (a later scan); without 3D nobody sees or takes it
				strays.tried.insert(id);
				const int stack = (std::max)(1, static_cast<int>(ref->extraList.GetCount()));
				ref->SetDelete(false);   // the mark of 1.0 / 1.1 goes, so that the game's pick-up does its whole work
				const int got = TakeFromWorld(pc, ref, base, stack);
				if (got > 0) {
					const bool gone = DestroyCarried(pc, base, got);
					if (gone)
						SKSE::log::info("stray: {} {:08X} (left behind by 1.0 / 1.1) was picked up the game's own way and removed ({} of {}); it reads {}{}", NameOf(base), id, got,
							stack, ref->IsDisabled() ? "disabled" : "enabled", ref->IsDeleted() ? ", deleted" : "");
					else
						SKSE::log::error("stray: {} {:08X} was picked up ({} of {}), but the pack did not lose it again (RemoveItem) - it stays in the pack", NameOf(base), id, got, stack);
					continue;
				}
				ref->SetDelete(true);
				SKSE::log::warn("stray: the game did not pick {} {:08X} up - hidden instead", NameOf(base), id);
			}
			ref->Disable();
			SKSE::log::info("stray: {} {:08X} hidden ({})", NameOf(base), id, token ? "a token of 1.0 / 1.1 that is here again after this session's pick-up" : "a packed-up doorway that showed again");
		}
	}

	// ------------------------------------------------------------------ Kraous's Wardrobe (v0.4.8, Kraous 2026-12-20)
	// A second lesser power: it opens the Armor Racks wherever the player stands, with no Echo and no daily count (KHMenu.h
	// OpenWardrobe). It goes with Call the Hold: the ledger teaches both, and a player who learned Call the Hold before v0.4.8
	// is given it by the first tick after a load (KHSinks.h). With an ESP from before v0.4.9 there is no such power.
	inline void GrantWardrobe()
	{
		auto        pc = RE::PlayerCharacter::GetSingleton();
		static bool refused = false;   // AddSpell did not take once this session: not tried again twice a second
		if (!F.ok || !F.wardrobe || !pc || refused || RT.wardrobeKnown || !pc->HasSpell(F.power)) return;
		if (!pc->HasSpell(F.wardrobe)) {
			pc->AddSpell(F.wardrobe);
			if (!pc->HasSpell(F.wardrobe)) {
				refused = true;
				SKSE::log::error("wardrobe: the game did not add Kraous's Wardrobe (not tried again this session)");
				return;
			}
			SKSE::log::info("wardrobe: Kraous's Wardrobe taught (it goes with Call the Hold)");
			RE::SendHUDMessage::ShowHUDMessage("You learned a second verse: Kraous's Wardrobe.");
		}
		RT.wardrobeKnown = true;
	}

	// ------------------------------------------------------------------ Kraous's Ledger
	// Read: the DLL teaches Call the Hold (the ledger is a plain book, so its pages stay readable).
	inline void OnBookRead(const RE::TESObjectBOOK* a_book)
	{
		auto pc = RE::PlayerCharacter::GetSingleton();
		static bool refused = false;   // v0.4.0: AddSpell did not take once this session: do not try again twice a second
		if (!F.ok || !pc || !a_book || a_book != F.ledger || refused || pc->HasSpell(F.power)) return;
		pc->AddSpell(F.power);
		const bool has = pc->HasSpell(F.power);
		Engine::Soft("Call the Hold is known after the ledger taught it (AddSpell / HasSpell)", has, true);   // v0.4.0
		if (!has) {
			refused = true;
			SKSE::log::error("ledger: read, but the game did not add Call the Hold (not tried again this session)");
			return;
		}
		SKSE::log::info("ledger: read - Call the Hold taught");
		RE::SendHUDMessage::ShowHUDMessage("You learned the dawn hymn: Call the Hold.");
		GrantWardrobe();   // v0.4.8
	}

	// Laid on Warmaiden's counter by the DLL, once per save, a moment after the player first stands in that cell. Doing it here
	// keeps the ESP from carrying a copy of Warmaiden's cell record (9 plugins in Kraous's list edit it, True Light among them).
	inline void TryPlaceLedger()
	{
		static RE::FormID        lastCell{ 0 };
		static Clock::time_point since{};
		auto                     pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !F.ledger || (ST.flags & kFlagLedgerPlaced) || !pc) return;
		auto       cell = pc->GetParentCell();
		const auto id = cell ? cell->GetFormID() : 0;
		if (id != lastCell) {
			lastCell = id;
			since = Clock::now();
		}
		if (id != kWarmaidensCell || !cell->IsAttached() || Clock::now() - since < 3s) return;
		// v0.4.7 (first review): the "laid" flag lives in the co-save. After a lost co-save a player who carries the ledger, or has
		// read it, gets no second one.
		if (pc->HasSpell(F.power) || CountOf(pc, F.ledger) > 0) {
			ST.flags |= kFlagLedgerPlaced;
			SKSE::log::info("ledger: not laid in Warmaiden's - the player already carries it or knows Call the Hold");
			return;
		}
		// the counter top: a ray straight down from below the upper floor; the vanilla height if anything is in the way
		float              z = kLedgerZ, f = 1.0f;
		const RE::NiPoint3 top{ kLedgerX, kLedgerY, 230.0f }, bottom{ kLedgerX, kLedgerY, 60.0f };
		if (Ray(cell, pc, top, bottom, f)) {
			const float hit = top.z + (bottom.z - top.z) * f;
			if (hit > 100.0f && hit < 200.0f) z = hit;
		}
		auto       dh = RE::TESDataHandler::GetSingleton();
		const auto handle = dh ? dh->CreateReferenceAtLocation(F.ledger, RE::NiPoint3{ kLedgerX, kLedgerY, z + 0.5f }, RE::NiPoint3{ 0.0f, 0.0f, kLedgerRotZ },
			cell, nullptr, nullptr, nullptr, RE::ObjectRefHandle(), true, true) : RE::ObjectRefHandle();
		const auto book = handle.get();
		ST.flags |= kFlagLedgerPlaced;   // once, whether or not it worked: never a second copy
		if (!book) {
			SKSE::log::error("ledger: the game did not create it in Warmaiden's (it can be added with: player.additem {:08X} 1)", F.ledger->GetFormID());
			return;
		}
		book->SetOwner(pc->GetActorBase());   // the player's: taking it is not theft
		SKSE::log::info("ledger: laid on Warmaiden's counter at {:.0f} {:.0f} {:.1f} ({:08X})", kLedgerX, kLedgerY, z + 0.5f, book->GetFormID());
	}

	// Once per load (v0.3.2; v0.4.0: known answers that can switch the plugin off, and the rehearsal). Called by the half-second
	// tick BEFORE anything else, once the player's 3D is there (read from the reference's own data, not through an engine call).
	// A living player must not read as dead and must have 3D. On a game that was not audited from its file (1.7.x) a wrong
	// answer makes Kraous Hold go idle (Known); on the audited games it is a warning. Then the rehearsal (KHItems.h).
	inline bool selfChecked{ false };   // cleared on load (KHSave.h)
	inline void SelfCheck()
	{
		if (selfChecked) return;
		auto pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !pc || !pc->loadedData || !pc->loadedData->data3D) return;
		selfChecked = true;
		const auto life = pc->AsActorState()->GetLifeState();
		if (life == RE::ACTOR_LIFE_STATE::kAlive) {
			if (!Known("a living player reads as dead (IsDead)", pc->IsDead(), false)) return;
		}
		if (!Known("the player has 3D (Get3D)", pc->Get3D() != nullptr, true)) return;
		const bool battle = InBattle(pc);
		SKSE::log::info("selfcheck: game {}, life state {}{}, in combat {}", Engine::GameVersion(), static_cast<int>(life),
			life == RE::ACTOR_LIFE_STATE::kAlive ? "" : " (not alive: IsDead was not compared)", battle);
		MoveProbe();   // halts by itself when a count is wrong
	}

	// ------------------------------------------------------------------ the vault's door (v0.4.5, Kraous 2026-12-14)
	// "The exit should bring you back to where you started from." Nobody is meant to enter the vault (KraousHoldVault); who does
	// (console) finds a door. Up to ESP v0.4.2 it was a load door into Warmaiden's, and shared that door's night lock. From ESP
	// v0.4.5 it is an activator with no link: the DLL remembers where the player last stood outside the vault (twice a second,
	// two FormIDs and four floats, kept in the co-save as 'KHRT') and the door moves the player back there with the engine's own
	// move (MoveRef: for the player it takes a worldspace or an interior cell plus a position; read in the 1.6.1179 game file).
	// With nothing remembered: inside Warmaiden's front door, as before.
	struct ReturnSpot   // 'KHRT' v1
	{
		RE::FormID cell{ 0 };    // interior cell, or 0
		RE::FormID world{ 0 };   // worldspace, or 0
		float      x{ 0.0f }, y{ 0.0f }, z{ 0.0f }, angle{ 0.0f };
	};
	static_assert(sizeof(ReturnSpot) == 24);
	inline ReturnSpot returnSpot;

	inline void RememberSpot()
	{
		const auto pc = RE::PlayerCharacter::GetSingleton();
		const auto cell = pc ? pc->GetParentCell() : nullptr;
		if (!cell || !F.vaultCell || cell == F.vaultCell) return;
		ReturnSpot s;
		if (cell->IsInteriorCell()) {
			s.cell = cell->GetFormID();
		} else if (const auto world = pc->GetWorldspace()) {
			s.world = world->GetFormID();
		} else {
			return;
		}
		const auto pos = pc->GetPosition();
		s.x = pos.x, s.y = pos.y, s.z = pos.z, s.angle = pc->GetAngleZ();
		returnSpot = s;
	}

	inline void LeaveVault()
	{
		const auto pc = RE::PlayerCharacter::GetSingleton();
		if (!F.ok || !pc || !F.vaultCell || pc->GetParentCell() != F.vaultCell) return;
		RE::TESObjectCELL*  cell = nullptr;
		RE::TESWorldSpace*  world = nullptr;
		RE::NiPoint3        pos{ returnSpot.x, returnSpot.y, returnSpot.z };
		float               angle = returnSpot.angle;
		if (returnSpot.world) world = RE::TESForm::LookupByID<RE::TESWorldSpace>(returnSpot.world);
		if (!world && returnSpot.cell) cell = RE::TESForm::LookupByID<RE::TESObjectCELL>(returnSpot.cell);
		if (cell && !cell->IsInteriorCell()) cell = nullptr;
		const bool remembered = world || cell;
		if (!remembered) {   // nothing remembered (or its plugin is gone): inside Warmaiden's front door (Skyrim.esm 0x01DB4E)
			cell = RE::TESForm::LookupByID<RE::TESObjectCELL>(0x0001DB4E);
			pos = RE::NiPoint3{ -63.7f, -440.0f, 64.0f };
			angle = 0.0f;
		}
		if (!world && !cell) {
			SKSE::log::error("vault: the door found nowhere to go");
			return;
		}
		SKSE::log::info("vault: the door takes the player back to {} {:08X} at {:.0f} {:.0f} {:.0f}{}", world ? "worldspace" : "cell",
			world ? world->GetFormID() : cell->GetFormID(), pos.x, pos.y, pos.z, remembered ? "" : " (nothing was remembered: Warmaiden's)");
		MoveRef(pc, cell, world, pos, RE::NiPoint3{ 0.0f, 0.0f, angle });
	}

	inline void Tick()
	{
		if (!F.ok) return;   // v0.4.0: SelfCheck (called just before, KHSinks.h) may have switched the plugin off
		RememberSpot();      // v0.4.5
		if (F.echo) Lid::Rest(F.echo);   // v0.4.5: lids at rest on every doorway 3D seen for the first time
		for (const auto& p : placed)
			if (const auto ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(p.id)) Lid::Rest(ref);
		ResolveDrops(true);   // v0.4.1: a dropped strongbox / urn that was not found at once
		StrayTick();          // v0.4.9: what 1.0 / 1.1 left behind in the cell the player has just come to
		TryPlaceLedger();
		if (echoExpect && F.echo && Clock::now() >= echoExpectAt) {   // v0.4.0: the read-back of the last Disable() / Enable()
			const int what = echoExpect;
			echoExpect = 0;
			if (what == 1 && !Known("the Echo reads as disabled a second after Disable()", F.echo->IsDisabled(), true)) return;
			if (what == 2 && !Known("the Echo reads as enabled a second after Enable()", !F.echo->IsDisabled(), true)) return;
		}
		// v0.3.1 fallback: the BooksRead event only comes the first time a book is read. If it was missed (the DLL was idle,
		// or the ledger was read before an update), the game still marks the book as read: teach the power from that.
		if (F.ok && F.ledger && F.ledger->IsRead()) {
			if (auto pc = RE::PlayerCharacter::GetSingleton(); pc && !pc->HasSpell(F.power)) OnBookRead(F.ledger);
		}
		// the Echo's ghost shader: once per loaded 3D (it is lost when the cell unloads)
		if (F.echoShader && EchoIsOut() && F.echo->Is3DLoaded()) {
			const auto node = F.echo->Get3D();
			Engine::Soft("the Echo's Get3D() is its loaded 3D", F.echo->loadedData && node == F.echo->loadedData->data3D.get(), true);   // v0.4.0
			if (node && node != echoShaded) {
				F.echo->ApplyEffectShader(F.echoShader);
				echoShaded = node;
			}
		}
	}
}

namespace KH::Door
{
	// set by the menus (build step 2): opens the storage dialogue (Echo, strongbox) or the urn's small menu
	inline std::function<void(Place::Kind, RE::ObjectRefHandle)> openUI;

	inline void OnActivated(Place::Kind a_kind, RE::ObjectRefHandle a_door)
	{
		const auto door = a_door.get();
		if (!door) return;
		if (a_kind == Place::Kind::kEcho && Place::echoFade.mode == 2) {   // v0.4.3: it is fading out
			SKSE::log::info("door: the Echo is leaving - not opened");
			return;
		}
		if (const auto b = Blocked(); b != Block::kNone) {   // combat blocks the Hold (Kraous 2026-12-12), so do OStim scenes
			Notify(BlockText(b));
			SKSE::log::info("door: refused ({})", BlockText(b));
			return;
		}
		Emit(KraousHoldAPI::kOpen, a_kind, 0, 0, door->GetFormID());
		if (openUI) {
			openUI(a_kind, a_door);
		} else {
			SKSE::log::warn("door: no menu is registered (build step 2, or SKSE Menu Framework is missing)");
			RE::SendHUDMessage::ShowHUDMessage("Kraous's Hold: the menu is not available (SKSE Menu Framework is required).");
		}
	}
}
