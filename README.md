# CrabeLoader v1.2.0

[![CI - Build & Test](https://github.com/LucasLhomme/CrabeLoader/actions/workflows/ci.yml/badge.svg)](https://github.com/LucasLhomme/CrabeLoader/actions/workflows/ci.yml)
[![Docs](https://img.shields.io/badge/Docs-GitHub%20Pages-blue.svg)](https://lucaslhomme.github.io/CrabeLoader/)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-blue.svg)](https://en.cppreference.com/w/cpp/23)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-green.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Win32%20(x86)-lightgrey.svg)]()

An open-source, high-performance mod loader and runtime extensibility platform for **Disney Infinity 3.0: Gold Edition (PC)**.

CrabeLoader is a native plugin, `CrabeLoader.asi`, started by a small bootstrap `dinput8.dll`; both sit next to the game executable (no game file is modified). It intercepts DirectX 11 presentation calls and the internal Lua 5.1 virtual machine to provide a resilient, modern environment for community modifications.

---

## Architecture Overview

CrabeLoader v1.2.0 follows a strict **decoupled, layered architecture**:

* **Core Platform (C++23):** Operates strictly as a neutral infrastructure layer. It contains **zero gameplay logic, zero cheats, and zero hardcoded menus**. Its responsibilities are limited to DirectX 11 hooks, Structured Exception Handling (SEH) crash guards, a multi-buffer UI command pipeline, and generic memory primitives.
* **Modding Layer (Lua 5.1):** All gameplay mechanics, user interfaces (such as [CrabeMenu](https://github.com/LucasLhomme/CrabeMenu)), camera modifications, custom characters, and skill trees execute as sandboxed Lua modules.

---

## Key Capabilities

* **Embedded Runtime:** Core API modules are embedded directly within `CrabeLoader.asi`, removing disk dependencies in the game root.
* **Two-File Install:** A small `dinput8.dll` bootstrap forwards DirectInput to the system's copy and starts `CrabeLoader.asi` at the game's entry point, before any game code runs. If `CrabeLoader.asi` is missing or fails to start, the bootstrap writes a warning to `loader.log` and the game starts without CrabeLoader.
* **Thread-Safe Decoupled UI (`DrawBuffer`):** Mod UI logic and 2D/3D debug primitives execute safely on the script thread, publishing commands that are projected and rendered natively on the DirectX 11 `Present` loop with zero camera lag or VM state corruption.
* **Hardware Exception Armor (SEH):** Unhandled native exceptions and invalid memory operations are trapped and logged to `loader.log`, preventing silent crashes to desktop.
* **Isolated Environment Sandboxes:** Each mod operates in an isolated environment with read-only proxy protection over critical engine namespaces (`Game`, `table`, `string`, `math`, `_G`).
* **Runtime Hot-Reloading (`F4`):** Scripts and modular packages in `mods/` can be reloaded on the fly in under 50ms without restarting the executable.
* **Dynamic Instruction-Boundary Code Caves:** Integrated HDE32 disassembler guarantees safe hook installation without truncating multi-byte x86 instructions.
* **Display & Focus Management:** Integrated Borderless Windowed mode toggle with automatic cursor liberation during overlay interactions.
* **Native `.asi` Plugins:** 32-bit `.asi` plugins load from the game folder, `scripts/`, `plugins/` or a mod's folder before the game's own code runs, with each file checked first and a crashing plugin skipped instead of ending the game. An optional C plugin API (`include/sdk/crabe_plugin.h`) lets a plugin log, hook through the hook registry, run Lua, and share values with Lua mods. CrabeLoader is itself an `.asi`, so a player who already has another ASI loader (such as Ultimate ASI Loader as `dinput8.dll`) can copy `CrabeLoader.asi` alone next to the game and let that loader start it.

---

## Modular Mod Layout

All user modifications reside strictly inside the `mods/` directory, while runtime configuration and diagnostic logs are stored under `Crabe/`:

```text
Disney Infinity 3.0 Gold Edition/
├── DisneyInfinity3.exe       <- Game executable (untouched)
├── dinput8.dll               <- Bootstrap, starts CrabeLoader.asi
├── CrabeLoader.asi           <- The loader
├── bink2w32.dll              <- Game's own Bink DLL (untouched)
├── loader.log                <- Diagnostics and logs
├── Crabe/
│   ├── crabe.toml            <- Main configuration file
│   └── crash-*.txt, *.dmp    <- Crash reports and minidumps (only after a crash)
├── scripts/, plugins/        <- Optional: native .asi plugins (also accepted next to the exe)
└── mods/                     <- Target mod directory
    ├── standalone_mod.lua    <- Single-file mod
    └── hero_expansion/       <- Modular mod package
        ├── mod.json          <- Manifest metadata
        ├── main.lua          <- Entry script
        ├── hero_native.asi   <- Optional native half, loaded only while the mod is enabled
        ├── characters/       <- Bundled character definitions
        └── skilltrees/       <- Bundled progression patches
```

---

## Configuration (`crabe.toml`)

CrabeLoader is configured via a standard TOML file located at `<GameRoot>/Crabe/crabe.toml`. It is generated automatically on the first launch with sensible defaults. If the file contains syntax errors, CrabeLoader logs the exact line and column to `loader.log`, ignores the file in favour of defaults without overwriting it, and keeps your modifications safe.

```toml
# CrabeLoader configuration (<GameRoot>/Crabe/crabe.toml)

[general]
language  = "en"       # UI language (informational)
logLevel  = "info"     # debug | info | warning | error
profile   = "default"  # Active mod profile from [profiles.*]

[display]
windowMode = "borderless" # "borderless" | "windowed" (hot-toggle with Alt+Enter)
frameLimit = 0            # max frames per second, 0 = unlimited

[keybinds]
hotReload  = "F4"      # Reloads every active mod from disk
devOverlay = "Insert"  # Toggles the ImGui developer overlay / console

[updates]
check = true           # Checks GitHub at launch for new stable releases (non-blocking)

[startup]
skipLogos = false      # true = skip the Avalanche, Disney, Lucasfilm and Marvel logo movies

[fixes]
igp_custom_skus = true # Classify registered custom character SKUs as avatar figures
watch_purecall  = true # Log caller RVA and backtrace when CRT _purecall (R6025) fires

[vfs]
loose_over_packed = true # Serve loose mod files ahead of packed .zip archives

[audio]
fix_music_streams = true # Prevent seek-starvation silence on custom PCM/ADPCM music streams

[render]
fix_bone_palette = true # Widen compute skinning bone palette cb4[400] -> cb4[1024] (256 bones)

[plugins]
asi  = true            # Loads native .asi plugins before the game starts
skip = []              # File names never to load, e.g. ["example.asi"]

# Mod profiles allow managing multiple mod loadouts.
# Use "*" to load all discovered mods, or list specific mod IDs.
[profiles.default]
enabled = ["*"]

# Optional profile example (switch by setting [general].profile = "speedrun")
#[profiles.speedrun]
#enabled = ["com.example.crabemenu"]

# [quarantine] is managed automatically by the runtime fault-isolation engine.
# Misbehaving mod callbacks that throw repeatedly are quarantined here without crashing the game.
```

### Configuration Options Reference

* **`[general]`**
  * `language`: UI localization string (`"en"`).
  * `logLevel`: Logging verbosity (`"debug"`, `"info"`, `"warning"`, `"error"`). Logs are written to `loader.log`, next to `DisneyInfinity3.exe`.
  * `profile`: Active profile key (`"default"`). References a matching `[profiles.<name>]` section.
* **`[display]`**
  * `windowMode`: Window presentation mode (`"borderless"` or `"windowed"`). Pressing `Alt + Enter` in-game toggles between them and persists the choice.
  * `frameLimit`: Maximum frames per second (`0` = unlimited).
* **`[keybinds]`**
  * `hotReload`: Virtual key name for reloading all scripts and VFS overrides in real-time (default: `"F4"`).
  * `devOverlay`: Virtual key name for toggling the native ImGui developer console (default: `"Insert"`).
* **`[updates]`**
  * `check`: When `true`, CrabeLoader queries the GitHub Releases API in the background on startup. If a newer stable release is found, a non-blocking prompt is shown. Set to `false` to disable network access entirely.
* **`[startup]`**
  * `skipLogos`: When `true`, skips the Avalanche, Disney, Lucasfilm, and Marvel logo movies at launch (default: `false`).
* **`[fixes]`**
  * `igp_custom_skus`: Classifies registered custom character SKUs as avatar figures (default: `true`).
  * `watch_purecall`: Logs caller RVA and backtrace when CRT `_purecall` (`R6025`) fires (default: `true`).
* **`[vfs]`**
  * `loose_over_packed`: Serves loose mod files ahead of packed `.zip` archives via `OpenGenieFile` (default: `true`).
* **`[audio]`**
  * `fix_music_streams`: Prevents seek-starvation silence on custom PCM/ADPCM music streams (default: `true`).
* **`[render]`**
  * `fix_bone_palette`: Widens the compute skinning bone palette from `cb4[400]` to `cb4[1024]` (256 bones, default: `true`).
* **`[plugins]`**
  * `asi`: When `false`, no `.asi` plugin is loaded; each one found is still listed in `loader.log` as skipped.
  * `skip`: Array of `.asi` file names never to load, compared without regard to case or folder. A `crabe.toml` without a `[plugins]` section loads every plugin.
* **`[profiles.<name>]`**
  * `enabled`: Array of strings specifying which mods to load. Use `["*"]` to load all valid mods found in `mods/`, or specify explicit mod identifiers (e.g. `["local.mymod", "com.author.mod"]`).

---

## Documentation Suite

Read the full documentation online at **[https://lucaslhomme.github.io/CrabeLoader/](https://lucaslhomme.github.io/CrabeLoader/)**, or browse the source guides in [`docs/`](docs/):

| Document | Description |
| :--- | :--- |
| **[Mod Development Guide](docs/guides/mods.md)** | Lifecycle hooks (`onInit`, `onUpdate`, `onDraw`, `onShutdown`), Dear ImGui widgets, and event dispatching. |
| **[Skill Tree Guide](docs/guides/skilltrees.md)** | Progression tree overrides (`.lua`) and binary chunk patches (`.patch`). |
| **[Character & Figurine Guide](docs/guides/characters.md)** | Figurine resolution pipeline, custom character registration, and costume variants. |
| **[World Map & City Tools Guide](docs/guides/world_map_tools.md)** | Live world lights & sky blending, zone triggers, NavMesh patrols, VFX/events director, streamed crowds & traffic lanes, and 3D debug wireframes. |
| **[Wwise Audio Guide](docs/guides/audio_wwise.md)** | Wwise `.bnk` / `.wem` layout on PC 1.03, supported codecs, 48 MiB audio pool ceiling, and custom music streaming. |
| **[Native `.asi` Plugins](docs/guides/asi_plugins.md)** | Where `.asi` plugins load from and when, `[plugins]`, `Crabe.Plugins`, and the C plugin API (`include/sdk/crabe_plugin.h`). |
| **[Update Check & Installer](docs/guides/updates_and_installer.md)** | The launch-time update prompt (and how to disable it), `CrabeInstaller.exe` and the two files it installs, and what each sends or changes. |
| **[Engine RVA Reference](docs/rva_reference.md)** | 272 verified Relative Virtual Addresses (RVAs) in `DisneyInfinity3.exe`, organized by engine subsystem. |
| **[API Type Definitions](docs/crabe_api.def.lua)** | EmmyLua annotations providing full IntelliSense and autocomplete for IDEs. |
| **[Architecture Blueprint](docs/ARCHITECTURE_BLUEPRINT.md)** | Core architectural invariants, threading rules, and layer definitions. |

---

## Installation

Each [release](https://github.com/LucasLhomme/CrabeLoader/releases/latest) offers two ways to install. Both end with the same result, and the release also lists SHA-256 checksums (`SHA256SUMS.txt`).

### Option A: `CrabeInstaller.exe` (recommended)

Run it and follow the prompts. It finds the game in your Steam libraries (or lets you pick the folder), installs `dinput8.dll` and `CrabeLoader.asi` without renaming or modifying any game file, and creates the `mods/` folder with a short readme. Running it again updates CrabeLoader and leaves your mods and settings alone. It also moves a 1.0 install (`bink2w32.dll` + `bink2w32_orig.dll`) over, putting the game's own `bink2w32.dll` back. It never overwrites a `dinput8.dll` or a `CrabeLoader.asi` that is not CrabeLoader's (such as an `.asi` plugin loader), and if anything fails part-way it puts every file back as it was; see the [installer guide](docs/guides/updates_and_installer.md).

### Option B: manual

1. Copy the release `dinput8.dll` and `CrabeLoader.asi` into your game installation folder (e.g., `<steam-library>\steamapps\common\Disney Infinity 3.0 Gold Edition`), next to `DisneyInfinity3.exe`.
2. Copy the release zip's `mods/` folder next to them (or create an empty `mods/` folder).
3. Coming from 1.0: delete the old `bink2w32.dll`, then rename `bink2w32_orig.dll` back to `bink2w32.dll`.

Already have an ASI loader installed as `dinput8.dll` (such as Ultimate ASI Loader)? Keep it, and copy only `CrabeLoader.asi` next to `DisneyInfinity3.exe`: your ASI loader starts CrabeLoader. In that case the `.asi` plugins in the game folder, `scripts/` and `plugins/` are loaded by your ASI loader, CrabeLoader loads only the ones inside mod folders, and CrabeLoader's start time depends on your ASI loader. See [Native `.asi` Plugins](docs/guides/asi_plugins.md#other-asi-loaders).

### Here is a short video on how to install: 
https://github.com/user-attachments/assets/5da980d5-be0c-4cce-8e3c-d097bb72b340

### Uninstalling

Delete `dinput8.dll` and `CrabeLoader.asi`. No game file was changed by the install.

### Then

1. Place your mods or packages into the `mods/` directory (such as **[CrabeMenu](https://github.com/LucasLhomme/CrabeMenu)** for an interactive in-game menu).
2. Launch `DisneyInfinity3.exe`.
   * **`Insert`**: Toggle developer debug overlay and log console.
   * **`F4`**: Hot-reload all active mods.
   * **`F5`**: Toggle in-game mod menu (optional, requires **[CrabeMenu](https://github.com/LucasLhomme/CrabeMenu)**).

---

## Building from Source

### Prerequisites
* CMake ≥ 3.21
* Visual Studio 2022 (MSVC with C++23 support)
* Target Architecture: **Win32 (x86)**

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -DCRABELOADER_AS_SHARED=ON
cmake --build build --config Release
```

The loader is built as `build/Release/CrabeLoader.asi` and the bootstrap as `build/Release/dinput8.dll`. Add `-DCRABELOADER_BUILD_INSTALLER=ON` to also build `build/Release/CrabeInstaller.exe` with both files embedded.

You can also use the preset wrapper script [`scripts/build.ps1`](scripts/build.ps1) to configure, build, and copy the outputs into `Release/`.

## Repository Layout

```text
CrabeLoader/
├── src/                  <- C++23 loader, bootstrap, CLI, installer, and embedded Lua API
├── include/              <- Public headers and C plugin SDK (include/sdk/crabe_plugin.h)
├── docs/                 <- Guides, architecture blueprint, RVA/NativeDB references
│   ├── reference/
│   │   └── skilltrees/   <- Auto-generated ProgressionTable references (105 characters)
│   └── site/             <- Starlight documentation site (built & deployed via GitHub Pages)
├── examples/             <- Worked example mods and skill tree patches
│   ├── mods/             <- Reference mods (crabe_heroes/, tick_demo.lua)
│   └── skilltrees/       <- Sample .patch files and load-time patching notes
├── templates/
│   └── mod/              <- Starter mod template (packaged as mods/_template/ in releases)
├── scripts/
│   └── build.ps1         <- Preset build helper script
├── tests/                <- C++ unit tests, Lua test suite, and in-game PowerShell harnesses
└── tools/                <- Python maintenance, validation, and build helper scripts
```

## Contributing

Contributions are welcome! Please read **[CONTRIBUTING.md](CONTRIBUTING.md)** for detailed guidelines on our architecture invariants, C++23 standards, Git workflow, and submission checklist.

---

## The DIM2 Modding Ecosystem

CrabeLoader is part of the **DIM2** open-source modding suite for Disney Infinity 3.0:

| Project | Description | Link |
| :--- | :--- | :---: |
| **CrabeMenu** | Autonomous in-game mod menu (`F5`) with full gamepad and keyboard navigation. | [GitHub](https://github.com/LucasLhomme/CrabeMenu) |
| **DisneyInfinityPortal** | Physical Disney Infinity Base (Portal) support & figure progress gateway. | [GitHub](https://github.com/LucasLhomme/DisneyInfinityPortal) |
| **DisneyInfinityCreator** | Comprehensive character creation, model extraction, and modding toolkit. | [GitHub](https://github.com/LucasLhomme/DisneyInfinityCreator) |

---

## Support & Sponsor

If you find this project helpful and want to support ongoing Disney Infinity 3.0 modding, reverse-engineering, and engine tooling:

☕ **[Buy Me a Coffee](https://buymeacoffee.com/crabecrabe)** (`buymeacoffee.com/crabecrabe`)

---

## License

CrabeLoader is distributed under the terms of the **[GNU General Public License v3.0](LICENSE)**.

Copyright (C) 2026 **Lucas Lhomme ("Crabe")** and CrabeLoader contributors.

Under the additional terms permitted by section 7 of the GPLv3 (see the top of [LICENSE](LICENSE)):

- Any copy, fork or modified version must keep the copyright notice and credit the original author: *"Based on CrabeLoader by Lucas Lhomme (Crabe) - https://github.com/LucasLhomme/CrabeLoader"*.
- Modified versions must be clearly marked as such and must not be presented as the original work or misrepresent its authorship.
- The name "CrabeLoader" may not be used to promote modified versions without written permission.
- Any fork or port (including to other Disney Infinity games) published on Nexus Mods, ModDB, GameBanana, GitHub Releases or any other distribution service must credit **Lucas Lhomme (Crabe)** as the original author of CrabeLoader on its page, with a link to this repository.
- Lucas Lhomme (Crabe) keeps the copyright on all the code he wrote; it remains his work in every fork, port or modified version.
