# Mod-defined characters in the DI2 prototype

Requires loader v0.21. Declarations belong to an enabled DI2 mod with a normal `mod.json` and `main.lua`. Files directly inside `characters/` with `.lua` extension run in sorted filename order, before main.lua. Declaration files and main.lua/onInit can call `Crabe.VirtualReader.exposeCharacter` (alias `addCharacter`). Calls outside the mod-loading transaction are not supported yet.

```lua
Crabe.VirtualReader.exposeCharacter({
    id = 'hulk-route-test', -- stable ID, scoped to the manifest mod ID
    sku_id = 2000101,       -- explicit, stable custom SKU; check other mods
    baseCharacter = 1000101,
    DisplayName = 'Hulk - Mod Roster Test',
})
```

`baseCharacter` matches an existing roster SKU or exact Gateway and copies its 2.0 route, progression references and metadata. Prefer SKU: aliases can make a Gateway ambiguous. Override fields: `Gateway`, `IAP`, `Icon`, `Description`, `ProgressionTree`, `Category`, `DisplayName`, `Name`, `PCSKU`, `WIN8SKU`, `ANDROIDSKU`, `TrailerURL`, `CostumeCoin`. Text fields must be strings up to 512 bytes. Without a base, Gateway and IAP must be supplied from research; the loader does not invent purchase routes. SKU must be an integer 2000000..2147483647. That is a validation policy, not proof every engine subsystem accepts custom SKUs.

Registrations are validated as one batch per mod. Duplicate IDs, SKU collisions, invalid fields, a missing/ambiguous base or a script error prevent that batch from being inserted. Vanilla rows are not overwritten. Definitions wait if the live source roster is unavailable, and are reapplied if the game replaces that table. Late initialization errors are logged. Registered IDs and applied state are available from `Crabe.VirtualReader.status()`; `listCharacters()` returns row copies. Mods share a trusted Lua environment: transactions are for roster consistency, not a script sandbox or general side-effect rollback.

The current integration appends to `VirtualReaderData.SourceAvatarData` and uses the measured five-argument `Players_ChangeAvatar` route via `Game.SetCharacter`. CrabeMenu refresh lists mod rows. Native My Collection caches/unlocks, persistent saves, custom-SKU progression and skill-tree screens still need live validation. This is not the 3.0 VirtualReaderPC API or complete parity.

A declaration does not add an engine actor, DNA, models, animations, sounds or skill-tree data. Hidden-character exposure still requires a working engine route. No VFS/ActorList patching is included in this step. The bundled test uses ordinary Hulk to isolate registration from missing assets; it is not a restored hidden character.

Asset audit: 2.0 has avatar-style DNA and model archives for Luigi, Chick Hicks, Finn, Fillmore, Flo and Ramone, and avatar-style Ant-Man/Captain Marvel DNA and archives. They are absent from the scanned literal source roster gateway entries. This makes them research candidates, not verified playable restorations. Captain Marvel's DNA references a Captain America HUD icon, evidence that some metadata is placeholder.


## Early database patches (v0.22)

Enabled DI2 manifests may include `luaPatches`: up to 16 objects with a relative `file`, optional `matchConstants` (all exact NUL-terminated strings must occur in Lua 5.1 bytecode), and optional `targets` (case-insensitive relative filename suffixes). At least one selector is required; file-name and constant matching are alternatives. Files are read from within the mod folder, up to 64 KiB each. Treat selectors as precise routing hints, not security boundaries. Patch scripts should check the actual target globals and return true only after a successful or already-compatible change.

The loader fingerprints additional Lua API entries, observes successfully loaded closures, retains their identity in the Lua registry, and applies matching patches only after that exact closure finishes a successful pcall. Patch compilation/execution uses protected calls on the same script thread. The original script's results and return status are preserved; patch failures are logged. Interleaved loads and loadfile/loadbuffer duplicate observations are covered by real Lua tests. The implementation currently observes those two loading APIs; other loading paths are not claimed.

`Crabe.Patches.ready(modId)` returns true if that enabled mod has no patches or every declared patch file has returned success at least once. Mod-character switching checks it. It is an aggregate diagnostic across observed states; it does not prove patch application for every world instance. Database patches activate before gameplay main.lua/onInit; later mod initialization failure does not undo already-loaded engine database effects. Disable the mod and restart for rollback. Patches and Lua mods share a trusted environment.

Captain Marvel uses this to add a player ActorList entry and clone the existing team-up dependency list with regular player DNA, behavior and model paths. Model, animation, sound and progression bytes remain in the installed archives.

In v0.23, patches inherit the original loaded closure's environment via measured lua_getfenv/lua_setfenv API bodies (DI2 RVAs 0x69EE0 / 0x6A1A0). A real Lua regression test creates a private database environment with no thread-global Data and verifies patch visibility and registry cleanup. Patch scripts may return a diagnostic string as their second result.
