-- CrabeLoader
-- File description:
-- Vehicle & traffic helpers wrapping verified DI3 Script VM natives plus a
-- distance-streamed city traffic lane manager with actor pooling, 3D overlays,
-- and a "Traffic" debug tab registered into Crabe.Debug.
--
-- Authors: @LucasLhomme

Game = Game or {}
Crabe = Crabe or {}
Crabe.Traffic = Crabe.Traffic or {}

local Traffic = Crabe.Traffic

Traffic._state = Traffic._state or {
    lanes = {},
    order = {},
    maxGlobalActive = 16,
    totalSpawned = 0,
    totalRecycled = 0,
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

local function normalizePoint(pos, y, z)
    if type(pos) == "table" then
        return tonumber(pos.x or pos[1]) or 0,
               tonumber(pos.y or pos[2]) or 0,
               tonumber(pos.z or pos[3]) or 0
    end
    return tonumber(pos) or 0, tonumber(y) or 0, tonumber(z) or 0
end

local function normalizeLanes(def)
    local raw = {}
    if type(def.lanes) == "table" and #def.lanes > 0 then
        for _, lane in ipairs(def.lanes) do
            if type(lane) == "table" and #lane > 0 then
                raw[#raw + 1] = lane
            end
        end
    elseif type(def.waypoints) == "table" and #def.waypoints > 0 then
        raw[1] = def.waypoints
    end

    local out = {}
    for li, lane in ipairs(raw) do
        local norm = {}
        for wi, wp in ipairs(lane) do
            local x, y, z = normalizePoint(wp)
            norm[wi] = { x = x, y = y, z = z }
        end
        out[li] = norm
    end
    return out
end

local function normalizeModels(def)
    local out = {}
    if type(def.models) == "table" and #def.models > 0 then
        for _, m in ipairs(def.models) do
            if type(m) == "string" and m ~= "" then
                out[#out + 1] = m
            end
        end
    elseif type(def.model) == "string" and def.model ~= "" then
        out[1] = def.model
    end
    return out
end

local function currentTime()
    if type(os) == "table" and type(os.clock) == "function" then
        return os.clock()
    end
    return 0
end

local function playerPos()
    if type(Game.GetAvatarHandle) ~= "function" or type(Game.ActorPosition) ~= "function" then
        return nil
    end
    local okH, handle = pcall(Game.GetAvatarHandle)
    if not okH or type(handle) ~= "number" or handle == 0 then return nil end
    local okP, x, y, z = pcall(Game.ActorPosition, handle)
    if not okP or not x then return nil end
    return x, y, z, handle
end

local function distSq3(ax, ay, az, bx, by, bz)
    local dx, dy, dz = ax - bx, ay - by, az - bz
    return dx * dx + dy * dy + dz * dz
end

local function wrapAngle(a)
    local twoPi = math.pi * 2
    while a > math.pi do a = a - twoPi end
    while a < -math.pi do a = a + twoPi end
    return a
end

local function moveAngleToward(current, target, maxDelta)
    if not maxDelta or maxDelta <= 0 then return target end
    local diff = wrapAngle(target - current)
    if math.abs(diff) <= maxDelta then
        return target
    end
    if diff > 0 then
        return current + maxDelta
    end
    return current - maxDelta
end

local function appendRoutePoint(points, x, y, z, wpIndex, speedScale)
    local n = #points
    if n > 0 then
        local prev = points[n]
        local dx, dy, dz = x - prev.x, y - prev.y, z - prev.z
        local segLen = math.sqrt(dx * dx + dy * dy + dz * dz)
        if segLen < 0.05 then
            if speedScale and speedScale < (prev.speedScale or 1.0) then
                prev.speedScale = speedScale
            end
            return
        end
        points[n + 1] = {
            x = x,
            y = y,
            z = z,
            s = prev.s + segLen,
            wpIndex = wpIndex,
            speedScale = speedScale or 1.0,
        }
    else
        points[1] = {
            x = x,
            y = y,
            z = z,
            s = 0,
            wpIndex = wpIndex,
            speedScale = speedScale or 1.0,
        }
    end
end

-- Builds an arc-length parameterized route with C1 quadratic Bezier corner fillets
-- so vehicles steer smoothly around road bends instead of snapping 90 degrees at waypoints.
local function buildSmoothRoute(rawPoints, loop, cornerRadius, cornerSegments, cornerSlowdown)
    local n = #rawPoints
    local points = {}
    local isClosed = (loop == true) and (n >= 3)
    local segs = math.max(2, math.floor(tonumber(cornerSegments) or 6))
    local maxRadius = math.max(0, tonumber(cornerRadius) or 4.5)
    local slowdown = math.max(0, math.min(0.75, tonumber(cornerSlowdown) or 0.35))

    if n <= 2 or maxRadius <= 0.05 then
        for i = 1, n do
            local p = rawPoints[i]
            appendRoutePoint(points, p.x, p.y, p.z, i, 1.0)
        end
    else
        for i = 1, n do
            local curr = rawPoints[i]
            local isEndpoint = (not isClosed) and (i == 1 or i == n)
            if isEndpoint then
                appendRoutePoint(points, curr.x, curr.y, curr.z, i, 1.0)
            else
                local prev = rawPoints[((i - 2) % n) + 1]
                local nextP = rawPoints[(i % n) + 1]
                local ix, iy, iz = curr.x - prev.x, curr.y - prev.y, curr.z - prev.z
                local ox, oy, oz = nextP.x - curr.x, nextP.y - curr.y, nextP.z - curr.z
                local lenIn = math.sqrt(ix * ix + iy * iy + iz * iz)
                local lenOut = math.sqrt(ox * ox + oy * oy + oz * oz)
                local r = math.min(maxRadius, lenIn * 0.45, lenOut * 0.45)

                if lenIn > 0.01 and lenOut > 0.01 and r >= 0.1 then
                    ix, iy, iz = ix / lenIn, iy / lenIn, iz / lenIn
                    ox, oy, oz = ox / lenOut, oy / lenOut, oz / lenOut
                    local dot = ix * ox + iy * oy + iz * oz
                    if dot > 0.999 then
                        appendRoutePoint(points, curr.x, curr.y, curr.z, i, 1.0)
                    else
                        -- turnFactor = 0 on straight, ~0.5 on 90 deg, 1.0 on 180 deg.
                        local turnFactor = (1.0 - math.max(-1.0, math.min(1.0, dot))) * 0.5
                        local speedScale = math.max(0.45, 1.0 - turnFactor * slowdown * 2.0)
                        local p0x, p0y, p0z = curr.x - ix * r, curr.y - iy * r, curr.z - iz * r
                        local p2x, p2y, p2z = curr.x + ox * r, curr.y + oy * r, curr.z + oz * r
                        for k = 0, segs do
                            local t = k / segs
                            local mt = 1.0 - t
                            local bx = mt * mt * p0x + 2 * mt * t * curr.x + t * t * p2x
                            local by = mt * mt * p0y + 2 * mt * t * curr.y + t * t * p2y
                            local bz = mt * mt * p0z + 2 * mt * t * curr.z + t * t * p2z
                            local sc = (k == 0 or k == segs) and (1.0 - (1.0 - speedScale) * 0.5) or speedScale
                            appendRoutePoint(points, bx, by, bz, i, sc)
                        end
                    end
                else
                    appendRoutePoint(points, curr.x, curr.y, curr.z, i, 1.0)
                end
            end
        end
    end

    local totalLength = 0
    if #points >= 2 then
        totalLength = points[#points].s
        if isClosed then
            local last, first = points[#points], points[1]
            local dx, dy, dz = first.x - last.x, first.y - last.y, first.z - last.z
            local closeLen = math.sqrt(dx * dx + dy * dy + dz * dz)
            if closeLen > 0.01 then
                totalLength = totalLength + closeLen
            else
                isClosed = false
            end
        end
    end

    return {
        points = points,
        totalLength = totalLength,
        closed = isClosed,
    }
end

local function sampleSmoothRoute(sRoute, dist, dir)
    local pts = sRoute.points
    local count = #pts
    if count == 0 then
        return 0, 0, 0, 0, 0, 1, 1, 1.0
    end
    if count == 1 or sRoute.totalLength <= 0.001 then
        local p = pts[1]
        return p.x, p.y, p.z, 0, 0, 1, p.wpIndex or 1, 1.0
    end

    local total = sRoute.totalLength
    local d = dist
    if sRoute.closed then
        d = d % total
        if d < 0 then d = d + total end
    else
        if d < 0 then d = 0 end
        if d > total then d = total end
    end

    local aIdx, bIdx = 1, 2
    for i = 1, count - 1 do
        if d >= pts[i].s and d <= pts[i + 1].s then
            aIdx, bIdx = i, i + 1
            break
        end
        if i == count - 1 then
            aIdx = count
            bIdx = sRoute.closed and 1 or count
        end
    end

    local a = pts[aIdx]
    local b = pts[bIdx]
    local segStart = a.s
    local segEnd = (sRoute.closed and bIdx == 1) and total or b.s
    local segLen = segEnd - segStart
    local t = segLen > 0.0001 and ((d - segStart) / segLen) or 0
    if t < 0 then t = 0 elseif t > 1 then t = 1 end

    local x = a.x + (b.x - a.x) * t
    local y = a.y + (b.y - a.y) * t
    local z = a.z + (b.z - a.z) * t

    local dx, dy, dz = b.x - a.x, b.y - a.y, b.z - a.z
    local len = math.sqrt(dx * dx + dy * dy + dz * dz)
    local fx, fy, fz = 0, 0, 1
    if len > 0.0001 then
        local sign = (dir == -1) and -1 or 1
        fx, fy, fz = (dx / len) * sign, (dy / len) * sign, (dz / len) * sign
    end
    local speedScale = (a.speedScale or 1.0) + ((b.speedScale or 1.0) - (a.speedScale or 1.0)) * t
    return x, y, z, fx, fy, fz, b.wpIndex or a.wpIndex or 1, speedScale
end

local function countGlobalActive()
    local total = 0
    for _, name in ipairs(Traffic._state.order) do
        local lane = Traffic._state.lanes[name]
        if lane then
            total = total + lane.activeCount
        end
    end
    return total
end

--------------------------------------------------------------------------------
-- Verified Script VM Native Wrappers (TrafficActor_Recycle / Vehicle_*)
--------------------------------------------------------------------------------

-- Recycles a native TrafficQuarterback actor (0x67b2f0 -> TrafficActorBase).
function Game.TrafficRecycleActor(handle)
    if type(handle) ~= "number" or handle == 0 then return false end
    return (callScriptNative("TrafficActor_Recycle", handle))
end

-- Returns the vehicle actor handle currently driven by driverHandle, or nil.
function Game.GetVehicleFromDriver(driverHandle)
    if type(driverHandle) ~= "number" or driverHandle == 0 then return nil end
    local ok, veh = callScriptNative("GetVehicleFromDriver", driverHandle)
    if not ok or type(veh) ~= "number" or veh == 0 then return nil end
    return veh
end

-- Returns the driver actor handle of vehicleHandle, or nil.
function Game.GetVehicleDriver(vehicleHandle)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return nil end
    local ok, drv = callScriptNative("BulletVehicle_GetDriver", vehicleHandle)
    if not ok or type(drv) ~= "number" or drv == 0 then return nil end
    return drv
end

-- Enables or disables a BulletVehicle actor.
function Game.SetVehicleEnabled(vehicleHandle, enabled)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return false end
    return (callScriptNative("BulletVehicle_EnableVehicle", vehicleHandle, enabled == true))
end

-- Applies BulletVehicle_ForcePull impulse/factor to a vehicle actor.
function Game.VehicleForcePull(vehicleHandle, force)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return false end
    return (callScriptNative("BulletVehicle_ForcePull", vehicleHandle, tonumber(force) or 1.0))
end

-- Returns forward direction vector (fx, fy, fz) of a vehicle, or nil.
function Game.GetVehicleFwdDirection(vehicleHandle)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return nil end
    local ok, fx, fy, fz = callScriptNative("Vehicle_GetFwdDirection", vehicleHandle)
    if not ok or fx == nil then return nil end
    return fx, fy, fz
end

-- Returns up direction vector (ux, uy, uz) of a vehicle, or nil.
function Game.GetVehicleUpDirection(vehicleHandle)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return nil end
    local ok, ux, uy, uz = callScriptNative("Vehicle_GetUpDirection", vehicleHandle)
    if not ok or ux == nil then return nil end
    return ux, uy, uz
end

-- Returns passenger count for a vehicle, or 0.
function Game.GetVehicleNumPassengers(vehicleHandle)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return 0 end
    local ok, count = callScriptNative("Vehicle_GetNumPassengers", vehicleHandle)
    if not ok or type(count) ~= "number" then return 0 end
    return count
end

-- Returns whether a vehicle is currently drifting.
function Game.IsVehicleDrifting(vehicleHandle)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return false end
    local ok, res = callScriptNative("Vehicle_IsDrifting", vehicleHandle)
    return ok and (res == true or res == 1)
end

-- Plays or stops vehicle radio/music cues.
function Game.PlayVehicleMusic(vehicleHandle)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return false end
    return (callScriptNative("PlayVehicleMusic", vehicleHandle))
end

function Game.StopVehicleMusic(vehicleHandle)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return false end
    return (callScriptNative("StopVehicleMusic", vehicleHandle))
end

-- Sends a named actor message via Script VM SendMessageToActor (0x28DFA0).
-- Note: LIFO pop order in the engine expects (msgName, dataInt32, toHandle).
function Game.SendMessageToActor(msgName, toHandle, data)
    if type(msgName) ~= "string" or msgName == "" then return false end
    if type(toHandle) ~= "number" or toHandle == 0 then return false end
    return (callScriptNative("SendMessageToActor", msgName, tonumber(data) or 0, toHandle))
end

-- Sends a named actor message with a source actor via SendMessageToActorFromActor (0x28DFF0).
-- Note: LIFO pop order in the engine expects (msgName, dataInt32, toHandle, fromHandle).
function Game.SendMessageToActorFromActor(msgName, toHandle, fromHandle, data)
    if type(msgName) ~= "string" or msgName == "" then return false end
    if type(toHandle) ~= "number" or toHandle == 0 then return false end
    if type(fromHandle) ~= "number" or fromHandle == 0 then return false end
    return (callScriptNative("SendMessageToActorFromActor", msgName, tonumber(data) or 0, toHandle, fromHandle))
end

-- Mounts driverHandle into the driver seat of vehicleHandle via MountDriverToVehicle.
-- Requires driverHandle to carry an AiAvatarDriver component (playable avatars);
-- townspeople/grunts without it are silently skipped by the engine.
function Game.MountDriverToVehicle(vehicleHandle, driverHandle)
    if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return false end
    if type(driverHandle) ~= "number" or driverHandle == 0 then return false end
    return Game.SendMessageToActorFromActor("MountDriverToVehicle", vehicleHandle, driverHandle, 0)
end

-- Force-dismounts driverHandle (or the current driver of vehicleHandle when omitted)
-- by clearing LockedToMount and dispatching AiAvatarDriver ForceDismountHash (0x5D6).
function Game.DismountDriverFromVehicle(vehicleHandle, driverHandle)
    local target = driverHandle
    if type(target) ~= "number" or target == 0 then
        if type(vehicleHandle) ~= "number" or vehicleHandle == 0 then return false end
        target = Game.GetVehicleDriver(vehicleHandle)
    end
    if type(target) ~= "number" or target == 0 then return false end
    if type(Crabe._actorDismount) ~= "function" then return false end
    local ok, res = pcall(Crabe._actorDismount, target)
    return ok and res == true
end

--------------------------------------------------------------------------------
-- Distance-streamed City Vehicle Lane Pool
--------------------------------------------------------------------------------

local function advanceVehicleIndex(v)
    local n = #v.route
    if n <= 1 then return end
    if v.loop then
        v.wpIndex = (v.wpIndex % n) + 1
    else
        local nextIdx = v.wpIndex + v.dir
        if nextIdx > n then
            v.dir = -1
            nextIdx = n - 1
        elseif nextIdx < 1 then
            v.dir = 1
            nextIdx = 2
        end
        v.wpIndex = nextIdx
    end
end

local function despawnActor(handle)
    if type(handle) ~= "number" or handle == 0 then return false end
    local recycled = Game.TrafficRecycleActor(handle)
    -- TrafficActor_Recycle is a no-op for CreateActor handles without a TrafficActorBase component,
    -- so always fall through to KillActor to guarantee cleanup on Toy Box and custom maps.
    if type(Game.KillActor) == "function" then
        local ok, res = pcall(Game.KillActor, handle, 15)
        if ok and res == true then return true end
    end
    return recycled
end

local function setVehicleRotationY(handle, yawRad)
    if type(handle) ~= "number" or handle == 0 then return false end
    return (callScriptNative("ActorSetRotationY", handle, yawRad))
end

local function placeVehicle(handle, x, y, z, yawRad)
    if type(handle) ~= "number" or handle == 0 then return false end
    local yaw = yawRad or 0
    local half = -yaw * 0.5
    if callScriptNative("KinematicStatePlaceWithPositionAndOrientation",
                        handle, x, y, z, math.cos(half), 0.0, math.sin(half), 0.0) then
        return true
    end
    if type(Game.PlaceActor) == "function" then
        local okPlace, placed = pcall(Game.PlaceActor, handle, x, y, z)
        if okPlace and placed ~= false then
            setVehicleRotationY(handle, yaw)
            return true
        end
    end
    return false
end

local function setVehicleVelocity(handle, vx, vy, vz)
    if type(handle) ~= "number" or handle == 0 then return false end
    if callScriptNative("ActorSetVelocityWithoutGravityOverride", handle, vx, vy, vz) then
        return true
    end
    return (callScriptNative("ActorSetVelocity", handle, vx, vy, vz))
end

local function releaseHandle(lane, v, recycle)
    local handle = v.handle
    if not handle then return end

    setVehicleVelocity(handle, 0, 0, 0)
    if type(Game.PathFollowingStopMoveTo) == "function" then
        pcall(Game.PathFollowingStopMoveTo, handle)
    end
    if recycle then
        local bucket = lane.freeHandles[v.model]
        if not bucket then
            bucket = {}
            lane.freeHandles[v.model] = bucket
        end
        bucket[#bucket + 1] = handle
        Traffic._state.totalRecycled = Traffic._state.totalRecycled + 1
    end

    v.handle = nil
    v.active = false
    v.dispatched = false
    lane.activeCount = math.max(0, lane.activeCount - 1)
end

local function acquireHandle(lane, v)
    local bucket = lane.freeHandles[v.model]
    while bucket and #bucket > 0 do
        local reused = table.remove(bucket)
        local alive = true
        if type(Crabe._actorPosition) == "function" then
            local okPos, ax = pcall(Crabe._actorPosition, reused)
            alive = okPos and ax ~= nil
        end
        if alive and placeVehicle(reused, v.pos.x, v.pos.y, v.pos.z, v.heading or 0) then
            v.handle = reused
            v.active = true
            v.dispatched = false
            lane.activeCount = lane.activeCount + 1
            return reused
        end
    end

    if type(Game.CreateActor) ~= "function" then return nil end
    local okC, created = pcall(Game.CreateActor, v.model, v.pos.x, v.pos.y, v.pos.z, v.heading or 0)
    if okC and type(created) == "number" and created ~= 0 then
        v.handle = created
        v.active = true
        v.dispatched = false
        lane.activeCount = lane.activeCount + 1
        Traffic._state.totalSpawned = Traffic._state.totalSpawned + 1
        placeVehicle(created, v.pos.x, v.pos.y, v.pos.z, v.heading or 0)
        return created
    end
    return nil
end

local function advanceVehicleDist(lane, v, dt)
    local sr = v.smoothRoute
    if not sr or sr.totalLength <= 0.001 then
        return false
    end
    local _, _, _, _, _, _, _, speedScale = sampleSmoothRoute(sr, v.dist, v.dir)
    local step = lane.speed * speedScale * (dt or 0)
    local total = sr.totalLength
    if sr.closed then
        v.dir = 1
        v.dist = (v.dist + step) % total
    else
        local nextD = v.dist + step * (v.dir or 1)
        if nextD >= total then
            nextD = total
            v.dir = -1
        elseif nextD <= 0 then
            nextD = 0
            v.dir = 1
        end
        v.dist = nextD
    end
    return true
end

local function stepVirtualVehicle(lane, v, dt)
    if lane.smoothTurns and v.smoothRoute and v.smoothRoute.closed then
        if advanceVehicleDist(lane, v, dt) then
            local x, y, z, fx, fy, fz, wpIdx = sampleSmoothRoute(v.smoothRoute, v.dist, v.dir)
            v.pos.x, v.pos.y, v.pos.z = x, y, z
            v.dirVec.x, v.dirVec.y, v.dirVec.z = fx, fy, fz
            v.wpIndex = wpIdx
            local hDist = math.sqrt(fx * fx + fz * fz)
            if hDist > 0.0001 then
                local targetYaw = math.atan2(fx, fz) + (lane.yawOffset or 0)
                v.heading = moveAngleToward(v.heading or targetYaw, targetYaw, lane.turnRate * (dt or 0))
            end
        end
        return
    end
    if #v.route <= 1 then return end
    local target = v.route[v.wpIndex]
    local dx = target.x - v.pos.x
    local dy = target.y - v.pos.y
    local dz = target.z - v.pos.z
    local dSq = dx * dx + dy * dy + dz * dz
    local r = lane.arrivalRadius
    if dSq <= r * r then
        advanceVehicleIndex(v)
        return
    end
    local dist = math.sqrt(dSq)
    local move = math.min(dist, lane.speed * dt)
    if dist > 0.0001 then
        local inv = move / dist
        v.dirVec.x, v.dirVec.y, v.dirVec.z = dx / dist, dy / dist, dz / dist
        v.pos.x = v.pos.x + dx * inv
        v.pos.y = v.pos.y + dy * inv
        v.pos.z = v.pos.z + dz * inv
    end
end

local function updateActiveVehicle(lane, v, dt)
    local handle = v.handle
    if not handle then return end

    if type(Game.ActorPosition) == "function" then
        local okP, ax, ay, az = pcall(Game.ActorPosition, handle)
        if not okP or ax == nil then
            releaseHandle(lane, v, false)
            return
        end
        -- Only pull back the engine position in physics-driven velocity mode;
        -- in kinematic mode v.pos is authoritative so Bullet sleep/damping cannot stall movement.
        if lane.driveMode == "velocity" then
            v.pos.x, v.pos.y, v.pos.z = ax, ay, az
        end
    end

    if #v.route <= 1 then return end

    -- Smooth spline kinematic path: continuous Bezier corner fillets + turn-rate steering.
    if lane.driveMode ~= "velocity" and lane.smoothTurns and v.smoothRoute and #v.smoothRoute.points >= 3 then
        advanceVehicleDist(lane, v, dt)
        local nx, ny, nz, fx, fy, fz, wpIdx = sampleSmoothRoute(v.smoothRoute, v.dist, v.dir)
        v.dirVec.x, v.dirVec.y, v.dirVec.z = fx, fy, fz
        v.wpIndex = wpIdx
        local hDist = math.sqrt(fx * fx + fz * fz)
        local yaw = v.heading or 0
        if hDist > 0.0001 then
            local targetYaw = math.atan2(fx, fz) + (lane.yawOffset or 0)
            yaw = moveAngleToward(yaw, targetYaw, lane.turnRate * (dt or 0))
            v.heading = yaw
        end
        v.dispatched = true
        if placeVehicle(handle, nx, ny, nz, yaw) then
            v.pos.x, v.pos.y, v.pos.z = nx, ny, nz
        end
        return
    end

    local r = lane.arrivalRadius
    local rSq = r * r
    local wp, dx, dy, dz, dSq
    for _ = 1, 2 do
        wp = v.route[v.wpIndex]
        dx, dy, dz = wp.x - v.pos.x, wp.y - v.pos.y, wp.z - v.pos.z
        dSq = dx * dx + dy * dy + dz * dz
        if dSq > rSq then break end
        advanceVehicleIndex(v)
    end

    if dSq <= 0.0001 then
        setVehicleVelocity(handle, 0, 0, 0)
        return
    end

    local dist = math.sqrt(dSq)
    v.dirVec.x, v.dirVec.y, v.dirVec.z = dx / dist, dy / dist, dz / dist

    local hDist = math.sqrt(dx * dx + dz * dz)
    local targetYaw = hDist > 0.0001 and (math.atan2(dx, dz) + (lane.yawOffset or 0)) or (v.heading or 0)
    local yaw = (lane.smoothTurns and (dt or 0) > 0)
        and moveAngleToward(v.heading or targetYaw, targetYaw, lane.turnRate * dt)
        or targetYaw
    v.heading = yaw

    v.dispatched = true
    if lane.driveMode == "velocity" then
        if hDist > 0.0001 then
            setVehicleRotationY(handle, yaw)
            local invH = lane.speed / hDist
            setVehicleVelocity(handle, dx * invH, 0, dz * invH)
        end
    else
        local step = math.min(dist, lane.speed * (dt or 0))
        local nx, ny, nz = v.pos.x, v.pos.y, v.pos.z
        if step > 0 then
            local inv = step / dist
            nx = v.pos.x + dx * inv
            ny = v.pos.y + dy * inv
            nz = v.pos.z + dz * inv
        end
        if placeVehicle(handle, nx, ny, nz, yaw) then
            v.pos.x, v.pos.y, v.pos.z = nx, ny, nz
        end
    end
end

local function installInspector()
    if Traffic._state.inspectorInstalled then return end
    if not Crabe.Debug or type(Crabe.Debug.RegisterInspector) ~= "function" then return end
    Traffic._state.inspectorInstalled = true

    Crabe.Debug.RegisterInspector("traffic", {
        title = "Traffic",
        drawOverlay = function()
            for _, name in ipairs(Traffic._state.order) do
                local lane = Traffic._state.lanes[name]
                if lane and lane.enabled ~= false then
                    if type(Crabe.Debug.DrawPath3D) == "function" then
                        local drawList = (lane.smoothTurns and lane.smoothRoutes) or lane.routes
                        for ri, route in ipairs(drawList) do
                            local pts = route.points or route
                            local isClosed = (route.closed ~= nil) and route.closed or (lane.loop ~= false)
                            Crabe.Debug.DrawPath3D(pts, 0xFF00AAFF, isClosed,
                                ri == 1 and (lane.name .. " lane") or nil)
                        end
                    end
                    for _, v in ipairs(lane.vehicles) do
                        local x, y, z = v.pos.x, v.pos.y, v.pos.z
                        local fx, fy, fz = v.dirVec.x, v.dirVec.y, v.dirVec.z
                        if v.active and v.handle then
                            if type(Game.ActorPosition) == "function" then
                                local okP, ax, ay, az = pcall(Game.ActorPosition, v.handle)
                                if okP and ax then x, y, z = ax, ay, az end
                            end
                            local nfx, nfy, nfz = Game.GetVehicleFwdDirection(v.handle)
                            if nfx then fx, fy, fz = nfx, nfy, nfz end
                            if type(Crabe.Debug.DrawBoxWireframe) == "function" then
                                Crabe.Debug.DrawBoxWireframe(x, y + 0.9, z, 1.2, 0.9, 2.2, 0xFF00CCFF,
                                    string.format("%s#%d", lane.name, v.id))
                            end
                            if type(Crabe.Debug.DrawLine) == "function" then
                                Crabe.Debug.DrawLine(x, y + 1.0, z,
                                    x + fx * 4.0, y + 1.0 + fy * 4.0, z + fz * 4.0,
                                    0xFF44FF44, 2.0)
                            end
                        else
                            Crabe.Debug.DrawMarker(x, y + 1.2, z,
                                string.format("%s#%d [virt]", lane.name, v.id), 0xAA888888)
                        end
                    end
                end
            end
        end,
        drawPanel = function()
            local imgui = Crabe.ImGui
            if not imgui then return end
            local stats = Game.GetTrafficStats()
            imgui.Text(string.format(
                "Lanes: %d | Virtual: %d | Active: %d / %d",
                stats.lanes, stats.virtual, stats.active, stats.maxGlobalActive
            ))
            imgui.Text(string.format(
                "Spawned: %d | Recycled: %d",
                stats.spawned, stats.recycled
            ))
            local _, _, _, avatar = playerPos()
            local playerVeh = avatar and Game.GetVehicleFromDriver(avatar) or nil
            if playerVeh then
                local pax = Game.GetVehicleNumPassengers(playerVeh)
                local drift = Game.IsVehicleDrifting(playerVeh)
                imgui.Text(string.format("Player Vehicle: #%d (pax=%d, drift=%s)",
                    playerVeh, pax, drift and "YES" or "NO"))
                if imgui.Button("Recycle Veh##trf_cur") then
                    Game.TrafficRecycleActor(playerVeh)
                end
                imgui.SameLine()
                if imgui.Button("ForcePull##trf_cur") then
                    Game.VehicleForcePull(playerVeh, 2.0)
                end
            else
                imgui.TextDisabled("Player Vehicle: none")
            end
            imgui.Separator()
            local toRemove = nil
            for _, name in ipairs(Traffic._state.order) do
                local lane = Traffic._state.lanes[name]
                if lane then
                    local stateTag = lane.enabled == false and "PAUSED" or "ON"
                    imgui.Text(string.format("%s [%s]: %d/%d active",
                        lane.name, stateTag, lane.activeCount, #lane.vehicles))
                    imgui.SameLine()
                    if imgui.Button((lane.enabled == false and "Resume" or "Pause") .. "##trf_tgl_" .. lane.name) then
                        Game.SetTrafficLaneEnabled(lane.name, lane.enabled == false)
                    end
                    imgui.SameLine()
                    if imgui.Button("TP##trf_tp_" .. lane.name) and lane.vehicles[1] and avatar
                       and type(Game.PlaceActor) == "function" then
                        local p = lane.vehicles[1].pos
                        pcall(Game.PlaceActor, avatar, p.x, p.y, p.z)
                    end
                    imgui.SameLine()
                    if imgui.Button("Recycle##trf_rec_" .. lane.name) then
                        for _, v in ipairs(lane.vehicles) do
                            if v.active then releaseHandle(lane, v, true) end
                        end
                    end
                    imgui.SameLine()
                    if imgui.Button("Del##trf_" .. lane.name) then
                        toRemove = lane.name
                    end
                    lane.speed = imgui.SliderFloat("Spd##trf_" .. lane.name, lane.speed, 1.0, 30.0)
                    lane.maxActive = math.floor(imgui.SliderFloat("Max##trf_" .. lane.name, lane.maxActive, 0, 32))
                    lane.spawnRadius = imgui.SliderFloat("SpawnR##trf_" .. lane.name, lane.spawnRadius, 15.0, 250.0)
                    lane.despawnRadius = imgui.SliderFloat("DespR##trf_" .. lane.name, lane.despawnRadius, lane.spawnRadius, 300.0)
                end
            end
            if toRemove then
                Game.RemoveTrafficLane(toRemove)
            end
        end,
    })
end

function Traffic._update(nowOverride, playerPosOverride)
    local st = Traffic._state
    local now = nowOverride or currentTime()
    local px, py, pz
    if type(playerPosOverride) == "table" then
        px, py, pz = normalizePoint(playerPosOverride)
    else
        px, py, pz = playerPos()
    end
    if not px then return end

    local globalActive = countGlobalActive()
    for _, name in ipairs(st.order) do
        local lane = st.lanes[name]
        if lane and lane.enabled ~= false and #lane.vehicles > 0 then
            local dt = now - (lane.lastTime or now)
            if dt < 0 then dt = 0 end
            if dt > 0.5 then dt = 0.5 end
            lane.lastTime = now

            local despawnSq = lane.despawnRadius * lane.despawnRadius
            local spawnSq = lane.spawnRadius * lane.spawnRadius

            for _, v in ipairs(lane.vehicles) do
                if v.active then
                    if distSq3(px, py, pz, v.pos.x, v.pos.y, v.pos.z) > despawnSq then
                        releaseHandle(lane, v, true)
                        globalActive = math.max(0, globalActive - 1)
                    else
                        -- Update every active vehicle each tick so velocity/kinematic steering stays smooth.
                        updateActiveVehicle(lane, v, dt)
                    end
                end
            end

            local total = #lane.vehicles
            local budget = math.min(total, lane.updatesPerTick)
            for _ = 1, budget do
                lane.cursor = (lane.cursor % total) + 1
                local v = lane.vehicles[lane.cursor]
                if not v.active then
                    local dSq = distSq3(px, py, pz, v.pos.x, v.pos.y, v.pos.z)
                    if dSq <= spawnSq and lane.activeCount < lane.maxActive and globalActive < st.maxGlobalActive then
                        if acquireHandle(lane, v) then
                            globalActive = globalActive + 1
                            updateActiveVehicle(lane, v, dt)
                        end
                    else
                        stepVirtualVehicle(lane, v, dt)
                    end
                end
            end
        end
    end
end

function Traffic._ensureTick()
    if Crabe.Mod and type(Crabe.Mod.dispatchUpdate) == "function" then return end
    if Traffic._state.tickRegistered then return end
    if type(Game.onTick) == "function" then
        Traffic._state.tickRegistered = true
        Game.onTick(function()
            Traffic._update()
        end)
    end
end

-- Registers a distance-streamed vehicle traffic lane group.
function Game.RegisterTrafficLane(def)
    if type(def) ~= "table" then
        error("Game.RegisterTrafficLane: def must be a table", 2)
    end
    if type(def.name) ~= "string" or def.name == "" then
        error("Game.RegisterTrafficLane: def.name must be a non-empty string", 2)
    end
    local models = normalizeModels(def)
    if #models == 0 then
        error("Game.RegisterTrafficLane: def.model or def.models must be non-empty", 2)
    end
    local routes = normalizeLanes(def)
    if #routes == 0 then
        error("Game.RegisterTrafficLane: def.lanes or def.waypoints must be non-empty", 2)
    end

    local st = Traffic._state
    if st.lanes[def.name] then
        Game.RemoveTrafficLane(def.name)
    end

    local count = math.max(1, math.floor(tonumber(def.count) or #routes))
    local maxActive = math.max(0, math.floor(tonumber(def.maxActive) or st.maxGlobalActive))
    local spawnRadius = tonumber(def.spawnRadius) or 90.0
    local despawnRadius = tonumber(def.despawnRadius) or math.max(spawnRadius + 25.0, 115.0)
    local loop = def.loop ~= false

    local yawOffset = tonumber(def.yawOffset) or 0
    local smoothTurns = def.smoothTurns ~= false
    local cornerRadius = tonumber(def.cornerRadius) or 4.5
    local cornerSegments = math.max(2, math.floor(tonumber(def.cornerSegments) or 6))
    local cornerSlowdown = tonumber(def.cornerSlowdown) or 0.35
    local turnRate = tonumber(def.turnRate) or math.rad(180)
    -- Default to kinematic (KinematicStatePlaceWithPositionAndOrientation) because parked
    -- BulletVehicle actors cancel linear velocity from ActorSetVelocity without an AI driver.
    local driveMode = (def.driveMode == "velocity") and "velocity" or "kinematic"
    local smoothRoutes = {}
    for ri, route in ipairs(routes) do
        smoothRoutes[ri] = buildSmoothRoute(route, loop, cornerRadius, cornerSegments, cornerSlowdown)
    end
    local vehicles = {}
    for i = 1, count do
        local routeIdx = ((i - 1) % #routes) + 1
        local route = routes[routeIdx]
        local sr = smoothRoutes[routeIdx]
        local startIdx = ((i - 1) % #route) + 1
        local nextIdx = #route > 1 and ((startIdx % #route) + 1) or 1
        local a, b = route[startIdx], route[nextIdx]
        local frac = ((i - 1) % 4) * 0.2
        local px, py, pz
        local fx, fy, fz = 0, 0, 1
        local startDist = 0
        if smoothTurns and sr and sr.closed and sr.totalLength > 0.001 then
            local perRoute = math.max(1, math.ceil(count / #routes))
            local slotIdx = math.floor((i - 1) / #routes)
            startDist = (slotIdx / perRoute) * sr.totalLength
            px, py, pz, fx, fy, fz, nextIdx = sampleSmoothRoute(sr, startDist, 1)
        else
            local dx, dy, dz = b.x - a.x, b.y - a.y, b.z - a.z
            local len = math.sqrt(dx * dx + dy * dy + dz * dz)
            if len > 0.0001 then
                fx, fy, fz = dx / len, dy / len, dz / len
            end
            px = a.x + dx * frac
            py = a.y + dy * frac
            pz = a.z + dz * frac
        end
        local heading = math.atan2(fx, fz) + yawOffset
        vehicles[i] = {
            id = i,
            model = models[((i - 1) % #models) + 1],
            route = route,
            smoothRoute = sr,
            dist = startDist,
            wpIndex = nextIdx,
            dir = 1,
            loop = loop,
            heading = heading,
            pos = { x = px, y = py, z = pz },
            dirVec = { x = fx, y = fy, z = fz },
            handle = nil,
            active = false,
            dispatched = false,
        }
    end

    local lane = {
        name = def.name,
        models = models,
        routes = routes,
        smoothRoutes = smoothRoutes,
        vehicles = vehicles,
        freeHandles = {},
        activeCount = 0,
        maxActive = maxActive,
        spawnRadius = spawnRadius,
        despawnRadius = despawnRadius,
        speed = tonumber(def.speed) or 8.0,
        arrivalRadius = tonumber(def.arrivalRadius) or 3.0,
        loop = loop,
        driveMode = driveMode,
        yawOffset = yawOffset,
        smoothTurns = smoothTurns,
        cornerRadius = cornerRadius,
        cornerSegments = cornerSegments,
        cornerSlowdown = cornerSlowdown,
        turnRate = turnRate,
        useNavMesh = def.useNavMesh == true,
        mode = def.mode or "moveToPoint",
        updatesPerTick = math.max(1, math.floor(tonumber(def.updatesPerTick) or 8)),
        enabled = def.enabled ~= false,
        cursor = 0,
        lastTime = currentTime(),
    }

    st.lanes[lane.name] = lane
    st.order[#st.order + 1] = lane.name
    Traffic._ensureTick()
    installInspector()
    return lane
end

-- Removes a traffic lane and despawns/recycles its active and pooled actors.
function Game.RemoveTrafficLane(name)
    local st = Traffic._state
    local lane = st.lanes[name]
    if not lane then return false end
    for _, v in ipairs(lane.vehicles) do
        if v.active then
            local h = v.handle
            releaseHandle(lane, v, false)
            despawnActor(h)
        end
    end
    for _, bucket in pairs(lane.freeHandles) do
        for _, h in ipairs(bucket) do
            despawnActor(h)
        end
    end
    lane.freeHandles = {}
    st.lanes[name] = nil
    for i = #st.order, 1, -1 do
        if st.order[i] == name then
            table.remove(st.order, i)
        end
    end
    return true
end

function Game.SetTrafficLaneEnabled(name, enabled)
    local lane = Traffic._state.lanes[name]
    if not lane then return false end
    local on = enabled == true
    lane.enabled = on
    if not on then
        for _, v in ipairs(lane.vehicles) do
            if v.active and v.handle then
                setVehicleVelocity(v.handle, 0, 0, 0)
            end
        end
    end
    return true
end

function Game.RecycleAllTraffic()
    local recycled = 0
    for _, name in ipairs(Traffic._state.order) do
        local lane = Traffic._state.lanes[name]
        if lane then
            for _, v in ipairs(lane.vehicles) do
                if v.active then
                    releaseHandle(lane, v, true)
                    recycled = recycled + 1
                end
            end
        end
    end
    return recycled
end

function Game.ClearTrafficLanes()
    local names = {}
    for _, name in ipairs(Traffic._state.order) do
        names[#names + 1] = name
    end
    for _, name in ipairs(names) do
        Game.RemoveTrafficLane(name)
    end
end

function Game.ListTrafficLanes()
    local out = {}
    for _, name in ipairs(Traffic._state.order) do
        if Traffic._state.lanes[name] then
            out[#out + 1] = Traffic._state.lanes[name]
        end
    end
    return out
end

function Game.SetTrafficMaxActive(limit)
    local n = math.max(0, math.floor(tonumber(limit) or 16))
    Traffic._state.maxGlobalActive = n
    return n
end

function Game.GetTrafficStats()
    local st = Traffic._state
    local virtual, active = 0, 0
    for _, name in ipairs(st.order) do
        local lane = st.lanes[name]
        if lane then
            virtual = virtual + #lane.vehicles
            active = active + lane.activeCount
        end
    end
    return {
        lanes = #st.order,
        virtual = virtual,
        active = active,
        spawned = st.totalSpawned,
        recycled = st.totalRecycled,
        maxGlobalActive = st.maxGlobalActive,
    }
end
