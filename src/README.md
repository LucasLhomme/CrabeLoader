# Source Tree (`src/`)

Implementation files for CrabeLoader, organized by architectural layer. Public headers mirror this layout under `include/` unless noted below.

| Layer | Responsibility |
| --- | --- |
| [`api/`](api/README.md) | Numbered Lua 5.1 runtime modules (`00..39`, 38 modules) embedded into `include/application/embedded_api.hpp` by `tools/embed_api.py`. |
| [`application/`](application/README.md) | Mod loading, Lua scripting runtime, native `.asi` plugin hosting, and launch-time update orchestration. |
| [`bootstrap/`](bootstrap/README.md) | Thin `dinput8.dll` proxy that forwards DirectInput and starts `CrabeLoader.asi` at the game entry point. |
| [`cli/`](cli/README.md) | Offline `crabe-cli` developer tool (`new-mod`, `validate`, `resolve`, `check-api`). |
| [`domain/`](domain/README.md) | Pure domain models and rules: mod manifests, SemVer, dependency resolution, configuration, plugin rules, update state, and game profiles. |
| [`infrastructure/`](infrastructure/README.md) | Low-level engine bindings, hooking, Lua/Script VM interop, VFS overrides, binary patches, diagnostics, and OS/network runtime services. |
| [`installer/`](installer/README.md) | Standalone `CrabeInstaller.exe` Win32 installer, Steam locator, SHA-256 verifier, and rollback-safe file planner. |
| [`presentation/`](presentation/README.md) | DirectX 11 render hook, Dear ImGui overlay, draw buffer, texture cache, and keyboard/mouse/gamepad input hooking and remapping. |
| [`shared/`](shared/README.md) | Cross-layer primitives with no upward dependencies: logger, version checks, keybind names, and loader binary markers. |

Top-level files:
- `main.cpp` — `CrabeLoader.asi` DLL entry point and bootstrap export.
- `version.rc.in` — Version resource template stamped into `src/version.rc` by CMake.
