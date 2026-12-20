# Phase 4 — DI3 integration candidate

Baseline: user-tested CrabeLoaderUnified-Phase3(1).zip. DI3 donor: 3.0.zip (version 1.1.0).

## Build (Visual Studio Developer PowerShell, fresh build directory)

```powershell
cmake -S . -B build-phase4 -A Win32 -DCRABELOADER_ENABLE_DI2=ON -DCRABELOADER_ENABLE_DI3=ON -DCRABELOADER_LUA_TESTS=OFF
cmake --build build-phase4 --config Release
ctest --test-dir build-phase4 -C Release --output-on-failure
```

Requires MSVC with C++23 support, Windows SDK and Python 3. Output: build-phase4/Release/CrabeLoader.asi. The DI2 dependency cache defaults to the included dependencies directory. DI3 uses the supplied JSON and TOML headers, ImGui 1.90.9 Win32/DX11 backends, existing unified ImGui core and MinHook. No duplicate Win32 ImGui backend is added when DI2 is enabled.

## Design

- One exported InitializeASI and CrabeLoaderBootstrap, one DllMain. DI3 preserves its donor attach lifecycle (early D3D11 interception, crash setup and script thread) and explicit bootstrap plugin loading. DI1 and DI2 dispatch remain unchanged.
- DI3 is compiled into a private static target with private include paths and a target-local namespace remap (`crabe=crabe_di3`) to avoid ODR conflicts with the DI2 upstream presentation classes. This is transitional isolation, not a complete shared-core refactor. Existing C plugin ABI is intended to remain unchanged.
- DI3 uses centralized asset load and allocation RVAs and typed signatures. Remaining native symbols stay in the original DI3 game profile. No VAO hooks added.
- Upstream standalone update prompt is disabled for unified DI3 to avoid recommending a standalone replacement. Legacy Bink forwarding is excluded from unified entry. The upstream DI3 resource marker is retained for duplicate-loader recognition; it describes the DI3 donor version, not a new unified release version.
- Original DI3 source, docs, tools and tests retained; upstream standalone CMake is not invoked by the unified build. Multiplayer source list is included if all donor files are present, as upstream does. No multiplayer behavior verified.
- Existing DI3 dinput8 bootstrap or compatible ASI loader is required; this package does not build a replacement bootstrap. Do not leave a legacy CrabeLoader Bink proxy active alongside the unified ASI. Back up known-good ASIs and configs before testing.

## Validation performed

Portable profile tests compiled and passed in all four DI2/DI3 enable combinations. DI3 Lua API generator ran successfully (33 modules, unchanged generated header). Build stamp generator ran successfully. Source list paths checked. Windows compilation, linking, native hooks and runtime behavior are not verified in this environment. The DI3 donor tests are retained but not wired into the unified test target yet.

## Acceptance checklist

1. Build Win32 Release with both backends enabled.
2. Install the identical ASI into each game using its known-working bootstrap. Verify DI1 startup and mods, DI2 startup and Catalyst/mod loading, DI3 startup and loader.log.
3. DI3: verify menu rendering, Lua mod loading, VFS overrides, input and virtual reader; then test optional features separately. Confirm no duplicate loader or startup crash.
4. Check unsupported executable handling and confirm VAO remains disabled. Only after runtime validation mark Phase 4 complete.
