# Bootstrap Layer (`src/bootstrap/`)

Minimal `dinput8.dll` proxy placed beside `DisneyInfinity3.exe`. It forwards DirectInput exports to the system DLL and starts `CrabeLoader.asi` at the game entry point, outside the OS loader lock.

| File | Responsibility |
| --- | --- |
| `bootstrap_main.cpp` | Patches the game entry point with a 5-byte jump, undoes it before loading `CrabeLoader.asi`, and logs bootstrap status. |
| `dinput8_proxy.cpp` | Forwards the six `dinput8.dll` exports to the system copy on first call. |
| `load_loader.cpp` | Loads `CrabeLoader.asi` and invokes `CrabeLoaderBootstrap` under separate SEH guards. |
| `bootstrap.rc.in` | Version resource template carrying the bootstrap marker (distinct from the loader marker). |

Public header: `include/bootstrap/load_loader.hpp`.
