# Installer Layer (`src/installer/`)

Standalone Win32 installer (`CrabeInstaller.exe`) that locates the game, plans a safe install or migration, and applies changes with rollback support. Public headers mirror the library files under `include/installer/`.

| File | Responsibility |
| --- | --- |
| `main.cpp` | Win32 entry point, folder picker (`IFileOpenDialog`), and localized (EN/FR) result dialogs. |
| `install_plan.cpp` | Pure decision logic choosing fresh install, update, migration, or refusal. |
| `game_installer.cpp` | Executes an install plan with exclusive writes, no-replace renames, and rollback. |
| `steam_locator.cpp` | Discovers the game via the Steam registry and `libraryfolders.vdf`. |
| `sha256.cpp` | SHA-256 hashing over Windows CNG primitives. |
| `mods_readme.cpp` | Embedded EN/FR text written once as `mods/README.txt`. |
| `installer.rc.in` | Resource template referencing embedded `CrabeLoader.asi` (101) and `dinput8.dll` (102). |
| `installer.manifest` | Application manifest (`asInvoker` execution level). |
