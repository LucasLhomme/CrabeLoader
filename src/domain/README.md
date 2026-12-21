# Domain Layer (`src/domain/`)

Core types, rules, and parsers independent of Dear ImGui, DirectX, and hooking backends. Public headers mirror this layout under `include/domain/`.

| Entry | Responsibility |
| --- | --- |
| `mods/` | Mod identity (`mod_id`), entry discovery (`mod_entry`), manifest parsing (`mod_manifest`), SemVer (`semver`), topological dependency resolution (`dependency_resolver`), and reload generation tracking (`reload_generation`). |
| `runtime/` | Loader configuration parsing (`config`), `.asi` plugin discovery/filtering rules (`asi_plugins`), and update-check decision logic (`update_check`). |
| `game_profile.{hpp,cpp}` | Supported executable build metadata and verified RVA/patch-site tables. |

Notes:
- `game_profile.cpp` and `game_profile.hpp` intentionally stay directly under `src/domain/` and `include/domain/` because `tools/verify_rvas.py:35` hardcodes `src/domain/game_profile.cpp`.
- Files in `mods/` and `runtime/` remain under the `crabe::domain` namespace; moving them into subdirectories does not change the C++ API or ABI.
