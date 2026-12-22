# CrabeLoader V2 — Documentation & Modding Guides

Welcome to the official **CrabeLoader V2** documentation suite. 

This directory contains in-depth, structured guides in plain English covering every aspect of extending and modding **Disney Infinity 3.0: Gold Edition (PC)**.

---

## 📚 Guides in this Section

| Guide | Description | Target Audience |
| :--- | :--- | :--- |
| **[Mod Development Guide](mods.md)** | Learn how to build standalone and folder-based Lua mods, hook lifecycle events (`onInit`, `onUpdate`, `onDraw`, `onShutdown`), design Dear ImGui interfaces, apply memory patches, and leverage live hot-reloading (`F4`). | Beginner to Advanced Modders |
| **[Events & Lifecycle](events_and_lifecycle.md)** | Register lifecycle hooks, use the pub/sub event bus (`Crabe.Events`), and understand fault quarantine. | All Modders |
| **[Async Coroutines & Timers](coroutines_and_timers.md)** | Write non-blocking fibers, delays, and polling loops with `Crabe.spawn` and `Crabe.wait`. | All Modders |
| **[Storage & Persistence](storage_and_persistence.md)** | Save and load JSON mod settings and state across sessions via `Crabe.Storage`. | All Modders |
| **[Drawing & Dear ImGui UI](drawing_and_ui.md)** | Build thread-safe ImGui windows, 2D HUD overlays, and Present-time 3D world-space wireframes through the `DrawBuffer` pipeline. | All Modders |
| **[Skill Tree Modding Guide](skilltrees.md)** | Comprehensive breakdown of how character abilities and progression trees are loaded. Learn how to write chunk patches (`.patch`) and full source overrides (`.lua`) to customize `ProgressionTable`. | Intermediate Modders |
| **[Character & Figurine Guide](characters.md)** | Master the game's figurine resolution pipeline (`SKU -> AvatarData -> Name -> ActorList -> DNA`). Learn how to expose unreleased figures (Mace Windu, Thanos) and register custom character variants using `Crabe.VirtualReader`. | All Modders & Roster Creators |
| **[Character Creation Tutorial](character_creation.md)** | Step-by-step workflow to clone, retarget, and deploy a standalone custom character mod. | Roster Creators |
| **[Virtual Reader Guide](virtual_reader.md)** | Technical reference for `Crabe.VirtualReader`, SKU allocation (`1000340`–`1000999`), `findSkuForName` vs `skuForName`, and runtime swapping. | Roster Creators |
| **[Avatar Control & Combat](avatar_and_combat.md)** | Manipulate avatar handles, coordinates, speed scaling, `ActorState` flags, sparks, levels, and `Game.DamageRadius`. | Gameplay Modders |
| **[Camera & Freecam](camera_and_freecam.md)** | Control the native 6-DOF free camera, editor camera, and cinematic helpers via `Crabe.Camera`. | Gameplay Modders |
| **[Spawners, Weapons & Vehicles](spawners_and_weapons.md)** | Place Toy Box objects, summon vehicles, and equip weapons/gadgets via `Game.Spawn*` and `Game.SetActiveTool`. | Gameplay Modders |
| **[Enemy & Boss Creation](enemy_creation.md)** | Build custom hostile enemies, bosses, and NPCs via archetype reskins or scripted spawning. | Gameplay Modders |
| **[World Map & City Tools](world_map_tools.md)** | Live world lights & sky realm blending, zone triggers & fades, NavMesh patrols, VFX/events director, streamed pedestrian crowds, smooth vehicle traffic lanes, and `Crabe.Debug` 3D wireframes. | Map & Gameplay Modders |
| **[Playset & DataMap Architecture](playset_and_datamap_architecture.md)** | Technical deep-dive into `CoreDataMap.lua`, munitions loading, and dynamic DataMap injection. | Advanced Modders |
| **[Memory Scanning & Hooks](memory_and_hooks.md)** | Pattern scanning (AOB), safe byte patching, code caves, shared memory blocks, and `Crabe.Input` queries. | Advanced Modders |
| **[crabe-cli Reference](cli.md)** | Scaffold a new mod, validate a manifest, `.asi` plugins, and `.ini` encoding, run the real dependency resolver, and catch Lua API typos -- all offline. | All Modders & CI Pipelines |
| **[Repository Tools & Build Utilities](internal_tools.md)** | Reference for `tools/` scripts (RVA verifier, log summarizer, asset validator, DCT converter, clean install builder, Steam manifest verifier, symbol indexer, QA runner). | Maintainers & Tool Authors |
| **[Asset Replacement Guide](asset_replacement.md)** | Overview of replacing textures, 3D meshes, UI icons, and Wwise audio without modifying game archives. | Asset Artists & Modders |
| **[Loose Texture Overrides & VFS](vfs_textures.md)** | Intercept asset and texture loading via the Virtual File System (VFS) and `OpenGenieFile`, override textures with loose `.tbody` files, and understand reload rules. | Texture Artists & Modders |
| **[Wwise Audio Guide](audio_wwise.md)** | Wwise `.bnk` / `.wem` layout on PC 1.03, supported codecs (`0xFFFE` PCM, `0x0002` ADPCM, `0xFFFF` Vorbis), 48 MiB audio pool ceiling, and non-Vorbis music seek-starvation fix. | Audio Modders & Plugin Authors |
| **[Native `.asi` Plugins](asi_plugins.md)** | Load native 32-bit `.asi` plugins from the game folder, `scripts/`, `plugins/` or a mod's folder, before the game's own code runs. Turn them off in `crabe.toml`, read what loaded from Lua with `Crabe.Plugins`, and write your own with the C plugin API v3. | Native Plugin Authors & Players |
| **[Update Check & CrabeInstaller](updates_and_installer.md)** | How the launch-time update prompt works and how to turn it off, plus the one-click installer that adds `dinput8.dll` (a small bootstrap) and `CrabeLoader.asi` (the loader). | Players & Maintainers |
| **[Key Bindings](key_bindings.md)** | In-game key and controller rebinding: rebind the game's own keys, mouse and controller buttons from Options > Controls, built natively into CrabeLoader and saved to `Crabe/keybinds.json`. | Players & Modders |

---

## 🏛️ Architectural Foundations (CrabeLoader V2)

CrabeLoader V2 is built around a decoupled **SOLID architecture**:

```mermaid
flowchart TD
    subgraph ENGINE["Disney Infinity 3.0 (Win32 x86)"]
        D3D["DirectX 11 Graphics Pipeline"]
        LUA_VM["Game Lua 5.1 Virtual Machine"]
        SEH["Structured Exception Handling (OS)"]
    end

    subgraph LOADER["CrabeLoader V2 (C++23, CrabeLoader.asi started by a dinput8.dll bootstrap)"]
        HOOKS["D3D11 & luaL_loadbuffer MinHook"]
        EMBED["Embedded API (38 Modules)"]
        CRASH_GUARD["Crash Guard (Guarded Execution)"]
        SANDBOX["Deep-Frozen Mod Sandbox"]
        MEM_PRIMS["Generic Memory Primitives (AOB, CodeCaves, Patches)"]
    end

    subgraph MODS["Mod Ecosystem (Lua 5.1)"]
        CRABEMENU["CrabeMenu (Mod Menu, Cheats, Freecam, UI)"]
        COMMUNITY_MODS["Community Mods (Skins, Skill Trees, Tools)"]
    end

    ENGINE <--> LOADER
    LOADER --> MODS
```

### Core Tenets of V2
1. **Zero Gameplay in C++:** `CrabeLoader` contains no hardcoded cheats, speedhacks, or menus. It is purely an engine platform.
2. **Crash-Resilient:** All mod hooks and UI rendering run inside SEH-guarded wrappers. A bug in a mod will log an error without crashing the game to desktop.
3. **Deep Sandbox:** Each mod runs in an isolated environment. Core tables (`Game`, `table`, `string`, `math`, `_G`) are protected by read-only proxy metatables.
4. **Embedded API:** All standard API modules are compiled directly into `CrabeLoader.asi`. No loose `api/` scripts are required.
5. **Instant Iteration:** Press **F4** in-game to hot-reload all mods in under 50 milliseconds without restarting the game.

---

## 🔗 Additional References

* **[Native Function Database](../nativedb.md):** Alphabetical encyclopedia of discovered C++ engine functions exposed to Lua.
* **[Lua API Type Definitions (`crabe_api.def.lua`)](../crabe_api.def.lua):** EmmyLua type annotations for VS Code autocomplete and diagnostics.
* **[Quickstart Guide](../modding.md):** Fast introduction to running your first Hello World mod.
