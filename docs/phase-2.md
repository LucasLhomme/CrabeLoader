# Phase 2 — Native profile foundation

This incremental source release preserves the existing DI1 backend and entry points. DI2 and DI3 remain disabled. No new hooks are installed.

## Changes
- `src/engine/profiles.hpp`: single executable identity table, backend/VAO availability and checked RVA arithmetic. Arithmetic does not validate mapped pages or instruction bytes.
- `src/engine/di1/assets.hpp`: migrated existing asset RVAs, completion fields and exact native ABI aliases. Existing hook signatures, call-site checks and behavior remain in the original implementation.
- `src/engine/di1/display.hpp`: migrated named display/input RVAs from engine.cpp. Other feature-specific offsets and validation remain in their original modules.
- `src/engine/di2`: asset addresses and original signature byte arrays from 2.0.zip, plus typed ABI from engine_assets.hpp. Original DI2 signature matcher skips relocated bytes 9–12 of the load signature; preserve that behavior when integrating.
- `src/engine/di3`: asset addresses from domain/game_profile.cpp and ABI from infrastructure/engine_asset_loader.cpp in 3.0 src.zip. These are research declarations, not enabled bindings.
- Shared identity table consumed by loader detection and DI1 build validation. Existing filename, PE machine and magic checks retained.

## Verification
Portable CMake build and CTest passed (one executable, 15 compile-time assertions). Windows MSVC x86 build and game regression tests not run. No native address was newly reverse engineered or runtime verified.

Windows validation (from Developer PowerShell):
```
cmake -S . -B build -A Win32
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
Portable validation:
```
cmake -S . -B build-profiles -DCRABELOADER_PROFILE_TESTS_ONLY=ON
cmake --build build-profiles
ctest --test-dir build-profiles --output-on-failure
```

## Remaining work
This is a partial Phase 2 foundation, not a completed unified engine abstraction. A callable backend interface, shared hook lifecycle, remaining DI1 address/structure migration and full DI2/DI3 integration are pending. Do not use the profile declarations as permission to invoke native functions. DI3 complete project headers/build configuration are needed. VAO archive-qualified lookup/read functions are unresolved for all games. Keep existing mods and startup ordering unchanged during integration. No Catalyst package changes.
