# CrabeLoader V2 — Skill Tree Modding Guide

Welcome to the **CrabeLoader V2** Skill Tree Modding Guide.

In *Disney Infinity 3.0 (PC)*, character abilities, combat combos, durability upgrades, and special attacks are defined in encrypted Lua scripts loaded on demand by the engine. CrabeLoader intercepts these chunks at the bytecode compilation boundary, allowing you to modify existing skills or build completely custom upgrade trees without modifying original game archives.

---

## 1. How Skill Trees Work in the Engine

When a character is placed on the base or swapped into the world, the game calls `luaL_loadbuffer` to compile that character's specific progression tree. 

CrabeLoader hooks `luaL_loadbuffer` and offers two distinct ways to modify skill trees:

```mermaid
flowchart TD
    ENGINE["Game Engine (luaL_loadbuffer)"] --> PROBE{"Matches Skill Tree Rule?"}
    
    PROBE -->|"Load Override (.lua)"| OVERRIDE["Replace entire chunk source BEFORE compilation"]
    PROBE -->|"Chunk Patch (.patch)"| COMPILE["Compile original chunk normally"]
    
    OVERRIDE --> COMPILE
    COMPILE --> EXEC["Execute Chunk (lua_pcall)"]
    EXEC --> CHECK_PATCH{"Armed Patch Pending?"}
    CHECK_PATCH -->|"Yes (.patch)"| RUN_PATCH["Execute Patch Lua code to edit tables in-place"]
    CHECK_PATCH -->|"No"| RETURN["Return to Game Loop"]
    RUN_PATCH --> RETURN

    style OVERRIDE fill:#e3f2fd,stroke:#1565c0,stroke-width:2px;
    style RUN_PATCH fill:#e8f5e9,stroke:#2e7d32,stroke-width:2px;
```

1. **Load Overrides (`.lua` files):** Replaces the chunk's entire source code *before* compilation. Best for overhauling an entire skill tree from scratch.
2. **Chunk Patches (`.patch` files):** Runs custom Lua code immediately *after* the original chunk finishes executing. Best for tweaking values (damage, health, upgrade costs) without having to rewrite or maintain the whole tree.

---

## 2. Directory Placement

In CrabeLoader V2, all custom skill tree files live strictly inside a mod folder under `mods/`:

```text
Disney Infinity 3.0 Gold Edition/
└── mods/
    └── my_combat_rebalance/
        ├── mod.json
        ├── main.lua
        └── skilltrees/
            ├── HULK_BASEHEALTH.patch <- Mod-bundled patch for Hulk
            └── tcw_macewindu.lua     <- Mod-bundled override for Mace Windu
```

CrabeLoader automatically scans `<GameRoot>/mods/*/skilltrees/` (and `<GameRoot>/skilltrees/` if present) on startup, **before** the game's Lua state is ready and before `gamedb/core/*.lua` progression chunks compile.

> **Timing caveat:** `Crabe.Hooks.patchChunk()`, `Crabe.Hooks.patchNamedChunk()`, and `Crabe.Hooks.overrideChunk()` exist in `src/api/24_memory.lua` and can register chunk rules dynamically from a Lua mod, **but** they run only after mods initialize — too late for early-boot `gamedb/core/*.lua` chunks. Always use `skilltrees/*.patch` or `skilltrees/*.lua` files for `gamedb` data; see [`examples/skilltrees/README.md`](../../examples/skilltrees/README.md) for full details.

---

## 3. How Chunk Matching Works

You do **not** need to search for memory addresses or encrypted archive paths. CrabeLoader matches chunks using a **content matching key**:
* The file's stem (the filename without `.lua` or `.patch`) is used as a case-sensitive substring match against the chunk's source code.
* For example, naming your patch `HULK_BASEHEALTH.patch` tells CrabeLoader: *"Find the chunk that contains the string `HULK_BASEHEALTH`, let it build its tables, then immediately execute this patch script."*

---

## 4. Writing a Chunk Patch (`.patch`)

A `.patch` file runs immediately after the matched chunk finishes executing, against the globals that chunk defined.

> **No standard library in `gamedb` chunks:** The Lua state that loads `gamedb/core/*.lua` has no base library. Globals such as `type`, `pairs`, `ipairs`, `string.lower`, `string.find`, and `print` are all `nil` — calling any of them aborts the patch with `attempt to call global '...' (a nil value)`. Use core Lua syntax only (indexing, comparisons, `while`, `#`, `local`), and guard every table lookup so the patch is safe and idempotent.

### Example: Editing Hulk's `ProgressionTable`
Create `skilltrees/HULK_BASEHEALTH.patch`:

```lua
-- HULK_BASEHEALTH.patch
-- Core Lua syntax only (no type/pairs/ipairs/print in gamedb chunks)
if ProgressionTable and ProgressionTable.BaseValues and ProgressionTable.BaseValues.HULK_BASEHEALTH then
    ProgressionTable.BaseValues.HULK_BASEHEALTH.Value = 1000
end
if ProgressionTable and ProgressionTable.Upgrades and ProgressionTable.Upgrades.HULK_RANGED_DMG2 then
    ProgressionTable.Upgrades.HULK_RANGED_DMG2.PCCoreAbility = 1
end
```

See [`docs/reference/skilltrees/README.md`](../reference/skilltrees/README.md) for the auto-generated `BaseValues` and `Upgrades` reference covering 105 shipped characters (for example `docs/reference/skilltrees/AVG_Hulk.md`).

For a non-progression example walking `Data.Records` (`ActorList`) with core `while` syntax, see [`examples/skilltrees/tcw_macewindu.patch`](../../examples/skilltrees/tcw_macewindu.patch).

---

## 5. Writing a Load Override (`.lua`)

A `.lua` file replaces the entire source code of the chunk before it is passed to the compiler.

### Example: Custom Tree for Mace Windu (`skilltrees/tcw_macewindu.lua`)

```lua
-- tcw_macewindu.lua
-- Complete replacement for Mace Windu's progression tree

local Tree = {}
Tree.CharacterName = "TCW_MaceWindu"
Tree.MaxPoints = 30

Tree.Nodes = {
    [1] = {
        Id = 1,
        Name = "Vaapad Mastery",
        Description = "Increases lightsaber attack speed and critical strike chance.",
        Icon = "GUI_SkillTree_LightsaberSpeed",
        Cost = 2,
        Requires = {},
        StatType = "AttackSpeed",
        Value = 1.35
    },
    [2] = {
        Id = 2,
        Name = "Shatterpoint Sense",
        Description = "Reveals weak points in enemy armor, dealing 50% extra damage.",
        Icon = "GUI_SkillTree_CriticalStrike",
        Cost = 3,
        Requires = { 1 },
        StatType = "DamageMultiplier",
        Value = 1.50
    }
}

SkillTree = Tree
return Tree
```

---

## 6. Discovering Target Chunks

To find the matching keys and internal variable names for existing characters:
1. Check the auto-generated per-character tables under [`docs/reference/skilltrees/`](../reference/skilltrees/README.md), or search the game's decrypted data files with a plain-text search (any `grep`-like tool works):
   ```powershell
   rg "ProgressionTable" <path-to-decrypted-game-data>
   rg "tcw_ahsoka" <path-to-decrypted-game-data>
   ```
2. Or use the CrabeLoader developer console (`Insert` in-game) to inspect active tables while a character is loaded:
   ```lua
   for k, v in pairs(ProgressionTable.Upgrades) do print(k, v.PCCoreAbility) end
   ```

---

## 7. Testing & Hot-Reloading

Skill tree modifications can be tested live without restarting:
1. Edit your `.patch` or `.lua` file.
2. Press **`F4`** in-game to flush cached scripts.
3. Switch characters in-game (e.g. via CrabeMenu `F5` -> Change Character) to trigger the fresh compilation of the tree.
