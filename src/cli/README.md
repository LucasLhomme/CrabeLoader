# CLI Layer (`src/cli/`)

Standalone offline developer tool (`crabe-cli`) for mod authors. Links only `domain/` and `shared/` (no Win32, Direct3D, Dear ImGui, or Lua runtime). Public headers mirror this directory under `include/cli/`.

| File | Responsibility |
| --- | --- |
| `main.cpp` | Command dispatcher and usage output (`new-mod`, `validate`, `resolve`, `check-api`). |
| `mod_scaffold.cpp` | Implements `new-mod` scaffolding into an empty target directory. |
| `validate_command.cpp` | Implements `validate` on-disk checks beyond `ModManifest::parse`. |
| `resolve_command.cpp` | Implements `resolve` using `crabe::domain::assignModIds` and the dependency resolver. |
| `check_api.cpp` | Implements `check-api` edit-distance and shadowing checks against `docs/crabe_api.def.lua`. |
| `lua_call_scan.cpp` | Lexical Lua scanner extracting dotted call sites for `check-api`. |

Note: `include/cli/embedded_api_def.hpp` is generated at build time by `tools/embed_api_def.py`.
