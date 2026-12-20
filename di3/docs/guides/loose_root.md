# Loose playset updates for CrabeLoader 3.0

This fork supports incremental updates to an existing mod. Keep the base release, its _root_.zip and its native plugin installed. A patch requires the exact baseline used by its author. A clean game does not contain the Dory demo resources.

## Build a patch

1. Extract the baseline and updated _root_.zip into separate directories with DI Playbox. Use the folders directly containing realms, textures and other internal paths. Work with converted PC files.
2. From the CrabeLoader 3.0 source folder, run the following with Python 3.12 or later.

~~~powershell
py -3.12 tools/pack_loose_root.py D:/Dory/Demo D:/Dory/Full D:/Dory/DoryPatch.zip --mod DoryPlaysetRestore
~~~

3. Review reported removals. They remain available from the base. If removal matters, publish a replacement baseline. The packer compares contents, including same-size changes. It preserves directories and refuses to overwrite an existing ZIP.
4. Ship any required plugin, script, registration, shader or audio updates separately using their normal installation locations. A loose file cannot enable an unavailable campaign zone by itself.

## Apply and verify

Close the game. Use a build of CrabeLoader with loose_root support. Extract the patch into the game's mods directory so the result looks like this.

~~~text
mods/DoryPlaysetRestore/
  mod.json
  main.lua
  update_106.asi
  _root_.zip
  loose_root/
    realms/...
    characters/...
~~~

Keep backups of existing loose files. When switching between cumulative patches built against the same baseline, move the previous loose_root aside first to avoid stale overrides. Restart and check loader.log for "served loose override" and the requested path. Logging is capped. Test the changed scene and a known unchanged asset. Move loose_root outside the mod and restart to revert those overrides.

## Coverage

Only requests passing through Asset_LoadFile are covered. This engine-only directory uses exact normalized paths, with the last resolved enabled mod winning among loose_root providers. It takes priority over legacy loose textures and UI materials. Missing or unreadable entries fall back to the previous lookup. The directory is independent of update_106.ini and its development overlay.

Files must be nonempty and at most 256 MiB each. PC .mtb files must pass the existing BNDL version and length checks. ZIPs and native binaries (.asi, .dll, .exe) are excluded. Use short paths under 260 bytes. Archive enumeration, direct archive readers, streams and plugin-specific lookups may bypass this route. Verify each new content type in game before distributing a patch. No full Dory campaign has been tested with this build.
