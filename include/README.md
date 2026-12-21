# Public Headers (`include/`)

Public headers for CrabeLoader, mirroring the layer structure under [`src/`](../src/README.md), plus the external plugin SDK and vendored third-party headers.

| Directory | Mirrors / Role |
| --- | --- |
| `application/` | Mirrors `src/application/` (`loader/`, `scripting/`, `plugins/`, `updates/`), plus generated `embedded_api.hpp`. |
| `bootstrap/` | Mirrors `src/bootstrap/` (`load_loader.hpp`). |
| `cli/` | Mirrors `src/cli/`, plus generated `embedded_api_def.hpp`. |
| `domain/` | Mirrors `src/domain/` (`mods/`, `runtime/`), plus `game_profile.hpp` kept flat to match `src/domain/game_profile.cpp`. |
| `infrastructure/` | Mirrors `src/infrastructure/` (`diagnostics/`, `engine/`, `hooking/`, `patch/`, `runtime/`, `scripting/`, `vfs/`). |
| `installer/` | Mirrors `src/installer/` (`game_installer.hpp`, `install_plan.hpp`, `sha256.hpp`, `steam_locator.hpp`). |
| `presentation/` | Mirrors `src/presentation/` (`render/`, `input/`), including header-only `input/wheel_counter.hpp`. |
| `sdk/` | Standalone C plugin ABI header (`crabe_plugin.h`) distributed to native `.asi` plugin authors. |
| `shared/` | Mirrors `src/shared/`, plus header-only `build_info.hpp`, `hash_key.hpp`, and CMake-generated `version.hpp`. |
| `third_party/` | Vendored upstream headers excluded from project header checks. |

Notes:
- `include/application/embedded_api.hpp`, `include/cli/embedded_api_def.hpp`, and `include/shared/version.hpp` are generated at build time; edit their sources or templates instead.
