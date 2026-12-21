# Examples

Worked examples demonstrating CrabeLoader modding features. Nothing here is loaded automatically unless copied into the game's `mods/` or `skilltrees/` folder.

## Contents

- **[`mods/`](mods/)** — Sample Lua mods:
  - [`mods/tick_demo.lua`](mods/tick_demo.lua) — Minimal standalone single-file mod demonstrating tick hooks.
  - [`mods/crabe_heroes/`](mods/crabe_heroes/) — Reference character mod demonstrating `Crabe.VirtualReader.exposeCharacter()` (`CRABE_MaceWindu.lua`, `CRABE_Thanos.lua`). See [`mods/crabe_heroes/characters/README.md`](mods/crabe_heroes/characters/README.md).
- **[`skilltrees/`](skilltrees/)** — Load-time `gamedb` patch examples:
  - [`skilltrees/HULK_BASEHEALTH.patch`](skilltrees/HULK_BASEHEALTH.patch) — Targeted field assignment patch against `ProgressionTable`.
  - [`skilltrees/tcw_macewindu.patch`](skilltrees/tcw_macewindu.patch) — Guarded, stdlib-free `Data.Records` actor patch.
  - See [`skilltrees/README.md`](skilltrees/README.md) for patch syntax and constraints, and [`docs/reference/skilltrees/`](../docs/reference/skilltrees/) for per-character variable references.

For starting a new mod from scratch, copy [`templates/mod/`](../templates/mod/) into your game's `mods/` directory.
