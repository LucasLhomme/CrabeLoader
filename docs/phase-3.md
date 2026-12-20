# Phase 3 — DI2 backend integration candidate

This source integrates the supplied DI2 0.25 implementation as an opt-in backend. It is not a verified Windows release. DI1 remains the default build; DI3 remains recognized but inactive. VAO is not enabled.

## Build on Windows
Use VS 2022 Developer PowerShell, Win32 and the dependency cache from the standalone DI2 build (ImGui 1.90.9 and nlohmann/json 3.11.3). No implicit dependency downloads are added by DI2 integration. Disable DI1 Lua tests if offline.

```powershell
cmake -S . -B build -A Win32 -DCRABELOADER_ENABLE_DI2=ON -DCRABE_DI2_DEPENDENCY_ROOT="C:/path/to/_deps" -DCRABELOADER_LUA_TESTS=OFF
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The same ASI is intended for DI1 and DI2. DI2 requires the original compatible dinput8 bootstrap calling CrabeLoaderBootstrap before game startup (or an equivalent explicit InitializeASI call outside DllMain). Merely loading the DLL is not sufficient for DI2. DI1 retains its existing attach behavior. Use a separate test installation, back up the existing loader, and never run both loaders together. DI2 logs to di2-probe.log; DI1 logs to CrabeLoader.log. The generated INI is for DI1 only.

## Design decisions
- Keep DI2 source and regression fixtures isolated under di2/; retain its standalone CMake build for comparison. Do not merge distinct Lua or VFS implementations before regression testing.
- One unified entry point, executable fingerprint dispatch, one MinHook implementation, one ImGui core and DX9 backend. DI2 adds the matching external Win32 backend and JSON headers.
- Integrated DI2 asset ABI and fingerprints use the Phase 2 centralized profile. Other DI2 addresses remain in the imported backend pending incremental migration.
- DI2 is opt-in until native regression testing is complete. The capability flag denotes inclusion in the build, not runtime hook success.

## Validation
Portable profile tests passed in both DI2-enabled and disabled configurations on Linux. These compile only profile code, not the Windows ASI. MSVC compilation, link verification, DI2 standalone regression tests and in-game checks remain outstanding. No new native archive hooks or speculative addresses were introduced.

## Acceptance checklist
1. Build the ASI with MSVC Win32; verify exports InitializeASI and CrabeLoaderBootstrap with dumpbin /exports.
2. DI1: confirm startup, display, Lua and asset mods, Toy Box functionality; compare with Phase 2.
3. DI2: confirm bootstrap log, intro skip, Lua hooks, F5 overlay, F6 input, F10 screenshot, VFS, audio browser and aliases; compare with standalone 0.25. Check logs for refused hooks.
4. Unsupported executable and DI3: confirm no native hooks are installed.
5. Run DI2 standalone tests using di2/CMakeLists.txt and the original dependency cache, including Lua sources. Those tests are not registered in the unified CTest suite yet.
6. Only after native regression passes, implement shared archive-qualified VAO registry and trace archive-member requests. Catalyst still requires its existing builder until native VAO is verified.
