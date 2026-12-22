-- CrabeLoader
-- File description:
-- Particle/VFX helpers, Combat/EnvInfo/Spline Script VM wrappers, and a
-- declarative Spider-Man PS4-style world event director with lifecycle states
-- (idle -> active -> completed -> cleanup) and lazy Crabe.Debug integration.
--
-- Authors: @LucasLhomme

Game = Game or {}
Crabe = Crabe or {}
Crabe.EventsDirector = Crabe.EventsDirector or {}

local Director = Crabe.EventsDirector

Director._state = Director._state or {
    events = {},
    order = {},
    tickRegistered = false,
    inspectorInstalled = false,
}

local function callScriptNative(name, ...)
    if type(Crabe._callNative) ~= "function" then
        return false, nil
    end
    local results = { pcall(Crabe._callNative, name, ...) }
    if not results[1] or results[2] ~= true then
        return false, nil
    end
    return true, unpack(results, 3)
end

local function callActorNative(handle, name, ...)
    if type(handle) == "number" and handle ~= 0 and type(Crabe._callNativeForActor) == "function" then
        local results = { pcall(Crabe._callNativeForActor, handle, name, ...) }
        if not results[1] or results[2] ~= true then
            return false, nil
        end
        return true, unpack(results, 3)
    end
    return callScriptNative(name, ...)
end

local function normalizePoint(pos, y, z)
    if type(pos) == "table" then
        return tonumber(pos.x or pos[1]) or 0,
               tonumber(pos.y or pos[2]) or 0,
               tonumber(pos.z or pos[3]) or 0
    end
    return tonumber(pos) or 0, tonumber(y) or 0, tonumber(z) or 0
end

local function currentTime()
    if type(os) == "table" and type(os.clock) == "function" then
        return os.clock()
    end
    return 0
end

local function playerPosAndHandle(playerId)
    if type(Game.GetAvatarHandle) ~= "function" or type(Game.ActorPosition) ~= "function" then
        return nil
    end
    local okH, handle = pcall(Game.GetAvatarHandle, playerId)
    if not okH or type(handle) ~= "number" or handle == 0 then return nil end
    local okP, x, y, z = pcall(Game.ActorPosition, handle)
    if not okP or not x then return nil end
    return x, y, z, handle
end

--------------------------------------------------------------------------------
-- Particles / VFX helpers
--------------------------------------------------------------------------------

function Game.SpawnParticle(effectName, x, y, z, ownerHandle)
    if type(effectName) ~= "string" or effectName == "" then
        error("Game.SpawnParticle: effectName must be a non-empty string", 2)
    end
    local px, py, pz = normalizePoint(x, y, z)
    local owner = ownerHandle
    if owner == nil and type(Game.GetAvatarHandle) == "function" then
        local okH, h = pcall(Game.GetAvatarHandle)
        if okH and type(h) == "number" then owner = h end
    end
    -- ParticleEffect_Create (0x2F6590) is fire-and-forget and pushes no handle;
    -- use Game.SpawnParticleEmitter when you need a handle for Game.DestroyParticle.
    local ok, handle = callActorNative(owner, "ParticleEffect_Create", effectName, px, py, pz)
    if not ok then
        ok, handle = callActorNative(owner, "ParticleEmitter_Create", effectName, px, py, pz)
    end
    return ok, handle
end

-- Disassembly-verified ABI: ParticleEmitter_Create (0x2F68F0) pushes (effectName, x, y, z),
-- reads ownerHandle from [frame+0x34], and returns the destroyable emitter handle.
function Game.SpawnParticleEmitter(effectName, x, y, z, ownerHandle)
    if type(effectName) ~= "string" or effectName == "" then
        error("Game.SpawnParticleEmitter: effectName must be a non-empty string", 2)
    end
    local px, py, pz = normalizePoint(x, y, z)
    local owner = ownerHandle
    if owner == nil and type(Game.GetAvatarHandle) == "function" then
        local okH, h = pcall(Game.GetAvatarHandle)
        if okH and type(h) == "number" then owner = h end
    end
    return callActorNative(owner, "ParticleEmitter_Create", effectName, px, py, pz)
end

function Game.SpawnParticleOnActor(effectName, handle)
    if type(effectName) ~= "string" or effectName == "" then
        error("Game.SpawnParticleOnActor: effectName must be a non-empty string", 2)
    end
    if type(handle) ~= "number" then return false, nil end
    local ok, res = callActorNative(handle, "ParticleEffect_CreateFromActor", effectName, handle)
    if not ok then
        ok, res = callActorNative(handle, "ParticleEmitter_CreateFromActor", effectName, handle)
    end
    return ok, res
end

function Game.DestroyParticle(emitterHandle)
    if type(emitterHandle) ~= "number" then return false end
    return (callScriptNative("ParticleEmitter_Destroy", emitterHandle))
end

function Game.TriggerUIParticle(effectName, ...)
    if type(effectName) ~= "string" or effectName == "" then
        error("Game.TriggerUIParticle: effectName must be a non-empty string", 2)
    end
    local fn = Crabe.native and Crabe.native("UI_TriggerParticleEffect")
    if type(fn) ~= "function" then return false end
    local ok = pcall(fn, effectName, ...)
    return ok
end

--------------------------------------------------------------------------------
-- Combat / EnvInfo / Spline helpers
--------------------------------------------------------------------------------

-- Disassembly-verified ABI: Combat_AddGlobalEnemy (0xABA040) pops (flagsUint32, weightFloat, handle).
function Game.AddGlobalEnemy(handle, weight, flags)
    if type(handle) ~= "number" or handle == 0 then return false end
    return (callScriptNative("Combat_AddGlobalEnemy", handle, tonumber(weight) or 1.0, tonumber(flags) or 0))
end

-- Disassembly-verified ABI: Combat_RemoveGlobalEnemy (0xABA0E0) pops (handle).
function Game.RemoveGlobalEnemy(handle)
    if type(handle) ~= "number" or handle == 0 then return false end
    return (callScriptNative("Combat_RemoveGlobalEnemy", handle))
end

-- Disassembly-verified ABI: Combat_SendMessageToTeam (0xAB4580) pops (extra, messageString, actorHandle).
-- Dereferences the resolved actor without a null check, so actorHandle must be a valid non-zero handle.
function Game.SendMessageToTeam(actorHandle, message, extra)
    if type(actorHandle) ~= "number" or actorHandle == 0 or message == nil then return false end
    return (callScriptNative("Combat_SendMessageToTeam", actorHandle, tostring(message), extra or 0))
end

-- Disassembly-verified ABI: EnvInfo_AddActorToGroup (0xF7C2F0) pops (durationFloat, tokenPtr, handle).
-- Note: tokenPtr is an engine pointer whose first dword holds a 26-bit ID (& 0x3FFFFFF); bare small ints fault.
function Game.AddActorToGroup(handle, groupTokenPtr, duration)
    if type(handle) ~= "number" or handle == 0
       or type(groupTokenPtr) ~= "number" or groupTokenPtr < 0x10000 then
        return false
    end
    return (callScriptNative("EnvInfo_AddActorToGroup", handle, groupTokenPtr, tonumber(duration) or 0.0))
end

-- Disassembly-verified ABI: EnvInfo_FindClosestMatchingActor (0xF7C340) pops (excludeHandle, Vector3, tokenPtr).
function Game.FindClosestMatchingActor(groupTokenPtr, x, y, z, excludeHandle)
    if type(groupTokenPtr) ~= "number" or groupTokenPtr < 0x10000 then
        return nil
    end
    local px, py, pz = normalizePoint(x, y, z)
    local ok, found = callScriptNative("EnvInfo_FindClosestMatchingActor", groupTokenPtr, px, py, pz, tonumber(excludeHandle) or 0)
    if not ok or found == 0 then return nil end
    return found
end

-- Disassembly-verified ABI: EnvInfo_FindRandomActorInGroup (0xF7C3C0) pops (tokenPtr).
function Game.FindRandomActorInGroup(groupTokenPtr)
    if type(groupTokenPtr) ~= "number" or groupTokenPtr < 0x10000 then
        return nil
    end
    local ok, found = callScriptNative("EnvInfo_FindRandomActorInGroup", groupTokenPtr)
    if not ok or found == 0 then return nil end
    return found
end

function Game.GetSplinePoint(splineHandle, distance)
    if type(splineHandle) ~= "number" then return nil end
    local ok, x, y, z = callScriptNative("Spline_GetPointFromDistance", splineHandle, tonumber(distance) or 0.0)
    if not ok or x == nil then return nil end
    return x, y, z
end

function Game.GetSplineName(splineHandle)
    if type(splineHandle) ~= "number" then return nil end
    local ok, name = callScriptNative("Spline_GetName", splineHandle)
    if not ok then return nil end
    return name
end

--------------------------------------------------------------------------------
-- Declarative World Event Director (Spider-Man PS4-style dynamic events)
--------------------------------------------------------------------------------

local function makeContext(ev)
    return {
        event = ev,
        spawn = function(parameters, x, y, z, heading)
            local sx = tonumber(x) or ev.pos.x
            local sy = tonumber(y) or ev.pos.y
            local sz = tonumber(z) or ev.pos.z
            local handle = nil
            if type(Game.CreateActor) == "function" then
                local ok, created = pcall(Game.CreateActor, parameters, sx, sy, sz, heading or 0)
                if ok and created then
                    handle = created
                    ev.spawned[#ev.spawned + 1] = created
                end
            end
            return handle
        end,
        spawnParticle = function(effectName, x, y, z)
            local sx = tonumber(x) or ev.pos.x
            local sy = tonumber(y) or ev.pos.y
            local sz = tonumber(z) or ev.pos.z
            local ok, handle = Game.SpawnParticleEmitter(effectName, sx, sy, sz)
            if ok and type(handle) == "number" and handle ~= 0 then
                ev.emitters[#ev.emitters + 1] = handle
            end
            return ok, handle
        end,
        complete = function()
            return Game.CompleteWorldEvent(ev.name)
        end,
        cleanup = function()
            return Game.ResetWorldEvent(ev.name)
        end,
    }
end

local function destroyTrackedEmitters(ev)
    for _, h in ipairs(ev.emitters) do
        if type(h) == "number" and h ~= 0 then
            pcall(Game.DestroyParticle, h)
        end
    end
    ev.emitters = {}
end

local function despawnActor(handle)
    if type(handle) ~= "number" or handle == 0 then return false end
    if type(Game.KillActor) == "function" then
        local ok, res = pcall(Game.KillActor, handle, 15)
        return ok and res == true
    end
    return (callScriptNative("Kill", handle, 15))
end

local function cleanupEvent(ev, reason)
    if ev.state == "cleanup" then return end
    ev.state = "cleanup"
    local ctx = makeContext(ev)
    if type(ev.onCleanup) == "function" then
        pcall(ev.onCleanup, ctx, reason or "distance")
    end
    destroyTrackedEmitters(ev)
    for _, h in ipairs(ev.spawned) do
        pcall(despawnActor, h)
    end
    ev.spawned = {}
    ev.state = "idle"
end

--- Starts a registered world event immediately.
function Game.StartWorldEvent(name)
    local ev = Director._state.events[name]
    if not ev then return false end
    if ev.state == "active" then return false end
    ev.state = "active"
    ev.spawned = {}
    ev.emitters = {}
    ev.startedAt = currentTime()
    local ctx = makeContext(ev)
    if type(ev.onStart) == "function" then
        pcall(ev.onStart, ctx)
    end
    return true
end

--- Marks an active world event as completed and applies its cooldown.
function Game.CompleteWorldEvent(name)
    local ev = Director._state.events[name]
    if not ev then return false end
    if ev.state ~= "active" then return false end
    ev.state = "completed"
    ev.completedAt = currentTime()
    ev.cooldownUntil = ev.completedAt + (ev.cooldown or 0)
    local ctx = makeContext(ev)
    if type(ev.onComplete) == "function" then
        pcall(ev.onComplete, ctx)
    end
    destroyTrackedEmitters(ev)
    return true
end

--- Resets a world event back to idle, running onCleanup if needed.
function Game.ResetWorldEvent(name)
    local ev = Director._state.events[name]
    if not ev then return false end
    cleanupEvent(ev, "reset")
    ev.cooldownUntil = 0
    return true
end

local function installInspector()
    if Director._state.inspectorInstalled then return end
    if not Crabe.Debug or type(Crabe.Debug.RegisterInspector) ~= "function" then return end
    Director._state.inspectorInstalled = true

    Crabe.Debug.RegisterInspector("events", {
        title = "Events",
        drawOverlay = function()
            for _, name in ipairs(Director._state.order) do
                local ev = Director._state.events[name]
                if ev then
                    local col = 0xFFFFAA00
                    if ev.state == "active" then
                        col = 0xFF0044FF
                    elseif ev.state == "completed" then
                        col = 0xFF44FF44
                    elseif ev.enabled == false then
                        col = 0xAA888888
                    end
                    local p = ev.pos
                    Crabe.Debug.DrawSphereWireframe(p.x, p.y, p.z, ev.triggerRadius, col, 16,
                        string.format("%s [%s]", ev.name, ev.state))
                    if ev.cleanupDistance and ev.cleanupDistance > ev.triggerRadius then
                        Crabe.Debug.DrawSphereWireframe(p.x, p.y, p.z, ev.cleanupDistance, 0x558888AA, 12)
                    end
                    if #ev.spawned > 0 and type(Game.ActorPosition) == "function"
                       and type(Crabe.Debug.DrawLine) == "function" then
                        for i, handle in ipairs(ev.spawned) do
                            local okP, ax, ay, az = pcall(Game.ActorPosition, handle)
                            if okP and ax then
                                Crabe.Debug.DrawLine(p.x, p.y, p.z, ax, ay + 1.0, az, 0xFF5555FF, 1.2)
                                Crabe.Debug.DrawMarker(ax, ay + 2.0, az,
                                    string.format("%s#%d", ev.name, i), 0xFF5555FF)
                            end
                        end
                    end
                end
            end
        end,
        drawPanel = function()
            local imgui = Crabe.ImGui
            if not imgui then return end
            imgui.Text(string.format("World Events: %d", #Director._state.order))
            local toRemove = nil
            for _, name in ipairs(Director._state.order) do
                local ev = Director._state.events[name]
                if ev then
                    imgui.Text(string.format("%s [%s] (%d spawned, r=%.0f/%.0f)",
                        ev.name, ev.state, #ev.spawned, ev.triggerRadius, ev.cleanupDistance or 0))
                    imgui.SameLine()
                    if imgui.Button("TP##ev_" .. ev.name) then
                        local _, _, _, h = playerPosAndHandle()
                        if h and type(Game.PlaceActor) == "function" then
                            pcall(Game.PlaceActor, h, ev.pos.x, ev.pos.y, ev.pos.z)
                        end
                    end
                    imgui.SameLine()
                    if imgui.Button("Start##ev_" .. ev.name) then
                        Game.StartWorldEvent(ev.name)
                    end
                    imgui.SameLine()
                    if imgui.Button("Done##ev_" .. ev.name) then
                        Game.CompleteWorldEvent(ev.name)
                    end
                    imgui.SameLine()
                    if imgui.Button("Reset##ev_" .. ev.name) then
                        Game.ResetWorldEvent(ev.name)
                    end
                    imgui.SameLine()
                    if imgui.Button("Del##ev_" .. ev.name) then
                        toRemove = ev.name
                    end
                end
            end
            if toRemove then
                Game.UnregisterWorldEvent(toRemove)
            end
        end,
    })
end

function Director._update(nowOverride)
    local st = Director._state
    local now = nowOverride or currentTime()
    local px, py, pz = playerPosAndHandle()
    if not px then return end

    for _, name in ipairs(st.order) do
        local ev = st.events[name]
        if ev and ev.enabled ~= false then
            local dx, dy, dz = px - ev.pos.x, py - ev.pos.y, pz - ev.pos.z
            local distSq = dx * dx + dy * dy + dz * dz

            if ev.state == "idle" then
                if now >= (ev.cooldownUntil or 0) then
                    local r = ev.triggerRadius
                    if distSq <= r * r then
                        Game.StartWorldEvent(ev.name)
                    end
                end
            elseif ev.state == "active" then
                local cr = ev.cleanupDistance
                if cr and cr > 0 and distSq > cr * cr then
                    cleanupEvent(ev, "distance")
                elseif type(ev.onUpdate) == "function" then
                    pcall(ev.onUpdate, makeContext(ev), px, py, pz)
                end
            elseif ev.state == "completed" then
                if ev.cooldown and ev.cooldown > 0 and now >= (ev.cooldownUntil or 0) then
                    local cr = ev.cleanupDistance
                    if not cr or cr <= 0 or distSq > cr * cr then
                        cleanupEvent(ev, "cooldown")
                    end
                end
            end
        end
    end
end

function Director._ensureTick()
    if Crabe.Mod and type(Crabe.Mod.dispatchUpdate) == "function" then return end
    if Director._state.tickRegistered then return end
    if type(Game.onTick) == "function" then
        Director._state.tickRegistered = true
        Game.onTick(function()
            Director._update()
        end)
    end
end

--- Registers a declarative world event definition.
function Game.RegisterWorldEvent(def)
    if type(def) ~= "table" then
        error("Game.RegisterWorldEvent: def must be a table", 2)
    end
    if type(def.name) ~= "string" or def.name == "" then
        error("Game.RegisterWorldEvent: def.name must be a non-empty string", 2)
    end
    if type(def.pos) ~= "table" then
        error("Game.RegisterWorldEvent: def.pos must be a table {x, y, z}", 2)
    end

    local px, py, pz = normalizePoint(def.pos)
    local triggerRadius = tonumber(def.triggerRadius) or 20.0
    local cleanupDistance = tonumber(def.cleanupDistance) or (triggerRadius * 3.0)

    local ev = {
        name = def.name,
        pos = { x = px, y = py, z = pz },
        triggerRadius = triggerRadius,
        cleanupDistance = cleanupDistance,
        cooldown = tonumber(def.cooldown) or 60.0,
        enabled = def.enabled ~= false,
        onStart = def.onStart,
        onUpdate = def.onUpdate,
        onComplete = def.onComplete,
        onCleanup = def.onCleanup,
        state = "idle",
        spawned = {},
        emitters = {},
        startedAt = 0,
        completedAt = 0,
        cooldownUntil = 0,
    }

    local st = Director._state
    if not st.events[ev.name] then
        st.order[#st.order + 1] = ev.name
    end
    st.events[ev.name] = ev

    Director._ensureTick()
    installInspector()
    return ev
end

--- Removes a registered world event by name.
function Game.UnregisterWorldEvent(name)
    local st = Director._state
    local ev = st.events[name]
    if not ev then return false end
    cleanupEvent(ev, "unregister")
    st.events[name] = nil
    for i = #st.order, 1, -1 do
        if st.order[i] == name then
            table.remove(st.order, i)
        end
    end
    return true
end

--- Removes all registered world events.
function Game.ClearWorldEvents()
    local st = Director._state
    for _, name in ipairs(st.order) do
        local ev = st.events[name]
        if ev then
            cleanupEvent(ev, "clear")
        end
    end
    st.events = {}
    st.order = {}
end

--- Returns an ordered list of registered world events.
function Game.ListWorldEvents()
    local st = Director._state
    local out = {}
    for _, name in ipairs(st.order) do
        if st.events[name] then
            out[#out + 1] = st.events[name]
        end
    end
    return out
end
