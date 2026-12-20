# CrabeLoaderUnified

A Win32 ASI that identifies the Gold Edition executable at startup and selects its game backend. The current build runs the Disney Infinity 1.0 backend. It recognizes the verified 2.0 and 3.0 executables and leaves their processes unmodified until those backends are integrated.

The 1.0 backend comes from [LiteralCrab](https://github.com/GregoriousX/LiteralCrab/tree/f1834c1aafdd7a1e37bddb21d7fba223fe6d6bcb), a fork of CrabeLoader. It keeps LiteralCrab's per-hook checks, display and frame pacing, asset and Lua mod support, and optional gameplay features. See the [upstream modding guide](di1/MODDING.md) and [GPL-3.0 license](LICENSE).

## Build

Use Visual Studio with C++ and the Windows SDK, and configure CMake for Win32.

```powershell
cmake -S . -B build -A Win32
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The build places `CrabeLoader.asi` and `CrabeLoader.ini` in `build/Release`. A compatible x86 ASI loader must already be installed in the game directory. Place the ASI and INI beside the 1.0 executable. Run one loader plugin at a time so the same game functions are hooked only once. The plugin reports its 1.0 status in `CrabeLoader.log`.

## Experimental DI2 integration (Phase 3)
The DI2 backend is now included as source and can be selected at build time with `CRABELOADER_ENABLE_DI2=ON`. The default remains DI1-only. See [Phase 3 build and validation instructions](docs/phase-3.md). DI2 requires explicit early bootstrap; DI3 and VAO remain inactive. Windows compilation and runtime verification are outstanding.
