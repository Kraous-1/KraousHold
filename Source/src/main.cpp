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
// v0.6.0 (2026-12-27, release 1.3): THREE NEW VAULTS, after requests on Nexus and Kraous's own: Enchanted, Keepsakes, To Be Sold
//  (KHCore.h: categories 13 to 15, after the old thirteen, whose numbers stay; the chests are REFR 0x82D..0x82F of ESP v0.6.0).
//  Enchanted takes every enchanted weapon, armor, clothes, jewelry and staff, found or made, while its Autosort tick is on. The tick is
//  OFF by default, and off is exactly release 1.2. On, the ordinary copies of an item still go to their own vault and the enchanted
//  ones to Enchanted (KHVault.h Autosort; how many of each: KHSortRule.h, new, plain C++ with a desk test; KHItems.h EnchantedItself,
//  Copies). Keepsakes and To Be Sold are filled by hand: no tick, no "keep", no exceptions. None of the three lends to a crafting
//  station (KHCraft.h asks MayLend). The lists in the menus follow a new order (kCatMenu). Search, "Return everything" and the CSV
//  cover all sixteen. With an ESP from before v0.6.0 the three are left out and everything is as 1.2. Co-save, the rules.json version
//  and KraousHoldAPI.h are unchanged; settings.json gains the key "enchanted" under "autosort" and "keepOnYou". No new engine function.
// v0.5.1 (2026-12-21, release 1.2): SHARED PIECES, after Kraous's test of v0.5.0 (everything passed, and one design choice was wrong: a
//  piece was in one outfit at a time, so saving a mixed outfit took the first outfit apart and wearing it again left him in two pieces).
//  Every Armor Rack now keeps its own outfit list, worn or not, and one piece can be in several lists (KHItems.h Outfits; co-save: one
//  new record, 'KHOL'; 'KHOF' unchanged). "Save what I'm wearing" works on any rack, moves nothing and changes no other rack's list.
//  "Wear this outfit" gathers each piece from the body, the pack or ANY rack; of the outfit worn until now, the pieces the new one
//  does not use go back to that outfit's rack and shared pieces stay on (KHRacks.h Look / Locate / Wear). New: "Forget this outfit".
//  A rack without a list (1.0 / 1.1 / the v0.5.0 test build, or filled by hand) takes it from the armor it holds: nothing moves.
//  Autosort leaves every item that some list names. "-1 rack" needs an empty rack with no outfit. No new engine function.
//  settings.json, rules.json, KraousHoldAPI.h and the ESP unchanged (kRackSwap: when "Wear this outfit" changes the outfit worn).
// v0.5.0 (2026-12-21, release 1.2): OUTFIT LISTS, after a comment on Nexus (saving an outfit with "Swap" undressed her, and
//  changing outfits put the worn one into the other rack). An Armor Rack is an outfit now: "Save what I'm wearing" records the worn
//  pieces and takes nothing off; "Wear this outfit" sends the outfit worn until now back to its OWN rack and takes off only what is in
//  the way; "Update", "Put its pieces back on", "Put this outfit away" (KHRacks.h, "outfit lists"; KHItems.h Worn; KHMenu.h the rack
//  page). The old "Swap with what I'm wearing" is gone. Racks filled with 1.0 / 1.1 are saved outfits that are not worn: nothing moves.
//  Co-save: one new record ('KHOF', the outfit being worn). Autosort leaves the worn outfit's pieces alone; the manifest lists them.
//  No new engine function. settings.json, rules.json, KraousHoldAPI.h and the ESP unchanged (kRackSwap is sent by "Wear this outfit").
// v0.4.9 (2026-12-20): the first bug report on 1.0 / 1.1 - the strongbox / urn ITEM the player drops (to place the doorway) was removed with
//  Disable() + SetDelete(true) and came back, takeable, whenever its cell was loaded again. Now the game itself picks it up (ActivateRef with
//  the player, once its 3D is loaded) and the copy in the pack is removed with RemoveItem, every step counted (KHPlace.h PlaceDropped,
//  TakeFromWorld, DestroyCarried; the drop listener ignores that removal). What the old versions left behind is logged on arrival in a cell
//  and, where it still carries their deleted flag, picked up the same way once and hidden after that (KHPlace.h StrayTick). One new engine
//  function: TESObjectREFR::ActivateRef. Co-save, settings.json, rules.json, KraousHoldAPI.h and the ESP unchanged.
// v0.4.8 (2026-12-20): after the first Nexus comments on 1.0 - Kraous's Wardrobe, a second lesser power (ESP v0.4.9, SPEL 0x8FB) that
//  opens the Armor Racks wherever the player stands, with no Echo and no daily count (KHMenu.h OpenWardrobe; taught with Call the
//  Hold, and given to a save that already knows it: KHPlace.h GrantWardrobe); summons per day can be set from 1 to 10 (was 5; the
//  default stays 3); no warning in the log when no other plugin listens for our messages (KHCore.h Emit); the first entry of a
//  menu page shows its highlight when the page opens (KHMenu.h Entry; it was selected but not lit). No new engine function.
//  Co-save, settings.json, rules.json and KraousHoldAPI.h unchanged.
// v0.4.7 (2026-12-18): the fixes chosen from the review before 1.0 (a fresh reviewer; nothing in it lost or doubled an item) - a config
//  file is read whole or not at all, and one that could not be read is kept as <name>.bad instead of being overwritten by the next
//  menu change (KHCore.h KeepBadCopy); an outfit swap never stores the favourited twin of a worn piece (KHItems.h MoveOneBySig);
//  the power and a dropped strongbox wait while the player is between places (KHPlace.h); the tick, a fade step and a menu snapshot
//  skip their turn when the lock is not free (KHCore.h TaskThatCanWait); an item made in game is ruled by name; no second ledger
//  after a lost co-save; the facts of a drop that was not found are in the log at any level. No new engine function. Co-save and
//  KraousHoldAPI.h (now marked MIT) unchanged in layout.
// v0.4.6 (2026-12-17): after Kraous's test of v0.4.5 (all passed but one) - the Skyshards Configurator is a default exception of Books
//  (KHCore.h Rules::kDefaultExceptions; rules.json version 3, older files gain the entry once): Skyshards hands out a new one on
//  every load while none is carried, so autosorting it filled the vault with copies. Nothing else changed.
// v0.4.5 (2026-12-14): after Kraous's test of v0.4.4 (all good) - "-1 rack" for an empty last rack (KHRacks.h LockLast); every doorway
//  lid at rest on a 3D seen for the first time (KHPlace.h Lid::Rest: a lid could stand open after a load); settings.json "logLevel"
//  (info / debug / warn; the lid, fade, event and menu timing lines are debug now); rules.json version 2 with keep groups (one
//  SunHelm waterskin stays, the fullest); the vault's door takes the player back to where they stood (KHPlace.h LeaveVault, co-save
//  'KHRT'; ESP v0.4.5: the door is an activator, 0x88F). No new engine function: MoveRef (56227 / 56626) was already used.
//  The same evening, from the code review (findings 1, 2, 3, 5): one lock for the plugin's state, taken by every queued task, the
//  co-save callbacks, SKSE's messages and the crafting-station handler (KHCore.h Gate; it gives up after 2 s and never blocks a load);
//  a rack that holds something is shown again after a load (KHRacks.h ShowFilledRacks); "Pack up" twice gives one item
//  (KHPlace.h PackUp); at most one tick waits in SKSE's queue (KHSinks.h).
// v0.4.4 (2026-12-14): after Kraous's test of v0.4.3 (the fade works; the lid only moved after the menu closed, because the Hold's
//  window pauses the game) - the lid opens first, in the running game, and the window shows when the opening sequence is over
//  (KHMenu.h PendingOpen / FinishOpen); the DLL remembers which lid it holds open (KHPlace.h Lid::heldRef). No new engine call.
// v0.4.3 (2026-12-14): the Echo fades in when it is called and out when it is sent back (KHPlace.h, "the Echo fades in and out").
//  The plugin writes the alpha of the Echo's own 3D (NiAVObject::fadeAmount, the value Actor.SetAlpha writes); no new engine
//  call, no hook, one more function table address (BSFadeNode, read as data). settings.json: "fade". Co-save unchanged.
// v0.4.2 (2026-12-14): after Kraous's test of v0.4.1 - the lid sequences are "KHOpen" / "KHClose" (meshes v4h), so the game no longer
//  moves the lid as well; the lid opens before the menu's snapshot; every lid call logs the sequences' states. 30 Armor Racks
//  (ESP v0.4.2 adds racks 21..30; with an older ESP the DLL offers 20). No new engine call. Co-save unchanged.
// v0.4.1 (2026-12-14): the code batch after Kraous's tests of v0.4.0 - a dropped strongbox / urn is found and becomes its doorway
//  (KHPlace.h, "drop to place"), the lid opens with the menu (meshes v4+), the Echo sounds when it appears and fades, footprints of
//  the real meshes, household clutter goes to Misc, shields stay out of swaps unless asked, Armor Racks have names, the rule
//  lists show item names. No new virtual engine call. Co-save: one new record ('KHRN'). KraousHoldAPI.h unchanged.
// v0.4.0 (2026-12-13): built on the GPL CommonLibSSE-NG (alandtse, release 20.1.0, pinned in build.bat) so that ONE DLL runs on
//  Skyrim 1.5.97, 1.6.x and 1.7.x. Up to v0.3.2 it was built on 4.39.3 (MIT): src_v032\, build_mit.bat. What the port changed and
//  how it was checked: tools\gpl_port\README.txt and the MASTER document. KraousHoldAPI.h (the message header other plugins
//  copy) is unchanged. The older notes below are history.
// Kraous Hold SKSE plugin (built on CommonLibSSE-NG 4.39.3, MIT) - v0.3: the DLL core (v0.1, build step 1) + the menus
// (v0.2, build step 2) + the ESP hooks (v0.3, build step 3: the ledger teaches the power, the DLL lays it in Warmaiden's).
// All three written 2026-12-12.
// Design and every decision: MASTER - Kraous Hold.md (project: claude/kraous-hold-master.md).
//
// What this plugin is: cloud storage with NO Papyrus. Items live in real, persistent vanilla containers in a hidden cell
// of "Kraous Hold.esp"; the game saves them like any chest. This DLL only MOVES items between the player and those
// containers, always with the engine's own move, always checked (KHItems.h: Transfer). It never holds, deletes or
// re-creates an item, and without the DLL the vault cell is still reachable (`coc`).
//
// The files:
//   KHCore.h    constants, the ESP FormID contract, settings.json, rules.json, state, blocks (combat / OStim), messages out
//   KHItems.h   categories, "never move" rules, per-copy inventory view, the checked move
//   KHSortRule.h   v0.6.0: the sorting rule for one item (plain C++, desk-tested): how many ordinary and enchanted copies Autosort moves
//   KHVault.h   open a vault, autosort, search / take, return everything, the CSV manifest
//   KHRacks.h   Armor Racks: outfit lists (save / wear / update / put away / forget; a piece can be in several), locks
//   KHCraft.h   crafting from storage (the loan, method A)
//   KHPlace.h   level placement, the Echo of the Hold + daily count, strongbox / urn, doorway activation
//   KHMenu.h    the storage dialogue and the config pages (SKSE Menu Framework); render thread -> main thread hand-off
//   KHSave.h    co-save
//   KHSinks.h   game events
//   KraousHoldAPI.h   the public message API other plugins (Lightbringer) include
#include "PCH.h"

#include "KraousHoldAPI.h"

#include "KHCore.h"
#include "KHItems.h"
#include "KHCraft.h"
#include "KHSortRule.h"
#include "KHVault.h"
#include "KHRacks.h"
#include "KHPlace.h"
#include "KHMenu.h"
#include "KHSave.h"
#include "KHSinks.h"

namespace KH
{
	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg) return;
		const GateLock gate("a game message");   // v0.4.5: KHCore.h, Gate
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kDataLoaded:
			S.Load();
			RL.Load();
			Recipes::Build();
			F.Load();
			Menu::Register();
			Sinks::Register();   // the listeners check F.ok themselves
			Sinks::StartTicker();
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			if (!F.ok) F.Load();
			if (F.ok) {
				Task([]() {
					if (!F.ok) return;   // v0.4.0
					Place::SelfCheck();   // v0.4.7 (first review): the known answers before a loan of this save is settled, if the player's 3D is there
					if (!F.ok) return;
					Place::ValidatePlaced();
					Racks::ShowFilledRacks();   // v0.4.5: no filled rack stays hidden after a lost co-save
					Racks::FillLists("after a load");   // v0.5.1: a rack of 1.0 / 1.1 / the v0.5.0 test build has no list in the co-save - it is what the rack holds. Nothing moves.
					if (!Craft::loan.lines.empty()) Craft::Return("a loan was open in this save");
				});
			}
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	// v0.4.0: the GPL CommonLibSSE-NG reads the Address Library of 1.5.97, 1.6.x and 1.7.x (format 5) and sets the SKSE flag that
	// SKSE 2.3.x asks for on 1.7 (SKSE 2.2.6 ignores it). On 1.7 the known answers and the rehearsal decide (KHCore.h, KHItems.h).
	SKSE::Init(a_skse);
	SKSE::log::info("Kraous Hold {} (build {}) loading on game {}", SKSE::GetPluginVersion().string(), KH::kBuild, KH::Engine::GameVersion());
	SKSE::GetMessagingInterface()->RegisterListener(KH::OnMessage);
	if (auto ser = SKSE::GetSerializationInterface()) {
		ser->SetUniqueID(KH::Save::kUniqueID);
		ser->SetSaveCallback(KH::Save::OnSave);
		ser->SetLoadCallback(KH::Save::OnLoad);
		ser->SetRevertCallback(KH::Save::OnRevert);
	}
	return true;
}
