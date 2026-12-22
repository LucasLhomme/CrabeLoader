# World Map Tools Guide

This guide covers the world/map modding and city simulation APIs added in **CrabeLoader v1.2.0** for custom maps, day/night cycles, interior transitions, NPC patrols, VFX, dynamic world events, distance-streamed pedestrian crowds, smooth vehicle traffic lanes, and zero-lag 3D in-game debugging.

> Full EmmyLua type signatures live in [`docs/crabe_api.def.lua`](../crabe_api.def.lua).

---

## 1. World Lights & Sky Blending (`src/api/33_lights.lua`)

Modify existing `Renderer::Light` nodes (PointLight, SpotLight, DirectionalLight, etc.) live without reloading the map, and smoothly blend sky realms.

### Functions

| Function | Description |
| --- | --- |
| `Game.SetWorldPointLightIntensity(name, intensity)` | Updates a named light's intensity and bumps `LightingMgr::s_Revision`. |
| `Game.SetWorldLightColor(name, r, g, b, isLinear)` | Updates diffuse RGB color (`0..1` sRGB by default; pass `true` for linear). |
| `Game.SetWorldLightFalloff(name, radius)` | Updates the falloff radius of a named light. |
| `Game.GetWorldLightInfo(name, asLinear)` | Returns `{ intensity, r, g, b, falloff, vtableRva }` or `nil`. |
| `Game.ApplyLightPreset(preset)` | Applies a table of light settings keyed by node name. Returns `applied, failed`. |
| `Game.SetWorldLightGroupIntensity(pattern, intensity)` | Updates intensity on every active light matching a prefix (`"StreetLamp_*"` or `"StreetLamp_"`). Returns count changed. |
| `Game.SetWorldLightGroupColor(pattern, r, g, b, isLinear)` | Updates diffuse RGB color on every active light matching a prefix and bumps `s_Revision` once. Returns count changed. |
| `Game.SetWorldLightGroupFalloff(pattern, radius)` | Updates falloff radius on every active light matching a prefix and bumps `s_Revision` once. Returns count changed. |
| `Game.SetLightBehaviorLevel(behaviorIndex, level)` | Writes a constant byte level (`0..100`, clamped) across every sample of a 0-based `LightBehaviors.lua` behavior and bumps `s_Revision`. |
| `Game.SetSkyBlend(realmName, weight)` | Immediately sets a sky realm blend weight (`0..1`). |
| `Game.BlendToSky(realmName, duration, options)` | Smoothly interpolates a sky realm over `duration` seconds. |
| `Game.CancelSkyBlend()` | Cancels any active `Game.BlendToSky` transition. |

### Example: Day / Night Toggle

```lua
local NIGHT_LIGHTS = {
    StreetLamp_01 = { intensity = 8.0, color = { 1.0, 0.78, 0.45 }, falloff = 22.0 },
    StreetLamp_02 = { intensity = 8.0, color = { 1.0, 0.78, 0.45 }, falloff = 22.0 },
    TowerBeacon   = 12.0,
}

local DAY_LIGHTS = {
    StreetLamp_01 = 0.0,
    StreetLamp_02 = 0.0,
    TowerBeacon   = 1.5,
}

local function setNightMode(enabled)
    local realm = enabled and "Marvel_Night" or "Marvel_Day"
    local preset = enabled and NIGHT_LIGHTS or DAY_LIGHTS

    Game.BlendToSky(realm, 3.0, {
        from = 0.0,
        target = 1.0,
        swapAtEnd = true,
        onComplete = function(ok, name)
            print("Sky blend done:", ok, name)
        end,
    })

    local applied, failed = Game.ApplyLightPreset(preset)
    print("Lights updated:", applied, "failed:", #failed)
end
```

> **Safety note:** Only verified `Renderer::Light` vtables are mutated, protected by RAII ref-counting and guarded execution. If a node name does not exist or is not a light, the call returns `false` instead of crashing.

---

## 2. Zone Triggers & Transitions (`src/api/34_zones.lua`)

Declarative sphere or AABB box triggers with fullscreen fade transitions, sky/light presets, same-scene teleports, and cross-scene `Game.LoadLevel` transitions with persisted arrival coordinates.

### Functions

| Function | Description |
| --- | --- |
| `Game.AddZoneTrigger(def)` | Registers or replaces a sphere (`radius`) or AABB (`box`) trigger. |
| `Game.RemoveZoneTrigger(name)` | Removes a trigger by name. |
| `Game.SetZoneTriggerEnabled(name, enabled)` | Enables or disables a trigger without deleting it. |
| `Game.ClearZoneTriggers()` | Removes all triggers. |
| `Game.ListZoneTriggers()` | Returns all registered triggers in order. |
| `Game.TeleportWithFade(targetPos, options)` | Fades out, teleports the player (optionally applying `sky`/`lights`), and fades back in. |

### Example: Building Interior Entrance (Same Scene)

```lua
Game.AddZoneTrigger({
    name = "AvengersTower_Door",
    pos = { x = 120, y = 4, z = -45 },
    radius = 3.5,
    cooldown = 2.0,
    onEnter = {
        fade = { duration = 0.8, color = 0x000000 },
        teleport = { 500, 10, 500 },
        sky = { realm = "Interior_Tower", blend = 0.0 },
        lights = { LobbyKeyLight = 4.0 },
        message = "Entering Avengers Tower",
    },
})
```

### Example: Cross-Scene Door (Different Level)

```lua
Game.AddZoneTrigger({
    name = "Subway_Portal",
    pos = { 12, 0, 88 },
    box = { hx = 3, hy = 3, hz = 2 },
    onEnter = {
        fade = 0.8,
        level = "MySubwayMap",
        teleport = { 0, 2, 0 }, -- persisted via Crabe.Storage and applied after load
        sky = "Subway_Dark",
    },
})
```

---

## 3. NavMesh, Movement & Patrols (`src/api/35_navigation.lua`)

Thin, safe wrappers over Disney Infinity 3.0's `UseNavMesh_*` and movement Script VM natives via `Crabe._callNative`, plus high-level movement and waypoint patrols. If a native is unavailable, wrappers return `false` / `nil` cleanly.

### High-Level Functions

- `Game.MoveActorTo(handle, x, y, z, opts)` — prefers NavMesh (`UseNavMesh_SetDestination`) when available and falls back to `MoveToPoint`, `LocomotionMoveToPoint`, or `PathFollowing_StartMoveTo`.
- `Game.StartPatrol(handle, waypoints, opts)` — steps an actor through `{ {x, y, z}, ... }` with optional `loop`, `wait`, `speed`, `arrivalRadius`, `onReach`, and `onComplete`.
- `Game.StopPatrol(handle)` / `Game.ListPatrols()`

### Low-Level Wrappers

- NavMesh: `Game.NavMeshActivate`, `Game.NavMeshDeactivate`, `Game.HasNavMesh`, `Game.NavMeshFindNearestSafePos`, `Game.NavMeshGetPointOnMesh` (returns boolean), `Game.NavMeshGetPointOnMeshY` (returns `x, y, z` or `nil`), `Game.NavMeshTestPointOnMesh`, `Game.NavMeshSetDestination`, `Game.NavMeshClearDestination` (guarded token pointer `>= 0x10000`), `Game.NavMeshClearPath` (slot `-1..2`, default `-1`), `Game.NavMeshCreateObstruction`, `Game.NavMeshSetRadius`, `Game.NavMeshSetGoalRange`.
- Movement: `Game.MoveToPoint` (guards actor liveness when `Crabe._actorPosition` is present), `Game.LocomotionMoveToPoint`, `Game.PathFollowingStartMoveTo`, `Game.PathFollowingStopMoveTo`, `Game.MovementSetWaypoint`, `Game.MovementSetWaypointSpeed`.

### Example: Guard Patrol

```lua
Game.StartPatrol(enemyHandle, {
    { 10, 0, 0 },
    { 25, 0, 0 },
    { 25, 0, 15 },
}, {
    loop = true,
    wait = 2.0,
    arrivalRadius = 2.0,
    speed = 3.0,
    onReach = function(h, index)
        print("Reached waypoint", index)
    end,
})
```

---

## 4. Particles/VFX, Helpers & Event Director (`src/api/36_events_director.lua`)

### Particle / VFX & Utility Wrappers

- Particles: `Game.SpawnParticle(effectName, x, y, z)` (fire-and-forget `ParticleEffect_Create`), `Game.SpawnParticleEmitter(effectName, x, y, z)` (returns a destroyable emitter handle from `ParticleEmitter_Create`), `Game.SpawnParticleOnActor(effectName, handle)`, `Game.DestroyParticle(emitterHandle)`, `Game.TriggerUIParticle(effectName, ...)`.
- Combat / EnvInfo / Splines:
  - `Game.AddGlobalEnemy(handle, weight, flags)`, `Game.RemoveGlobalEnemy(handle)`, `Game.SendMessageToTeam(actorHandle, message, extra)`
  - `Game.AddActorToGroup(handle, groupTokenPtr, duration)`, `Game.FindClosestMatchingActor(groupTokenPtr, x, y, z, excludeHandle)`, `Game.FindRandomActorInGroup(groupTokenPtr)` (`groupTokenPtr` is an engine pointer >= `0x10000` pointing to a 26-bit group ID)
  - `Game.GetSplinePoint(splineHandle, distance)`, `Game.GetSplineName(splineHandle)`

### Declarative World Event Director (Spider-Man PS4 Style)

Manage ambient street events with an automatic state machine: `idle -> active -> completed -> cleanup -> idle`.

| Function | Description |
| --- | --- |
| `Game.RegisterWorldEvent(def)` | Registers a proximity-triggered world event. |
| `Game.UnregisterWorldEvent(name)` | Cleans up and removes an event. |
| `Game.ClearWorldEvents()` | Cleans up and removes all events. |
| `Game.ListWorldEvents()` | Lists registered events. |
| `Game.StartWorldEvent(name)` | Forces an event to start immediately. |
| `Game.CompleteWorldEvent(name)` | Marks an active event completed and starts its cooldown. |
| `Game.ResetWorldEvent(name)` | Runs cleanup and resets cooldown to `0`. |

### Example: Dynamic Street Ambush

```lua
Game.RegisterWorldEvent({
    name = "TimesSquare_Ambush",
    pos = { 45, 0, -120 },
    triggerRadius = 20,
    cleanupDistance = 60,
    cooldown = 90,
    onStart = function(ctx)
        ctx.spawnParticle("fx_smoke_burst")
        local e1 = ctx.spawn("baddie_thug", 42, 0, -118)
        local e2 = ctx.spawn("baddie_thug", 48, 0, -122)
        if e1 then Game.AddGlobalEnemy(e1) end
        if e2 then Game.AddGlobalEnemy(e2) end
    end,
    onComplete = function(ctx)
        Game.ShowMessage("Ambush cleared!")
    end,
    onCleanup = function(ctx, reason)
        print("Event cleaned up:", reason)
    end,
})
```

> `ctx.spawnParticle` automatically tracks emitter handles and destroys them on completion or cleanup. `ctx.spawn` tracks handles created via `Game.CreateActor` in `event.spawned`.

---

## 5. Distance-Streamed Crowds & Pedestrians (`src/api/38_crowd.lua`)

Populate city maps with dozens of virtual pedestrian routes while capping simultaneously spawned actors (default **30** globally). Handles released outside `despawnRadius` are recycled via `Game.PlaceActor` when new virtual agents enter `spawnRadius`, and updates are time-sliced per tick.

| Function | Description |
| --- | --- |
| `Game.RegisterCrowdGroup(def)` | Registers a crowd group (`name`, `model`/`models`, `routes`/`waypoints`, `count`, `maxActive`, `spawnRadius`, `despawnRadius`, `speed`, `mode`, `updatesPerTick`). |
| `Game.RemoveCrowdGroup(name)` | Releases active handles and removes a crowd group. |
| `Game.ClearCrowdGroups()` | Removes all crowd groups. |
| `Game.ListCrowdGroups()` | Returns registered crowd groups in order. |
| `Game.SetCrowdMaxActive(limit)` | Updates the global active-actor cap (default `30`). |
| `Game.GetCrowdStats()` | Returns `{ groups, virtual, active, spawned, recycled, maxGlobalActive }`. |

### Example: City Sidewalk Crowd

```lua
Game.SetCrowdMaxActive(30)
Game.RegisterCrowdGroup({
    name = "MainStreet",
    models = {
        "DNAFile=characters/avg_ultronbotmba_npc.dnax",
        "DNAFile=characters/EMP_StormTrooper_Grunt_Ranged.dnax",
    },
    routes = {
        { { 10, 0, -5 }, { 35, 0, -5 } },
        { { 35, 0, 5 }, { 10, 0, 5 } },
    },
    count = 60,
    maxActive = 30,
    spawnRadius = 65,
    despawnRadius = 85,
    speed = 2.8,
    mode = "locomotion",
    updatesPerTick = 8,
})
```

> **Note:** Handle recycling avoids unbounded actor creation while streaming agents around the player. When a crowd group is removed or cleared, active and pooled actors are automatically despawned via `Game.KillActor` (`Kill` with `damageType = 15`). For vanilla playset townspeople (`Blockhead(...)`), DI3's native `TrafficQuarterback` system remains separate.

---

## 6. City Vehicle Traffic Lanes & Driver Mount/Dismount (`src/api/39_traffic.lua`)

Populate city roads with distance-streamed vehicles following smooth C1 quadratic Bezier corner fillets, plus wrappers over DI3's `Vehicle_*`, `BulletVehicle_*`, `TrafficActor_Recycle`, and `SendMessageToActor*` Script VM natives.

### Lane Management Functions

| Function | Description |
| --- | --- |
| `Game.RegisterTrafficLane(def)` | Registers a streamed vehicle lane (`name`, `model`/`models`, `lanes`/`waypoints`, `count`, `maxActive`, `spawnRadius`, `despawnRadius`, `speed`, `smoothTurns`, `cornerRadius`, `cornerSlowdown`, `turnRate`, `yawOffset`, `driveMode`). |
| `Game.RemoveTrafficLane(name)` | Recycles/despawns all active and pooled vehicles and removes the lane. |
| `Game.SetTrafficLaneEnabled(name, enabled)` | Pauses or resumes a lane (`false` zeroes active vehicle velocity). |
| `Game.RecycleAllTraffic()` | Releases all currently active lane vehicles back into their lane pools. |
| `Game.ClearTrafficLanes()` | Removes all traffic lanes. |
| `Game.ListTrafficLanes()` | Returns registered traffic lanes in order. |
| `Game.SetTrafficMaxActive(limit)` | Updates the global active-vehicle cap (default `16`). |
| `Game.GetTrafficStats()` | Returns `{ lanes, virtual, active, spawned, recycled, maxGlobalActive }`. |

### Vehicle & Driver Script VM Helpers

- **Vehicle queries & controls:** `Game.GetVehicleDriver(vehicleHandle)`, `Game.GetVehicleFromDriver(driverHandle)`, `Game.SetVehicleEnabled(vehicleHandle, enabled)`, `Game.VehicleForcePull(vehicleHandle, force)`, `Game.GetVehicleFwdDirection(vehicleHandle)`, `Game.GetVehicleUpDirection(vehicleHandle)`, `Game.GetVehicleNumPassengers(vehicleHandle)`, `Game.IsVehicleDrifting(vehicleHandle)`, `Game.PlayVehicleMusic(vehicleHandle)`, `Game.StopVehicleMusic(vehicleHandle)`, `Game.TrafficRecycleActor(handle)`.
- **Actor messaging & driver seat control:**
  - `Game.SendMessageToActor(msgName, toHandle, data)` / `Game.SendMessageToActorFromActor(msgName, toHandle, fromHandle, data)`
  - `Game.MountDriverToVehicle(vehicleHandle, driverHandle)` — dispatches `MountDriverToVehicle` (requires an actor carrying `AiAvatarDriver`, such as playable figure avatars).
  - `Game.DismountDriverFromVehicle(vehicleHandle, driverHandle)` — clears `LockedToMount` and dispatches `AiAvatarDriver`'s native `ForceDismountHash` (`0x5D6`) via `Crabe._actorDismount`.

### Example: Smooth City Road Loop

```lua
Game.SetTrafficMaxActive(16)
Game.RegisterTrafficLane({
    name = "Broadway_Northbound",
    models = {
        "ActorName=EMP_Townsperson_Landspeeder",
        "ActorName=OUT_MindWorkerCar",
    },
    lanes = {
        {
            { 0, 0, -80 },
            { 0, 0,  80 },
            { 60, 0, 80 },
            { 60, 0, -80 },
        },
    },
    count = 12,
    maxActive = 6,
    spawnRadius = 95,
    despawnRadius = 125,
    speed = 10.0,
    loop = true,
    smoothTurns = true,
    cornerRadius = 6.0,
    cornerSlowdown = 0.35,
})
```

---

## 7. In-Game Map Debug Overlay & Zero-Lag 3D Wireframes (`src/api/37_debug.lua` & `DrawBuffer`)

### Present-Time 3D World-Space Primitives (`Crabe.ImGui.Draw*3D`)

For zero-frame-lag 3D debug overlays, record world-space shapes into `DrawBuffer` during `onDraw`. `DrawBuffer::replay()` projects and clips them directly on the render thread during `IDXGISwapChain::Present` using the live camera `ViewProj` matrix:

```lua
Crabe.ImGui.DrawLine3D(x1, y1, z1, x2, y2, z2, 0xFF00FF00, 1.5)
Crabe.ImGui.DrawMarker3D(x, y, z, "Spawn A", 0xFF00FFFF)
Crabe.ImGui.DrawSphere3D(cx, cy, cz, 8.0, 0xFF00CCFF, 16, "Trigger")
Crabe.ImGui.DrawBox3D(cx, cy, cz, 4.0, 2.5, 4.0, 0xFFFFAA00, "RoomBox")
```

### WorldToScreen

```lua
local sx, sy, visible, depth = Crabe.Camera.WorldToScreen(x, y, z)
local u, v, normVisible = Crabe.Camera.WorldToScreenNormalized(x, y, z)
```

### Crabe.Debug

Whenever you use `Crabe.Debug.*` or register zones, events, patrols, crowds, or traffic lanes, a **Dev / Map Debug** entry is lazily added to `Crabe.Menu` with:

- **3D Wireframe Overlay toggle** rendering zones, events, waypoints, patrols, pedestrian states, and vehicle bounding boxes/lanes with zero camera lag.
- **Waypoints** (`SaveWaypoint`, `RemoveWaypoint`, `ListWaypoints`, `TeleportToWaypoint`).
- **Sky & Lights** (`AddLightWatch`, `RemoveLightWatch`, `ListLightWatches`) to inspect lights, apply presets, and test validated sky realm blends live.
- **Spawn** tab to spawn test actors near the player and despawn tracked actors cleanly via `Game.KillActor`.
- **Modular Inspector tabs** (`RegisterInspector`) — automatically populated by `Zones`, `Events`, `Nav`, `Crowd`, and `Traffic`.

```lua
Crabe.Debug.SetOverlayEnabled(true)
Crabe.Debug.SetPanelOpen(true)
Crabe.Debug.SaveWaypoint("TowerRoof", 120, 85, -45)
Crabe.Debug.AddLightWatch("StreetLamp_01", 6.0, 22.0)
```

---

## 8. Play Menu Custom Worlds (`src/api/40_playmenu.lua`)

`Crabe.Settings` cannot extend `PlaysetListWin32` because that screen uses `PopulateWorldCatagoryList` (game typo) instead of `BuildList`. `src/api/40_playmenu.lua` wraps `PopulateWorldCatagoryList` and `SelectItem` cleanly, requiring `PlaysetListWin32` as soon as `LevelSelectMenu` exists (plus chunk-patch and tick fallbacks).

| Function | Description |
| --- | --- |
| `Game.AddPlayMenuWorld(worldName, displayName, options)` | Adds a custom world row to the Play menu (or `options.filter = "ToyBox"` / `"*"`). Selects via `SaveLoad_SetPlaysetFilter` + `HandleWorldSelect`. |
| `Game.AddPlayMenuEntry(spec)` | Adds a custom action button `{ id, text, icon?, filter?, onSelect(screen, row) }`. |
| `Game.RemovePlayMenuWorld(worldName, filter)` | Removes a custom world or entry by name/id. |
| `Game.ClearPlayMenuWorlds()` | Clears all custom Play menu rows. |
| `Game.ListPlayMenuWorlds(filter)` | Returns registered entries, optionally filtered by `worldFilter`. |

```lua
Game.AddPlayMenuWorld("LMH_City_Test001", "Manhattan")
```

---

## 9. Pause / Options Menu Buttons and Submenus (`src/api/41_menus.lua`)

Works on any game list screen with a `BuildList` (`PauseMenu`, `InGameSettingsMenu`, `SettingsVideo`, ...). Rows go through `Crabe.Settings`, which also wraps the screen's `SelectItem` and `onKeyDown`: mod rows never reach the game's own handler. A submenu replaces the list in place (`listData` + `Rebuild`) and gets a Back row; cancel goes back one level, and the next `BuildList` drops any open page.

| Function | Description |
| --- | --- |
| `Game.AddMenuButton(screenName, spec)` | Adds a row: `{ id, text, icon?, after?, onSelect(screen,row) }`, or a submenu with `items = {specs}` / `items = function(screen) return specs end`, or a choice row with `choices, get, set`. |
| `Game.AddPauseMenuButton(spec)` | Same on `PauseMenu`, after `Scn_Pause_Options` by default. |
| `Game.AddSettingsMenuButton(spec)` | Same on `InGameSettingsMenu`; `SettingsMenu` (title screen) inherits it through its `BuildList`, so there the rows sit before Online / Video / Credits and `after` cannot target those title-screen-only rows. |
| `Game.RemoveMenuButton(screenName, id)` | Removes a row; shown on the next build. |

```lua
Game.AddPauseMenuButton({
    id = "MyMod_Tools", text = "Mod tools", icon = "MenuIcon_Options",
    items = {
        { id = "MyMod_Heal", text = "Heal", onSelect = function(screen) Crabe.write("heal!") end },
        { id = "MyMod_Speed", text = "Speed", choices = { "Normal", "Fast" },
          get = function() return speed end, set = function(_, _, i) speed = i end },
        { id = "MyMod_Close", text = "Close", onSelect = function(screen) screen:CleanupOnCancel() end },
    },
})
```

---

## 10. Toy Box Store Pages (`src/api/42_store.lua`)

The Toy Box store (`Game.OpenToyTree`, the `ToyStore` screen) reads every page through `UI_GetToyTreeGridData(name)` and asks lock state and purchases through `UI_GetItemArgumentsForPlayer`. `42_store.lua` wraps both natives once: mod pages and items are answered in Lua, every other page and lock goes to the game untouched. A page button is added to its parent page (the store root `IN3_ToyStore_Top` by default, or another mod page).

| Function | Description |
| --- | --- |
| `Game.AddStorePage(spec)` | Adds or replaces a page: `{ id, title, icon?, description?, parent?, items = { { id, name, cost?, icon?, description?, onBuy?, owned?, locked? } } }`. |
| `Game.RemoveStorePage(id)` | Removes a page; shown the next time the store is opened. |
| `Game.IsStoreItemOwned(pageId, itemId, playerId?)` | True once bought (or when `owned(playerId)` returns true). |

Buying checks and charges sparks (`UI_GetSparks` / `UI_IncrementSparks`), then calls `onBuy(playerId, itemId)`. Without an `owned` callback, ownership is per player and only lasts for the session: persist it yourself and return it from `owned`. A page with no items and no non-empty child page gets no button (the store cannot open an empty grid). Page and item ids are joined with `_`, so an id pair that collides with another page's lock name is rejected. Icons must be existing game icon names.

```lua
Game.AddStorePage({
    id = "MyMod_Shop", title = "My mod",
    items = {
        { id = "Jetpack", name = "Jetpack", cost = 500, description = "Unlocks the jetpack.",
          onBuy = function(playerId) Crabe.write("jetpack bought") end },
        { id = "Free", name = "Free gift" },
    },
})
```
