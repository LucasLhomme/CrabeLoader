# DI2 VFS — v0.25 engine asset stage

Active DI2 mods may mirror game paths under `mods/<mod>/assets/`. Files remain in
their mod folders. Later resolved mods win, following dependencies/loadAfter.
F5 -> VFS shows providers, conflicts, engine-hook status and served-asset counts.
Restart after changing assets. Original game archives and saves are untouched.

The Windows layer redirects read-only CreateFile and file-attribute calls.
The engine layer also serves individual `.mtb` and `.tbody` requests, including
members normally read from archives. No ZIP repacking or whole-icons ZIP is needed.
MTB serving requires `"allowLooseMaterials": true` in the providing mod's manifest.
Only use descriptors compatible with the destination game's format.

## Measured DI2 Gold profile

PE timestamp 0x58544921; image size 0x0184D000. The six-argument cdecl file loader
is RVA 0x0001E150; the one-argument native allocator wrapper is RVA 0x00006FD0.
Full function fingerprints are checked before hooking, except the loader's
relocated SEH-handler pointer. Returned buffers use the native allocator and a
trailing NUL; the reported length excludes that extra byte. Unsupported paths,
missing/read-failed overrides and allocation failures fall back to the original.
No Lua is called from these hooks.

`crabe_disable_asset_override.txt` in the game directory disables the engine hook.
Optional `crabe_probe_asset_loader.txt` logs the first 250 native calls. Successful
loose overrides are always logged as `EngineAssetLoader: served loose override`.
An indexed file alone is not evidence that the game consumed it.

## CLU test

Install di2_clu and di2_clu_art; di2_clu_ui optionally repairs skill screenshots.
The artwork helper has five native DI2 TEXB descriptors and five original PC DDS
texture bodies, under 1 MiB total. It supplies the HUD/central skill icon and
loadout images. The shipped loadout picture retains its red TEMP banner.

Validation: load a Toy Box, select CLU, inspect his HUD and skill-tree center,
then open the loadout selection. Confirm served messages for both descriptor
and texture paths. Rendering and live hook operation still require in-game testing.

## Remaining parity

This is not complete 3.0 parity: archive enumeration merging, mount aliases,
Lua VFS APIs, hot reload and generated bank overlays are not ported. DI2 uses
FMOD, so DI3 bank patching cannot be assumed compatible. Engine overrides are
currently restricted to MTB/TBODY; animation/DNA/database files use their
existing routes and Lua patches.
