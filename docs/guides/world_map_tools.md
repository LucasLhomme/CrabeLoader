# World Map Tools Guide

This guide covers the world/map modding APIs added in **CrabeLoader v1.2.0** for custom maps, day/night cycles, interior transitions, NPC patrols, VFX, dynamic world events, and in-game debugging.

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

> **Note:** Handle recycling avoids unbounded actor creation, though full engine-side deletion of unused handles requires a future `DestroyActor` / `TrafficActor_Recycle` C++ binding. For classic city townspeople (`Blockhead(...)`), DI3's native `TrafficQuarterback` system is separate and not yet wrapped.

---

## 6. In-Game Map Debug Overlay (`src/api/37_debug.lua` & `src/api/26_camera.lua`)

### WorldToScreen

```lua
local sx, sy, visible, depth = Crabe.Camera.WorldToScreen(x, y, z)
local u, v, normVisible = Crabe.Camera.WorldToScreenNormalized(x, y, z)
```

### Crabe.Debug

Whenever you use `Crabe.Debug.*`, `Game.AddZoneTrigger`, or `Game.RegisterWorldEvent`, a **Dev / Map Debug** entry is lazily added to `Crabe.Menu` with:

- **Overlay toggle** for 3D wireframes projected through `WorldToScreen` (zones, events, custom markers).
- **Waypoints** (`SaveWaypoint`, `RemoveWaypoint`, `ListWaypoints`, `TeleportToWaypoint`).
- **Light watches** (`AddLightWatch`, `RemoveLightWatch`, `ListLightWatches`) to tweak intensity/falloff live.
- **Inspector tabs** (`RegisterInspector`) — automatically populated by `zones` (TP / Fire / Enable) and `events` (TP / Start / Complete / Reset).

```lua
Crabe.Debug.SetOverlayEnabled(true)
Crabe.Debug.SetPanelOpen(true)
Crabe.Debug.SaveWaypoint("TowerRoof", 120, 85, -45)
Crabe.Debug.AddLightWatch("StreetLamp_01", 6.0, 22.0)
```
