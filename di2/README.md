# CrabeLoader — Disney Infinity 2.0 Gold prototype

Source for the local **v0.25** prototype. This is an experimental Win32 port, not a full replacement for CrabeLoader 3.0. The sibling `../3.0` source remains separate.

## Current features

- Windows asset VFS: read files and archives directly from accepted mods' `assets` folders, with deterministic precedence, ANSI/Unicode hooks and F5 conflict diagnostics. See [VFS scope and limitations](docs/vfs.md). The measured engine hook now serves loose `.mtb` and `.tbody` members; materials require `allowLooseMaterials: true` in their provider manifest.

- Measured DI2 executable identity and Lua candidate fingerprints; working Lua protected execution and stack restoration.
- Intro skip, optional manifest mods, dependency ordering, explicit game compatibility and enable/disable settings.
- Direct3D 9 ImGui backend, queued Lua console and the existing CrabeLoader widget bindings/draw-buffer replay. Lua stays on the script thread.
- F5 overlay visibility, F6 menu/game mouse mode with UI still visible, F10 timestamped PNG screenshots.
- Resumable Lua API inventories and a captured function-name inventory under `research`.
- Separate optional CrabeMenu compatibility preview under `mods/crabemenu`: Sparks, roster switching, level-up, experimental health tracking/God Mode/refill and opt-in one-shot damage.

User testing confirmed the overlay, Lua UI/console, mouse controls, player options and health/God Mode baseline. PNG screenshots and one-shot damage passed local native tests; one-shot gameplay verification was confirmed by the user. Unsupported menu categories remain visibly pending. Full VFS, full CrabeMenu parity, production lifecycle/sandbox behavior and 3.0 mod compatibility are not claimed.

Mod-defined roster declarations and the included diagnostic mod are documented in [docs/characters.md](docs/characters.md). Stealth is also staged in this version; full hit-knockdown immunity remains under research.

The optional `mods/di2_captain_marvel` adds an experimental player route using shipped assets. It requires the new `luaPatches` startup support; read its README before testing.

## Build

Requires CMake 3.21+, Visual Studio 2022 C++/Windows SDK, and **Win32**. The code contains x86 assembly. Dependency source versions match the 3.0 build: ImGui 1.90.9, MinHook 1.3.3, nlohmann/json 3.11.3, plus Lua 5.1 sources for tests.

Point `CRABE_DI2_DEPENDENCY_ROOT` at an existing source cache containing these directories:

```
_deps/
  imgui-src/
  minhook-src/
  nlohmann_json-src/
  lua51-src/           # needed when tests are enabled
```

The build compiles its own libraries from those sources and performs **no automatic downloads**. It does not depend on prebuilt libraries or the original developer's absolute paths.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -DCRABE_DI2_DEPENDENCY_ROOT="C:/path/to/_deps"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Use `-DCRABE_DI2_BUILD_TESTS=OFF` if building the ASI without the Lua test dependency. Output: `build/Release/CrabeLoader.asi`.

Generated Lua headers are included in this snapshot. After editing `inventory.lua` or `ui_runtime.lua` / `virtualreader.lua`, run `python embed_inventory.py` or `python embed_ui.py` respectively, then rebuild.

## Installation and testing

Close the game and back up its existing loader files before replacing `CrabeLoader.asi`. This ASI expects the CrabeLoader `dinput8.dll` bootstrap built from the sibling 3.0 project; the bootstrap binary is not included here. Only the measured DI2 Gold build (PE timestamp `0x58544921`, image size `0x0184D000`) is supported by this prototype.

Copy `mods/crabemenu` to the game's `mods` directory separately. It is optional: remove it or set `enabled: false` in its manifest and restart. The UI demo is also optional and disabled by default. Do not install existing 3.0 mods into the prototype without adapting them.

Health cheats are disabled until explicitly requested. HUD-based player-health identity remains a heuristic. One-shot hits affect non-hero health targets, including allies and objects. Current health effects reset on known mod character swaps and gameplay-state registration. DirectInput gameplay suppression remains intentionally unimplemented; F6 changes mouse behavior instead.

## Layout and attribution

`probe.cpp` currently combines bootstrap, Lua scheduling, console and mod coordination. `d3d9_backend.*`, `screenshot.*`, `mod_catalog.*`, and `health_cheats.*` hold native support. `di2_lua_bridge.hpp` adapts measured Lua pointers to the reused UI binding interface.

`upstream/` snapshots CrabeLoader's existing draw buffer and ImGui bindings, retaining author attribution. The binding copy changes only its Lua adapter include and error-reporting call. CrabeLoader and these adaptations are under the repository's GPL-3.0 license; see LICENSE. Original CrabeMenu is by Lucas Lhomme; this preview currently reimplements a limited compatibility UI rather than copying all its 3.0 modules.

`tools/local/` preserves historical development scripts with machine-specific paths and workspace assumptions. They are **not portable installers**, are not called by CMake, and should be reviewed before use. Source extraction, dumps, game bytecode, logs, binaries, backups and generated build trees are not included.

The Où est le bœuf proposal is saved for later; completing the CrabeLoader 2.0 port remains the priority.

## Audio browser and optional character audio profiles

The Audio tab can list FMOD bank references, observe sound-file opens and audition raw samples. Menu mode now captures DirectInput keyboard/mouse reads. See [Audio browser](docs/audio-browser.md).

Opt-in audioAliases manifests allow a custom audio filename to borrow an existing native metadata profile for the admission check while retaining its own file path. The new separate Clu route is experimental. The [manual audio-editing guide](docs/audio-porting-manual.md) records both that route and the proven shared-slot method, file formats, transforms, native addresses, validation and rollback. The source Clu audio template is disabled until generated assets are supplied.
