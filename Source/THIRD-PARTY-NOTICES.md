# Third-party notices

Kraous Hold's SKSE plugin (`KraousHold.dll`) is built from the source in this repository and links the libraries below
statically. Each stays under its own licence.

| Library | Version used | Licence | Source |
|---|---|---|---|
| CommonLibSSE-NG (alandtse) | release 20.1.0, commit `ea5d53a6422ac604d8dbfaf245c09775ea8a9445` | GPL-3.0-or-later, with the library's modding and linking exceptions (`EXCEPTIONS.md` in its repository) | https://github.com/alandtse/CommonLibVR |
| commonlib-shared (libxse) | commit `def5f6c93db28d20307d8e55a62118fc1c4f0b6c` (pinned by CommonLibSSE-NG) | GPL-3.0 | https://github.com/libxse/commonlib-shared |
| spdlog | 1.17.0 | MIT | https://github.com/gabime/spdlog |
| nlohmann/json | 3.12.0 | MIT | https://github.com/nlohmann/json |
| DirectXTK | 2026-05-07 | MIT | https://github.com/microsoft/DirectXTK |
| DirectXMath | 2026-06-12 | MIT | https://github.com/microsoft/DirectXMath |
| rapidcsv | 9.09 | BSD-3-Clause | https://github.com/d99kris/rapidcsv |
| Xbyak | 7.28 | BSD-3-Clause | https://github.com/herumi/xbyak |
| Hacker Disassembler Engine 64 (inside CommonLibSSE-NG) | as bundled | BSD-2-Clause (Vyacheslav Patkov) | bundled with CommonLibSSE-NG |

The last five come in through CommonLibSSE-NG; Kraous Hold's own code uses spdlog and nlohmann/json directly.
The versions are the ones vcpkg installs at the baseline in `vcpkg-configuration.json`.

Because the plugin links GPL libraries, the plugin's source is published here under GPL-3.0-or-later (`LICENSE`).

## Needed to run, not part of this repository and not redistributed

- Skyrim Script Extender (SKSE64), https://skse.silverlock.org
- Address Library for SKSE Plugins (meh321)
- SKSE Menu Framework: Kraous Hold looks its functions up by name at run time and contains none of its code

## Not covered by the GPL

- `src/KraousHoldAPI.h` is under the MIT License (the text is in the file) so that any other plugin may copy it.
- The plugin file (`Kraous Hold.esp`), the meshes, the textures, the ledger's text and the lore are not in this repository.
  They are © Kraous, all rights reserved. Some meshes and textures are changed copies of Skyrim Special Edition's own
  assets and may only be used with that game.
