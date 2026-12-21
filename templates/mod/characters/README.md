# Custom Characters

Drop your character registration scripts (`*.lua`) here.
CrabeLoader automatically scans this folder when your mod is installed in `mods/`.

### Example (`CustomHulk.lua`):
```lua
-- Borrow an existing character's model and SKU with addCharacter:
Crabe.VirtualReader.addCharacter({
    Name = "CustomHulk",
    baseCharacter = "AVG_Thor"
})

-- Or surface a standalone actor that already has its own ActorList entry and .dnax
-- (exposeCharacter does NOT accept baseCharacter):
-- Crabe.VirtualReader.exposeCharacter({
--     Name = "TCW_MaceWindu",
--     ProgressionTree = "IN3_TCW_MaceWindu"
-- })
```

