-- CrabeLoader
-- File description:
-- Thin, safe Lua wrappers over Disney Infinity 3.0's verified UseNavMesh_* and
-- movement Script VM natives via Crabe._callNative, plus high-level MoveActorTo
-- and waypoint patrol helpers.
--
-- Authors: @LucasLhomme

Game = Game or {}
Crabe = Crabe or {}
Crabe.Navigation = Crabe.Navigation or {}

local Nav = Crabe.Navigation

Nav._state = Nav._state or {
    patrols = {},
    order = {},
    tickRegistered = false,
}

-- Calls a Script VM native via Crabe._callNative; returns ok, ... or false, nil on absence.
local function callScriptNative(name, ...)
    if type(Crabe._callNative) ~= "function" then
        return false, nil
    end
    local results = { pcall(Crabe._callNative, name, ...) }
    if not results[1] then
        return false, nil
    end
    local nativeOk = results[2] == true
    if not nativeOk then
        return false, nil
    end
    return true, unpack(results, 3)
end

-- Calls an actor-scoped Script VM native with ScriptFrame+0x34 set to handle.
local function callActorNative(handle, name, ...)
    if type(handle) ~= "number" or handle == 0 then
        return false, nil
    end
    if type(Crabe._callNativeForActor) == "function" then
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

--------------------------------------------------------------------------------
-- Low-level UseNavMesh_* wrappers (verified Script VM ABI)
--------------------------------------------------------------------------------

function Game.NavMeshActivate(handle)
    return (callActorNative(handle, "UseNavMesh_Activate"))
end

function Game.NavMeshDeactivate(handle)
    return (callActorNative(handle, "UseNavMesh_Deactivate"))
end

function Game.HasNavMesh(handle)
    local ok, res = callActorNative(handle, "UseNavMesh_HasNavMesh")
    return ok and (res == true or res == 1)
end

-- Disassembly-verified ABI: pushes (x, y, z, radiusFloat, flagsInt); returns (foundInt, rx, ry, rz).
function Game.NavMeshFindNearestSafePos(handle, x, y, z, searchRadius, flags)
    if type(handle) ~= "number" then return nil end
    local px, py, pz = normalizePoint(x, y, z)
    local r = tonumber(searchRadius) or 10.0
    local f = tonumber(flags) or 0
    local ok, found, rx, ry, rz = callActorNative(handle, "UseNavMesh_FindNearestSafeNavMeshPos", px, py, pz, r, f)
    if not ok or not found or found == 0 or rx == nil then return nil end
    return rx, ry, rz
end

-- Disassembly-verified ABI: UseNavMesh_GetPointOnMesh (0x14C08E0) pops Vector3
-- and pushes a boolean (0/1), not coordinates. Use NavMeshGetPointOnMeshY for Y-hinted queries.
function Game.NavMeshGetPointOnMesh(handle, x, y, z)
    if type(handle) ~= "number" then return false end
    local px, py, pz = normalizePoint(x, y, z)
    local ok, res = callActorNative(handle, "UseNavMesh_GetPointOnMesh", px, py, pz)
    return ok and (res == true or res == 1)
end

-- Disassembly-verified ABI: UseNavMesh_GetPointOnMesh_Y (0x14C0960) pops (yHintFloat, Vector3)
-- and returns (foundInt, rx, ry, rz).
function Game.NavMeshGetPointOnMeshY(handle, x, y, z, yHint)
    if type(handle) ~= "number" then return nil end
    local px, py, pz = normalizePoint(x, y, z)
    local hint = tonumber(yHint) or py
    local ok, found, rx, ry, rz = callActorNative(handle, "UseNavMesh_GetPointOnMesh_Y", px, py, pz, hint)
    if not ok or not found or found == 0 or rx == nil then return nil end
    return rx, ry, rz
end

function Game.NavMeshTestPointOnMesh(handle, x, y, z)
    if type(handle) ~= "number" then return false end
    local px, py, pz = normalizePoint(x, y, z)
    local ok, res = callActorNative(handle, "UseNavMesh_TestPointOnMesh", px, py, pz)
    return ok and (res == true or res == 1)
end

function Game.NavMeshSetDestination(handle, x, y, z)
    if type(handle) ~= "number" then return false end
    local px, py, pz = normalizePoint(x, y, z)
    return (callActorNative(handle, "UseNavMesh_SetDestination", px, py, pz))
end

-- Disassembly-verified ABI: UseNavMesh_ClearDestination (0x14C5A10) pops a pointer/token (0x332000).
-- Guard against missing/invalid pointers to avoid popping stack garbage or freeing invalid memory.
function Game.NavMeshClearDestination(handle, destToken)
    if type(handle) ~= "number" or handle == 0 then return false end
    if type(destToken) ~= "number" or destToken < 0x10000 then return false end
    return (callActorNative(handle, "UseNavMesh_ClearDestination", destToken))
end

-- Disassembly-verified ABI: UseNavMesh_ClearNavPath (0x14C01E0) pops uint32/int slot
-- (-1 clears all 3 slots 0..2; out-of-range values crash at 0x1466004).
function Game.NavMeshClearPath(handle, slot)
    if type(handle) ~= "number" or handle == 0 then return false end
    local s = slot == nil and -1 or math.floor(tonumber(slot) or -1)
    if s < -1 or s > 2 then
        return false
    end
    return (callActorNative(handle, "UseNavMesh_ClearNavPath", s))
end

-- Disassembly-verified push order: (x, y, z, radiusFloat).
function Game.NavMeshCreateObstruction(handle, x, y, z, radius)
    if type(handle) ~= "number" then return false end
    local px, py, pz = normalizePoint(x, y, z)
    return (callActorNative(handle, "UseNavMesh_CreateObstruction", px, py, pz, tonumber(radius) or 1.0))
end

function Game.NavMeshSetRadius(handle, radius)
    return (callActorNative(handle, "UseNavMesh_SetNavRadius", tonumber(radius) or 0.5))
end

function Game.NavMeshSetGoalRange(handle, range)
    return (callActorNative(handle, "UseNavMesh_SetGoalRange", tonumber(range) or 1.0))
end

--------------------------------------------------------------------------------
-- Low-level Movement / PathFollowing wrappers (verified Script VM ABI)
--------------------------------------------------------------------------------

-- MoveToPoint reads owner from ScriptFrame+0x34 and pops (speedFloat, Vector3).
-- Guards liveness when ActorPosition is available because 0x14DC8C9 dereferences [ecx] without a null check.
function Game.MoveToPoint(handle, x, y, z, speed)
    if type(handle) ~= "number" or handle == 0 then return false end
    if type(Crabe._actorPosition) == "function" then
        local okP, ax = pcall(Game.ActorPosition, handle)
        if not okP or ax == nil then return false end
    end
    local px, py, pz = normalizePoint(x, y, z)
    return (callActorNative(handle, "MoveToPoint", px, py, pz, tonumber(speed) or 1.0))
end

-- LocomotionMoveToPoint pops (speedFloat, Vector3, handle).
function Game.LocomotionMoveToPoint(handle, x, y, z, speed)
    if type(handle) ~= "number" then return false end
    local px, py, pz = normalizePoint(x, y, z)
    return (callScriptNative("LocomotionMoveToPoint", handle, px, py, pz, tonumber(speed) or 1.0))
end

function Game.PathFollowingStartMoveTo(handle, targetHandle, speed, flagA, flagB)
    if type(handle) ~= "number" then return false end
    return (callScriptNative("PathFollowing_StartMoveTo", handle, flagA and 1 or 0, targetHandle or handle, tonumber(speed) or 1.0, flagB and 1 or 0))
end

function Game.PathFollowingStopMoveTo(handle)
    if type(handle) ~= "number" then return false end
    return (callScriptNative("PathFollowing_StopMoveTo", handle))
end

-- MovementSetWaypoint pops (Vector3, handle).
function Game.MovementSetWaypoint(handle, x, y, z)
    if type(handle) ~= "number" then return false end
    local px, py, pz = normalizePoint(x, y, z)
    return (callScriptNative("MovementSetWaypoint", handle, px, py, pz))
end

function Game.MovementSetWaypointSpeed(handle, speed)
    if type(handle) ~= "number" then return false end
    return (callScriptNative("MovementSetWaypointSpeed", handle, tonumber(speed) or 1.0))
end

--------------------------------------------------------------------------------
-- High-level MoveActorTo & Patrol helpers
--------------------------------------------------------------------------------

--- Moves an actor toward (x, y, z), preferring NavMesh when available and falling back to direct movement.
function Game.MoveActorTo(handle, x, y, z, opts)
    if type(handle) ~= "number" or handle == 0 then
        return false, "invalid handle"
    end
    local options = type(opts) == "table" and opts or {}
    local px, py, pz = normalizePoint(x, y, z)
    local speed = options.speed and tonumber(options.speed) or nil

    if options.useNavMesh ~= false and Game.HasNavMesh(handle) then
        if options.radius then Game.NavMeshSetRadius(handle, options.radius) end
        if options.goalRange then Game.NavMeshSetGoalRange(handle, options.goalRange) end
        Game.NavMeshActivate(handle)
        if Game.NavMeshSetDestination(handle, px, py, pz) then
            return true, "navmesh"
        end
    end

    if options.mode == "locomotion" then
        if Game.LocomotionMoveToPoint(handle, px, py, pz, speed) then
            return true, "locomotion"
        end
    elseif options.mode == "path" then
        if Game.PathFollowingStartMoveTo(handle, options.targetHandle, speed) then
            return true, "path"
        end
    elseif options.mode == "waypoint" then
        if speed then Game.MovementSetWaypointSpeed(handle, speed) end
        if Game.MovementSetWaypoint(handle, px, py, pz) then
            return true, "waypoint"
        end
    end

    if Game.MoveToPoint(handle, px, py, pz, speed) then
        return true, "moveToPoint"
    end
    if Game.LocomotionMoveToPoint(handle, px, py, pz, speed) then
        return true, "locomotion"
    end
    return false, "unavailable"
end

local function currentTime()
    if type(os) == "table" and type(os.clock) == "function" then
        return os.clock()
    end
    return 0
end

function Nav._update(nowOverride)
    local st = Nav._state
    local now = nowOverride or currentTime()
    local posFn = Game.ActorPosition

    for i = #st.order, 1, -1 do
        local handle = st.order[i]
        local p = st.patrols[handle]
        if p and p.active and #p.waypoints > 0 then
            local wp = p.waypoints[p.index]
            if not p.dispatched then
                p.dispatched = true
                p.waitingUntil = nil
                Game.MoveActorTo(handle, wp.x, wp.y, wp.z, {
                    speed = p.speed,
                    useNavMesh = p.useNavMesh,
                    mode = p.mode,
                    goalRange = p.arrivalRadius,
                })
            elseif type(posFn) == "function" then
                local okP, ax, ay, az = pcall(posFn, handle)
                if okP and ax and ay and az then
                    local dx, dy, dz = ax - wp.x, ay - wp.y, az - wp.z
                    local distSq = dx * dx + dy * dy + dz * dz
                    local r = p.arrivalRadius
                    if distSq <= r * r then
                        if not p.waitingUntil then
                            if type(p.onReach) == "function" then
                                pcall(p.onReach, handle, p.index, wp)
                            end
                            p.waitingUntil = now + (p.waitSeconds or 0)
                        end
                        if now >= p.waitingUntil then
                            p.waitingUntil = nil
                            p.dispatched = false
                            if p.index < #p.waypoints then
                                p.index = p.index + 1
                            elseif p.loop then
                                p.index = 1
                            else
                                p.active = false
                                if type(p.onComplete) == "function" then
                                    pcall(p.onComplete, handle)
                                end
                            end
                        end
                    end
                end
            end
        end
    end
end

function Nav._ensureTick()
    if Crabe.Mod and type(Crabe.Mod.dispatchUpdate) == "function" then return end
    if Nav._state.tickRegistered then return end
    if type(Game.onTick) == "function" then
        Nav._state.tickRegistered = true
        Game.onTick(function()
            Nav._update()
        end)
    end
end

--- Starts patrolling an actor through a list of {x, y, z} waypoints.
function Game.StartPatrol(handle, waypoints, opts)
    if type(handle) ~= "number" or handle == 0 then
        error("Game.StartPatrol: handle must be a non-zero number", 2)
    end
    if type(waypoints) ~= "table" or #waypoints == 0 then
        error("Game.StartPatrol: waypoints must be a non-empty table", 2)
    end

    local normalized = {}
    for i, wp in ipairs(waypoints) do
        local x, y, z = normalizePoint(wp)
        normalized[i] = { x = x, y = y, z = z }
    end

    local options = type(opts) == "table" and opts or {}
    local st = Nav._state
    if not st.patrols[handle] then
        st.order[#st.order + 1] = handle
    end

    local patrol = {
        handle = handle,
        waypoints = normalized,
        index = 1,
        loop = options.loop ~= false,
        speed = options.speed,
        arrivalRadius = tonumber(options.arrivalRadius) or 2.0,
        waitSeconds = tonumber(options.wait) or 0.0,
        useNavMesh = options.useNavMesh,
        mode = options.mode,
        onReach = options.onReach,
        onComplete = options.onComplete,
        active = true,
        dispatched = false,
        waitingUntil = nil,
    }
    st.patrols[handle] = patrol
    Nav._ensureTick()
    return patrol
end

--- Stops an active patrol for the given actor handle.
function Game.StopPatrol(handle)
    local st = Nav._state
    local p = st.patrols[handle]
    if not p then return false end
    p.active = false
    st.patrols[handle] = nil
    for i = #st.order, 1, -1 do
        if st.order[i] == handle then
            table.remove(st.order, i)
        end
    end
    Game.NavMeshClearDestination(handle)
    Game.PathFollowingStopMoveTo(handle)
    return true
end

--- Returns a shallow ordered list of active patrol records.
function Game.ListPatrols()
    local st = Nav._state
    local out = {}
    for _, handle in ipairs(st.order) do
        if st.patrols[handle] then
            out[#out + 1] = st.patrols[handle]
        end
    end
    return out
end
