# Changelog

All notable changes to CrabeLoader are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added
- **World light groups & behaviors (`33_lights.lua`, `EngineLights`):** `Game.SetWorldLightGroupIntensity`, `SetWorldLightGroupColor`, `SetWorldLightGroupFalloff` and `Game.SetLightBehaviorLevel` drive `g_LightingMgr` light groups and light behavior levels live.
- **Play menu worlds (`40_playmenu.lua`):** `Game.AddPlayMenuWorld`, `AddPlayMenuEntry`, `RemovePlayMenuWorld`, `ClearPlayMenuWorlds` and `ListPlayMenuWorlds` add custom worlds and action rows to the Play / Toy Box world list.
- **Menu buttons & submenus (`41_menus.lua`):** `Game.AddMenuButton`, `AddPauseMenuButton`, `AddSettingsMenuButton` and `RemoveMenuButton` add buttons, LEFT/RIGHT choice rows and in-place submenus (with Back) to the pause menu, the Options menu or any `BuildList` screen.
- **Toy Box store pages (`42_store.lua`):** `Game.AddStorePage`, `RemoveStorePage` and `IsStoreItemOwned` add mod pages and items to the Toy Box store, with spark purchases, `onBuy` callbacks and optional `owned` / `locked` state.

### Fixed
- **`Crabe.Settings`:** saved original handlers now live in a side table keyed by class, so a subclass (e.g. the title-screen `SettingsMenu`) no longer reads its parent's saved `BuildList` through `__index`; added `Crabe.Settings.removeOption`, submenus with Back/cancel, and `after` anchors.

## [1.2.0] - 2026-12-22

### Added
- **World, Map Creation & City Simulation Toolkit (`src/api/33_lights.lua`..`39_traffic.lua`):**
  - **Live World Lights & Sky Blending (`33_lights.lua`, `EngineLights`):** inspect and mutate `Renderer::Light` intensity, sRGB/linear color, and falloff in real time without map reloads (`Game.GetWorldLightInfo`, `SetWorldPointLightIntensity`, `SetWorldLightColor`, `SetWorldLightFalloff`, `ApplyLightPreset`), and smoothly blend sky realms (`Game.SetSkyBlend`, `BlendToSky`, `CancelSkyBlend`).
  - **Declarative Zone Triggers & Transitions (`34_zones.lua`):** sphere and AABB triggers (`Game.AddZoneTrigger`, `TeleportWithFade`) with fullscreen fades, sky/light presets, and persisted cross-level spawn coordinates.
  - **NavMesh, Locomotion & Patrols (`35_navigation.lua`):** guarded `UseNavMesh_*` and movement Script VM wrappers (`Game.MoveActorTo`, `StartPatrol`, `NavMesh*`, `MoveToPoint`, `LocomotionMoveToPoint`, `PathFollowing*`).
  - **Particles/VFX & World Event Director (`36_events_director.lua`):** particle emitter lifecycle wrappers (`Game.SpawnParticle`, `SpawnParticleEmitter`, `SpawnParticleOnActor`, `DestroyParticle`), Combat/EnvInfo/Spline helpers, and a proximity-triggered event state machine (`Game.RegisterWorldEvent`).
  - **Distance-Streamed Pedestrian Crowds (`38_crowd.lua`):** virtual sidewalk route simulation, time-sliced updates, actor handle pooling/recycling, and configurable global active actor cap (`Game.RegisterCrowdGroup`, default 30 active).
  - **City Vehicle Traffic Lanes & Driver Mount/Dismount (`39_traffic.lua`):** distance-streamed vehicle lanes (`Game.RegisterTrafficLane`) with C1 quadratic Bezier corner fillets, turn-rate steering, kinematic/velocity driving, `Vehicle_*` / `BulletVehicle_*` / `TrafficActor_Recycle` / `SendMessageToActor*` wrappers, and actor mount/force-dismount (`Game.MountDriverToVehicle`, `Game.DismountDriverFromVehicle` via native `AiAvatarDriver` `ForceDismountHash` `0x5D6`).
- **Real-Time 3D World-Space Debug Renderer & Map Debug Suite (`DrawBuffer`, `37_debug.lua`):**
  - **Present-time 3D `DrawBuffer` primitives:** `Crabe.ImGui.DrawLine3D`, `DrawMarker3D`, `DrawSphere3D`, and `DrawBox3D` project world coordinates directly on the render thread during `Present` using the live camera `ViewProj` matrix for zero-frame-lag overlays, alongside `Crabe.Camera.WorldToScreen` / `WorldToScreenNormalized`.
  - **Modular `Crabe.Debug` inspector (`Dev / Map Debug`):** interactive ImGui debug window with saved waypoints, live sky/light watches, actor spawning and despawning (`Game.KillActor`), and auto-registered `Zones`, `Events`, `Nav`, `Crowd`, and `Traffic` tabs.
- **Plugin API v3:** extended lifecycle and runtime callbacks for native `.asi` plugins.
- **Early VFS bootstrap & `OpenGenieFile` hook:** priority-0 loose asset redirection initialized before game startup.
- **Script VM `ScriptCall` & `HashKey`:** clean native invocation helpers, hash utilities, and actor-scoped invocation (`Crabe._callNativeForActor`) binding owner handles at `ScriptFrame+0x34`.
- **Engine patches:** Wwise music stream starvation fix (`[audio].fix_music_streams`), 256-bone palette widening (`[render].fix_bone_palette`), and opt-in CRT `_purecall` (R6025) caller watcher (`[fixes].watch_purecall`).
- **CLI & developer tooling:** `crabe-cli validate` support for VFS/`.asi`/`.ini` mods, Steam manifest verification, clean-install sandbox helper, asset validator, `.DCT` converter, symbol indexer, log summary tool, and headless QA runner.
- **Repository & CI standards:** added `.clang-format`, `.editorconfig`, `.gitattributes`, `.clang-tidy` / `scripts/lint.py` (Ninja x86 `lint` preset), and full CTest execution in GitHub Actions (24/24 CTest suites, 172/172 Lua unit tests).

### Changed
- **Portal & multiplayer extracted:** removed physical portal and multiplayer subsystems from core CrabeLoader so they can live in dedicated standalone `.asi` plugin projects.
- **Repository reorganization:** grouped infrastructure headers/sources into 7 subdirectories, moved root samples and docs site into `examples/`, `templates/`, `scripts/`, and `docs/site/`, added layer READMEs, and synced documentation with the codebase.
- **C++23 modularity, RAII & Lua API unification:** extracted shared text, Win32, mod discovery, profile check, and test harness helpers plus a `crabe_add_test_target` CMake macro; introduced `RvaDetour`, `SubsystemRegistry`, and `EngineGuard` for deterministic reverse-order shutdown and guarded engine access; unified table-driven Lua/ImGui C++ marshaling and shared `00b_api_util.lua` spatial/pool helpers across all 38 embedded Lua API modules; split `crash_reporter.cpp` into `crash_sink` and `crash_stackwalk`; decomposed oversized loader, dependency resolver, draw buffer, and render hook functions.

### Fixed
- **Script VM owner context & native ABIs:** bound actor owner handle at `ScriptFrame+0x34` for component-scoped natives and aligned `UseNavMesh_*`, `MoveToPoint`, `ParticleEmitter_Create`, `Combat`, and `EnvInfo` stack/pop ABIs.
- **Core tick persistence & ImGui click consumption:** preserved core subsystem `Game.onTick` pumps across `F4` mod hot-reloads, ensured queued `DrawBuffer` ImGui button clicks are consumed once per press, and validated sky realm assets on disk before invoking `LoadSkyDome` / `BlendToSky`.
- **Crash reporter:** moved report and minidump writing from first-chance VEH to `SetUnhandledExceptionFilter` to eliminate false reports from handled exceptions, and enriched reports with thread roles, hook ownership, and module/stack context.
- **Lua hook order:** ensured `LuaCall` installs before `.asi` plugins can claim `lua_pcall`, failing loudly instead of silently masking hook failures.
- **`patchNamedChunk`:** fixed case handling and stopped overwriting previously armed chunk patch rules.
- **Custom character SKUs:** fixed `skuForName` breaking `Game.CHARACTER_ROSTER` lookups and aligned custom character SKU allocation with `IGPGameFlow::GetIGPType`.
- **Hook registry attribution:** expanded attribution capacity beyond 64 hooks.
- **Engine stability:** added missing controller lock in `loadlevel` and hardened `Memory::isReadable` with SEH guards.
- **CLI validation & docs:** fixed content-only VFS and `.asi` mod validation in `crabe-cli`, corrected verified RVA reference offsets/counts, and documented Wwise/PC 1.03 pitfalls.

## [1.1.1] - 2026-12-21

### Added
- Plugin API v2: `onPresent` and `onBeforeResize` let an `.asi` plugin render on the game's swap chain, before the overlay, without hooking `Present`.
- Script VM bridge: `Crabe.callNative` can invoke Script VM natives directly from Lua.
- Gateway: injected figures can declare `GatewayPlayset`, `GatewayPackage`, and `GatewayDisplayName`.
- Loose asset overrides: support loose `.mtb` material files and prefer loose files over packed archives.
- Documentation: Engine RVA reference (`docs/rva_reference.md`), online docs links, playset & DataMap architecture guide, and expanded `nativedb.md`.

### Fixed
- Built-in Options and Video settings could be missing on first open: they now initialize once the native callbacks exist, and also hook the game's lowercase chunk paths.
- The bindings rows identify the settings screen by class instead of the world name, and an already-built Options list gets them on the next check.
- Portal: keep at most two unanswered requests in flight to the base.
- Character pipeline: resolve output paths before writing the mod.

## [1.1.0] - 2026-10-16

### Added
- **Physical Disney Infinity Base (Portal) Support & Engine Gateway:** Complete USB base subsystem (`src/infrastructure/portal/`) supporting Xbox One (WinUSB + GIP security handshake), Xbox 360 (WinUSB), and HID bases (PS3, PS4, Wii, Wii U, PC). Includes background figure polling, per-figure encryption/decryption, RGB LED control, and safe double-buffered progression writes with read-back. The `Crabe.Portal` Lua API exposes portal status, LED controls, and figure placement events, while `Crabe.Gateway` bridges real RFID UIDs directly into the engine's figure registry for console-style per-figure progression.
- **In-Game Key Bindings (Built-in Native Patch):** Restores the vanilla controls configuration menu under **Options › Controls** for both Keyboard/Mouse and Gamepad/Controller, with real game glyphs (`cbi_*`). Built directly into `CrabeLoader.asi` without requiring loose files in `mods/`. Players can capture, swap, and reset inputs on the fly; configurations are saved to `Crabe/keybinds.json` and restored at launch. Includes the new `Crabe.Input.isKeyDown` native query.
- **`CrabeLoader.asi` + `dinput8.dll` Bootstrap Architecture:** The loader now builds as `CrabeLoader.asi`, initiated by a lightweight proxy bootstrap `dinput8.dll`. At the game's entry point, before any game logic executes, the bootstrap restores original bytes, loads `CrabeLoader.asi`, and calls its bootstrap export. Compatible with third-party ASI loaders (e.g. Ultimate ASI Loader) by installing `CrabeLoader.asi` standalone.
- **Native `.asi` Plugin Loader & C Plugin API:** Loads 32-bit `.asi` plugins from the game folder, `scripts/`, `plugins/`, and enabled mod directories prior to game initialization. Includes a public C SDK header (`include/sdk/crabe_plugin.h`) enabling native plugins to log under their own prefix, install hooks via `HookRegistry`, queue Lua code, and exchange key-value data with Lua mods through `Crabe.Plugins.get` / `Crabe.Plugins.set`.
- **Dynamic Build Fingerprint & Versioning:** Builds are stamped with a descriptive label (`1.1.0-dev.<YYYYMMDD>.<HHMM>+<commit>`), surfaced in `loader.log`, overlay titles, crash dumps, and via `Crabe.versionFull` / `Crabe.buildCommit`. Release builds stamped via `-DCRABELOADER_RELEASE_BUILD=ON` resolve cleanly to `1.1.0`.
- **Zero-Touch Loose Texture Overrides:** `.tbody` textures dropped into `mods/<mod>/textures/` dynamically replace vanilla archive textures by hash without requiring `.zip` repacking, handled directly inside `EngineAssetLoader` using the engine's allocator.
- **Automated Documentation Website (Astro Starlight & GitHub Pages):** Deployed documentation website featuring full-text search, dark obsidian aesthetics, automatic generation of Lua API pages from `crabe_api.def.lua`, and GitHub Actions CI/CD deployment.
- **Comprehensive Modder How-To Guides Suite:** Ten in-depth technical guides covering playable character creation pipelines (`build_character.py`), asset replacement, custom enemy/boss creation (`RadahnPrime` archetype inheritance), event bus, lifecycle engine, coroutines, freecam, spawners, weapons, and 2D ImGui drawing.
- **Native C++23 Settings & Engine Patches (`patch/`):** Display resolution presets (from 640x480 up to 8K UHD), borderless window mode toggle, frame rate limiter options, and full in-game keyboard/controller rebinding are now implemented in pure compiled C++23 (`src/infrastructure/patch/`) through `PatchResolution`, `PatchBorderless`, and `PatchKeybind`. Input capture, dynamic swapping, `Crabe/keybinds.json` serialization, resolution deduplication, and `RenderHook` synchronization run natively in C++ using direct Lua C callbacks, eliminating the need for standalone Lua mod files in `mods/`.

- **Per-Actor Move Speed & Play Set Resume:** `Game.SetActorSpeedScale` / `Game.ActorSpeedScale` scale one actor's movement speed (the engine's cumulative speed multiplier, signature-checked against the executable), so the player can run faster without speeding up the whole game. `Game.ContinuePlayset` / `Game.CanContinuePlayset` expose the pause menu's own load path, which resumes a Play Set save instead of restarting it. `Game.GetSkillPoints` / `Game.RespecAvatar` read and refund skill tree points, and `Game.SetAvatarLevel` sets the avatar to an absolute level (down as well as up) through the engine's own level-up path.

- **Startup Logo Skip (`[startup] skipLogos`):** Skips the Avalanche, Disney, Lucasfilm, and Marvel startup logo videos at launch via a native C++23 patch on `PlayStartupFMVS()`, jumping straight to the start screen. Configured in `crabe.toml` under `[startup]`.

### Fixed
- **`Crabe.Input.clearRemap()` with no device left mouse remaps in place:** the native read the missing device as the keyboard, so a mod that remapped mouse buttons (CrabeMenu's "lock in-game controls") left them dropped after closing. The wrapper now clears every device when none is given.
- **Keys typed in other applications reached mods:** `Crabe._keyDown` and the pad state are read only while a window of the game has the foreground.

### Changed
- **Modern CMake `FetchContent` Integration:** Upstream third-party dependencies (`nlohmann/json` v3.11.3, `toml++` v3.4.0, `MinHook` v1.3.3, `Dear ImGui` v1.90.9, `Lua 5.1.5`) are now fetched and built automatically via CMake `FetchContent` with strict SHA-256 validation.
- **Codebase Comments Standardization:** Enforced a clean modern C++ standard across all 213 files: maximum 3 physical lines per function comment directly above declarations/definitions, zero inline comments inside function bodies, and zero comments on types, members, enums, macros, or constants. Verified by `tools/check_headers.py`.
- **Proxy Header Relocation:** Relocated Bink export forwarding definitions to `include/infrastructure/proxy.hpp` and provided zero-cost in-build compatibility shims (`include_shims`).
- **Installer Upgrades (`CrabeInstaller.exe`):** Rewritten installer embedding both `CrabeLoader.asi` and `dinput8.dll`, supporting fresh installs, updates, migration from 1.0 (restoring original `bink2w32.dll`), safe staging with SHA-256 verification, and automatic rollback on failure.

### Removed
- **Vendored Third-Party Source Trees:** Purged 53,236 lines of vendored code (`include/imgui`, `include/minhook`, `src/minhook`) from the repository in favor of CMake `FetchContent`.

### Fixed
- **DirectInput Gameplay Locking & Input Capture:** Implemented `DirectInputHook::setCaptured` and `Crabe.Input.captureDirectInput` (`Crabe._setDirectInputCaptured`), blanking `IDirectInputDevice8` keyboard state, mouse state, and buffered events when gameplay controls are captured. Fixes player character and camera continuing to move while navigating menus like CrabeMenu.
- **In-Game Keybinds Menu Container Isolation:** Restricted native keybinding rows (`Keyboard and mouse bindings`, `Controller bindings`) to `SettingsMenu` in the frontend main menu, preventing unparented and broken `SettingsExtras` screens from mounting inside the in-game pause menu (`InGameSettingsMenu`).
- **Alt-Tab Freeze During Level Loads:** Hooked `ShowWindow` to refuse minimize requests non-blockingly using `ShowWindowAsync` and query visibility without synchronous cross-thread Win32 calls, eliminating the deadlock between the main Scaleform thread and the DirectX render thread.
- **Settings Screen Injector Reliability:** Replaced short-lived timer polling with a permanent background poller ensuring video settings options ("Borderless Window", "Frame Rate Limit") reliably mount in the game's menus across all sessions.
- **True Unlimited Frame Rate:** Present calls with interval 0 when uncapped or exceeding refresh rate, preventing vsync locks at high refresh rates.
- **Borderless Window Mode Application:** Fixed missing `SetFullscreenState` hook installation so configured display modes apply reliably from startup.
- **Overlay Windowed Mode Coordinates:** ImGui coordinates now map accurately to back-buffer pixels regardless of client window scale.
- **Alt+Enter Debouncing:** Eliminated rapid toggle loops while Alt+Enter is held and restricted config writes to explicit mode changes.
- **Escape & Back Navigation Unblocking Across Playset & Character Selection:** Neutralized Disney's PC "Onboard Tutorial" state checks (`UI_IsOnboardTutorialActive` and `UI_ShouldOnboardTutorialRestrictInput`) that silently swallowed the Escape / Cancel key (`KeyMap.GN_LST_CANCEL`) in `PlaysetListWin32`, `MenuBase` (`PlaysetSelectMenu`, `GameLoad`), and `VirtualReaderPC_Loadout` / `VirtualReaderPC_GridCharacter`. Restored proper parent menu refocusing upon canceling character loadout.
- **MSVC Multi-Processor Compilation:** Enabled `/MP` in CMake configuration for MSVC, speeding up full rebuild times by compiling translation units concurrently across all available CPU cores.

## [1.0.0] - 2026-10-01

### Added
- **Update Check:** At launch CrabeLoader asks GitHub for the latest release and, if a newer stable one exists, shows a native Yes/No box that opens the releases page. Never blocks the game, asks again only at the next launch, and can be disabled with `[updates] check = false` in `crabe.toml`.
- **`CrabeInstaller.exe`:** One-click installer (native folder picker, Steam detection, `bink2w32.dll` proxying with the original kept as `bink2w32_orig.dll`, `mods/` folder and `README.txt`). It identifies the real original by SHA-256 and refuses to touch anything it does not recognise. Built with `-DCRABELOADER_BUILD_INSTALLER=ON`.
- **`Crabe.Settings` API:** Allows mods to inject custom toggle and selection options into the game's native settings menus.
- **Borderless Window Mode:** Full borderless window support with instant Alt+Tab transitions and background FPS throttling (30 FPS) when unfocused.
- **Configuration Engine (`crabe.toml`):** Dedicated TOML configuration file supporting display settings, keybinding rebinding, profile management, and fault quarantine.
- **Mod Manifest Support (`mod.json`):** Semantic versioning (`SemVer`), range constraints, and automatic topological dependency resolution.
- **Game Profile & PE Identifier:** Runtime PE header validation and fingerprinting for Disney Infinity 3.0 Gold Edition builds.
- **SEH Crash Reporter:** Hardware-level exception handling generating Windows minidumps and module+RVA callstack traces.
- **CLI Tooling (`crabe-cli`):** Offline utility for scaffolding, validating manifests, and checking Lua API usages.
- **Hardware Virtual Reader API:** Native Lua runtime bindings for emulating physical Disney Infinity RFID base portals, figures, and discs.

### Changed
- **Architecture Modernization:** Unified codebase under C++23 standards, strict RAII ownership, and the root `crabe::` namespace.
- **Naming Conventions:** Standardized source file and header names to lowercase `snake_case`.
- **Mod Lifecycle:** Mod subscriptions and lifecycle hooks are now explicitly tracked and revoked on reload.

### Fixed
- **IP Addresses in `loader.log`:** The multiplayer module no longer writes the player's local or public IP address, or a Direct Connect target address, to the log. Logs can now be shared in bug reports without editing them first.
- **Settings Screen Race Condition:** Resolved timing issue where game options menu would render blank when injecting options.
- **Multi-State Mod Reload (F4):** Ensured mod reloads are properly dispatched across all active engine Lua states.
- **Hook Registry Safety:** Prevented hook collisions and attributed memory hook ownership.
