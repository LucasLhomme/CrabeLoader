# Lua API Modules (`src/api/`)

Numbered Lua 5.1 modules embedded into `include/application/embedded_api.hpp` in alphabetical order by `tools/embed_api.py`. Files stay flat in this directory because `embed_api.py` scans `src/api/*.lua` directly.

## Core & Sandbox (`00..06`)

| Module | Responsibility |
| --- | --- |
| `00_core.lua` | Creates `Crabe` and `Game` namespaces and the shared `Crabe.write` reporting path. |
| `00b_api_util.lua` | Shared internal Lua helpers (`Crabe._util`): coordinate normalization, handle checks, Script VM dispatch, actor pooling, and inspector registration. |
| `01_sandbox.lua` | Per-mod isolated environment with read-only proxies over shared tables. |
| `02_coroutine_engine.lua` | Cooperative fibers (`Crabe.spawn`, `Crabe.wait`) and `Crabe.Scheduler.update`. |
| `02b_registry.lua` | Per-mod revocable subscription tracking for clean hot reloads. |
| `02c_quarantine.lua` | Failure counting, callback quarantine, mod disabling, and log repeat collapsing. |
| `03_lifecycle.lua` | Mod registration, `onInit`/`onUpdate`/`onDraw`/`onShutdown`, and hot-reload dispatch. |
| `04_storage.lua` | Self-contained text serializer/deserializer and per-mod persistence API. |
| `05_events.lua` | Publish/subscribe event bus with identity-based unsubscription. |
| `06_logger.lua` | Per-mod leveled logger instances with in-memory ring buffers. |

## Game & Gameplay (`10..19`, `23`, `25b`, `26`, `30..31`, `33..39`)

| Module | Responsibility |
| --- | --- |
| `10_game.lua` | Core `Game` wrappers for items, inventory, sparks, host player, and messages. |
| `11_avatar.lua` | Avatar identity, progression, entitlements, abilities, and character swapping. |
| `11b_avatar_state.lua` | Polled live avatar state: alive/dead, respawn, revive, and controller locking. |
| `12_virtualreader.lua` | VirtualReader character select grid inspection and entry editing. |
| `13_spawn.lua` | Spawning objects, vehicles, and enemies plus inventory catalogue listing. |
| `14_world.lua` | World/zone inspection, level listing, and actor placement/teleportation. |
| `15_menu.lua` | Declarative mod menu registration rendered by the Dear ImGui overlay. |
| `16_skilltree.lua` | Skill-tree and ability override declarations consumed before mods run. |
| `17_unlock.lua` | Content unlocking, awards, playsets, and Power Disc coin balances. |
| `18_weapons.lua` | Weapons, lightsabers, and toolset equipping and category listing. |
| `19_splitscreen.lua` | Viewport count, split direction, drop-in blocking, and player locking. |
| `23_themes.lua` | Environment themes and skydomes for the active world. |
| `25b_gateway.lua` | Primitive wrappers over the engine figure registry (Gateway). |
| `26_camera.lua` | Free camera, Toy Box editor camera, and customize camera controls. |
| `30_choreographies.lua` | Generated catalog of shipping animation names and playback helper. |
| `31_combat.lua` | Radial area damage using the engine's own damage path. |
| `33_lights.lua` | World light intensity/color/falloff controls and smooth sky realm blending. |
| `34_zones.lua` | Declarative zone triggers, screen fades, teleports, and cross-scene transitions. |
| `35_navigation.lua` | Safe `UseNavMesh_*` and movement Script VM wrappers, `MoveActorTo`, and waypoint patrols. |
| `36_events_director.lua` | Particles/VFX, Combat/EnvInfo/Spline helpers, and declarative world event director. |
| `37_debug.lua` | Map debug panel, waypoints, light watches, inspector hooks, and 3D wireframe overlay. |
| `38_crowd.lua` | Distance-streamed pedestrian crowd simulation with actor handle pooling and time-sliced updates. |
| `39_traffic.lua` | Distance-streamed vehicle traffic lanes with Bezier corner fillets, `Vehicle_*` Script VM wrappers, and driver mount/dismount. |
| `40_playmenu.lua` | Injects custom worlds and action buttons into `PlaysetListWin32` (Play / Toy Box menu). |
| `41_menus.lua` | Adds buttons, choice rows and in-place submenus to the pause menu, Options menu or any `MenuBase` list (`Game.AddMenuButton`). |
| `42_store.lua` | Adds mod pages and items to the Toy Box store (ToyStore screen) with spark purchases and `onBuy` callbacks (`Game.AddStorePage`). |

## System, Hooks, VFS & Plugins (`20..22`, `24`, `28`, `32`)

| Module | Responsibility |
| --- | --- |
| `20_hooks.lua` | `Game.onTick`, `Game.onDeath`, and the ~60 Hz per-frame dispatcher. |
| `21_settings.lua` | Injects mod-owned options into the game's settings screens. |
| `22_system.lua` | Video/display settings, pause, saving, and retail debug tooling wrappers. |
| `24_memory.lua` | Low-level `Memory`, `Hooks` (chunk patching), and `Input` tables. |
| `28_vfs.lua` | Runtime `Crabe.Vfs` inspection API for override counts and lookup stats. |
| `32_plugins.lua` | `Crabe.Plugins` inspection and string value sharing with native `.asi` plugins. |
