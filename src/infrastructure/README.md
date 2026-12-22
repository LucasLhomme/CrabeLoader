# Infrastructure Layer (`src/infrastructure/`)

Low-level platform, hooking, engine interop, virtual filesystem, diagnostics, and runtime subsystems for CrabeLoader. Public headers mirror this exact layout under `include/infrastructure/`.

| Subdirectory | Responsibility |
| --- | --- |
| `engine/` | Engine-specific bindings, guards, and probes (`engine_guard`, actors, asset loader, avatar, free camera, gateway, kinematics, lights, Meridian, resolution, script calls, shaders, sky, startup, and game profile detection). |
| `hooking/` | Memory manipulation, inline hooking primitives, MinHook backend, hook registry, code caves, entry-point hooks, window message hooks, and the test fake backend header. |
| `scripting/` | Lua 5.1 symbol resolution and invocation helpers alongside engine script VM calls and native registration. |
| `vfs/` | Virtual filesystem override manager and file-loading hooks. |
| `patch/` | Self-contained native engine patches (bone palette, borderless window, keybinds, purecall watcher, resolution presets, and Wwise music). |
| `diagnostics/` | Crash handling, stack/minidump reporting, and runtime telemetry monitoring. |
| `runtime/` | Loader instance tracking, ASI plugin loading, DLL proxy forwarding header, HTTP redirect rules/hooks, and update service clients. |

Notes:
- Headers remain under the `crabe::infrastructure` namespace; this layout groups files by responsibility without changing the C++ API or ABI.
- Header-only entries exist in `hooking/` (`fake_hook_backend.hpp`) and `runtime/` (`proxy.hpp`).
- `engine/game_profile_detect.cpp` has no matching header inside `include/infrastructure/engine/`.
