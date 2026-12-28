# Kraous Hold - SKSE plugin source

Source of `KraousHold.dll`, the SKSE plugin of the Skyrim Special Edition mod **Kraous Hold - Cloud Storage and Outfits**
by Kraous. The mod itself (plugin file, meshes, textures) is on Nexus Mods; this repository holds only the DLL's source,
published because the DLL links GPL libraries.

## What the plugin does

Cloud storage with no Papyrus. Items live in real containers in a hidden cell of `Kraous Hold.esp`, so the game saves them
like any chest. The DLL only moves items between the player and those containers, always with the engine's own move and
always counted before and after (`KHItems.h`, `Transfer`). It never holds, deletes or re-creates an item.

## Files

| File | What it holds |
|---|---|
| `src/main.cpp` | Start-up, SKSE messages, the version history |
| `src/KHCore.h` | Constants, the ESP FormID contract, settings.json, rules.json, the engine checks, the lock |
| `src/KHItems.h` | Categories, "never move" rules, the checked move |
| `src/KHSortRule.h` | How many ordinary and enchanted copies Autosort stores (plain C++, no game types) |
| `src/KHVault.h` | Open a vault, autosort, search, return everything, the CSV manifest |
| `src/KHRacks.h` | Armor Racks: outfit lists |
| `src/KHCraft.h` | Crafting from storage |
| `src/KHPlace.h` | The Echo of the Hold, strongbox and urn, the vault's door |
| `src/KHMenu.h` | The menus (through SKSE Menu Framework) |
| `src/KHSave.h` | The SKSE co-save |
| `src/KHSinks.h` | Game events |
| `src/KraousHoldAPI.h` | The public message API for other plugins (MIT) |

It is one translation unit: `main.cpp` includes the headers in order.

## Building

Windows, Visual Studio with the C++ desktop workload, and Git. Run `build.bat`.

- It fetches vcpkg and CommonLibSSE-NG at pinned commits, builds the library (10 to 30 minutes the first time) and then
  the plugin into `dist\SKSE\Plugins\KraousHold.dll`.
- The library is pinned to alandtse/CommonLibSSE-NG release 20.1.0 (`CLIB_SHA` in `build.bat`). The engine-call checks in
  `KHCore.h` (`Engine::Check`) were made against that commit; do not change the pin without repeating them.
- `build.bat` first looks for copies of vcpkg and the library in a sibling project folder of the author's; when they are
  not there it downloads the same commits.

One DLL runs on Skyrim SE 1.5.97, AE 1.6.x (Steam 1.6.1170, GOG 1.6.1179) and AE 1.7.x.

## Requirements at run time

SKSE64, Address Library for SKSE Plugins, SKSE Menu Framework, and `Kraous Hold.esp` from the mod.

## Licence

Copyright (C) 2026 Kraous. This program is free software under the GNU General Public License, version 3 or (at your option)
any later version. It comes WITHOUT ANY WARRANTY. Full text: `LICENSE`, or <https://www.gnu.org/licenses/gpl-3.0.html>.

- The source in this repository: **GPL-3.0-or-later** (`LICENSE`).
- `src/KraousHoldAPI.h`: **MIT** (the text is in the file). Copy it into your own plugin to react to the Hold.
- Third-party libraries: `THIRD-PARTY-NOTICES.md`.
- The mod's plugin file, meshes and textures are not in this repository. You may modify and redistribute them too; please
  credit Kraous. Parts are based on Skyrim's own assets and may only be used with that game.
