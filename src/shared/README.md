# Shared Layer (`src/shared/`)

Low-level utilities shared across layers with no upward dependencies on `domain/`, `application/`, `infrastructure/`, or `presentation/`. Public headers mirror this directory under `include/shared/`.

| File | Responsibility |
| --- | --- |
| `logger.cpp` | Leveled file logging and in-memory ring buffer consumed by the overlay. |
| `version.cpp` | Lightweight version check for `minLoaderVersion` (intentionally independent of `domain/mods/semver.cpp`). |
| `keybind_names.cpp` | Case-insensitive mapping from config key names to Win32 virtual-key codes. |
| `loader_marker.cpp` | Byte-level version-resource marker matcher shared by the loader, bootstrap, and installer. |

Additional header-only entries in `include/shared/`: `build_info.hpp`, `hash_key.hpp`, and CMake-generated `version.hpp` (from `version.hpp.in`).
