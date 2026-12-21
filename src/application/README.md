# Application Layer (`src/application/`)

Use-case orchestration coordinating domain rules, Lua scripting, native plugin hosting, and launch-time updates. Public headers mirror this layout under `include/application/`.

| Subdirectory | Responsibility |
| --- | --- |
| `loader/` | Main loader lifecycle (`loader.cpp`), script chunk patching (`loader_content.cpp`), and mod discovery/hot-reload management (`mod_manager.cpp`). |
| `scripting/` | Lua 5.1 runtime hosting (`lua_runtime.cpp`), C++ native bindings (`lua_natives.cpp`), and Gateway figure registry orchestration (`gateway.cpp`). |
| `plugins/` | C plugin ABI implementation (`plugin_api.cpp`) and native `.asi` plugin host lifecycle (`plugin_host.cpp`). |
| `updates/` | Launch-time update check orchestration (`update_checker.cpp`) and browser/prompt handoff (`update_launcher.cpp`). |

Notes:
- `include/application/embedded_api.hpp` is generated at build time by `tools/embed_api.py` and intentionally remains at the layer root.
- `loader/loader_content.cpp`, `scripting/lua_natives.cpp`, and `plugins/plugin_host.cpp` have no matching headers in `include/application/`.
