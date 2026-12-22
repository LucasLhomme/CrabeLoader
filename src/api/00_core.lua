-- CrabeLoader
-- File description:
-- Creates the Crabe and Game namespaces and the write path every other module reports through.
-- Loaded first by tools/embed_api.py, so nothing here may depend on a later module existing.
-- Declares no gameplay call; those start at src/api/10_game.lua.
--
-- Authors: @LucasLhomme

Crabe = Crabe or {}
Crabe.version = "1.2.0"
Crabe.versionMajor = 1
Crabe.versionMinor = 2
Crabe.versionPatch = 0

Crabe._lines = {}
Crabe._maxLines = 200

-- Appends a line to the internal log buffer, trimming excess lines beyond capacity.
function Crabe.write(line)
    local lines = Crabe._lines
    lines[#lines + 1] = tostring(line)

    while #lines > Crabe._maxLines do
        table.remove(lines, 1)
    end
end

-- Flushes and returns all buffered log lines concatenated with newlines.
function Crabe.flush()
    local lines = Crabe._lines
    if #lines == 0 then return "" end

    local joined = table.concat(lines, "\n")
    Crabe._lines = {}
    return joined
end

if not Crabe._printHooked then
    Crabe._printHooked = true
    local originalPrint = print

    print = function(...)
        local parts = {}
        for i = 1, select("#", ...) do
            parts[i] = tostring((select(i, ...)))
        end
        Crabe.write(table.concat(parts, "\t"))

        if originalPrint then originalPrint(...) end
    end
end

Crabe._windowMode = "borderless"

-- Sets the window display mode to borderless or windowed.
function Crabe.SetWindowMode(mode)
    if mode ~= "windowed" and mode ~= "borderless" then
        error("Crabe.SetWindowMode: expected 'windowed' or 'borderless', got '" .. tostring(mode) .. "'", 2)
    end

    Crabe._setWindowModeNative(mode)
    Crabe._windowMode = mode
    return true
end

-- Returns the active window display mode from native state.
function Crabe.GetWindowMode()
    if type(Crabe._getWindowModeNative) == "function" then
        return Crabe._getWindowModeNative()
    end
    return Crabe._windowMode
end

-- Caps the game frame rate; 0 or nil removes the cap.
function Crabe.SetFrameLimit(fps)
    fps = tonumber(fps) or 0
    if fps < 0 then
        error("Crabe.SetFrameLimit: expected 0 (unlimited) or a positive FPS, got " .. tostring(fps), 2)
    end
    if type(Crabe._setFrameLimitNative) ~= "function" then
        error("Crabe.SetFrameLimit: the frame limiter is not available in this Lua state", 2)
    end
    Crabe._setFrameLimitNative(math.floor(fps))
    return Crabe.GetFrameLimit()
end

-- Returns the current frame rate cap, 0 when unlimited.
function Crabe.GetFrameLimit()
    if type(Crabe._getFrameLimitNative) == "function" then
        return Crabe._getFrameLimitNative() or 0
    end
    return 0
end

-- Returns the presented frames per second measured at Present.
function Crabe.GetRenderFps()
    if type(Crabe._getRenderFpsNative) == "function" then
        return Crabe._getRenderFpsNative() or 0
    end
    return 0
end

-- Resolves an engine native from the global environment, raising if missing.
function Crabe.native(name, caller)
    local fn = rawget(_G, name)
    if type(fn) ~= "function" then
        error((caller or "Crabe.native") .. ": game engine native '" .. name .. "' is not present in this Lua state", 3)
    end
    return fn
end

-- Calls a Script VM native of the engine (the .sx script natives, not Lua globals) by its registered name.
-- Arguments go in declaration order; returns true and the native's results, or false when it is absent or faulted.
-- Natives that need a calling script (its owner actor) are not supported: they fault and return false.
function Crabe.callNative(name, ...)
    if type(name) ~= "string" or name == "" then
        error("Crabe.callNative: expected a native name", 2)
    end
    if type(Crabe._callNative) ~= "function" then
        return false
    end
    return Crabe._callNative(name, ...)
end

-- Resolves the target player id, defaulting to the host player.
function Crabe.hostPlayer(playerId)
    return playerId or (type(Players_GetHostPlayerID) == "function" and Players_GetHostPlayerID() or 0)
end

-- Splits a comma-separated string into a table of trimmed non-empty strings.
function Crabe.splitList(csv)
    local out = {}
    if type(csv) ~= "string" then return out end

    for item in string.gmatch(csv, "([^,]+)") do
        local trimmed = string.gsub(item, "^%s*(.-)%s*$", "%1")
        if trimmed ~= "" then out[#out + 1] = trimmed end
    end
    return out
end

-- Shared internal helpers reused across Crabe/Game Lua modules.
Crabe._util = Crabe._util or {}
local Util = Crabe._util

function Util.isValidHandle(h)
    return type(h) == "number" and h ~= 0
end

function Util.requireName(value, caller, what)
    if type(value) ~= "string" or value == "" then
        error(caller .. ": " .. what .. " must be a non-empty string", 3)
    end
    return value
end

function Util.requireLoaderNative(field, caller, label)
    local fn = Crabe[field]
    if type(fn) ~= "function" then
        error(caller .. ": this loader has no " .. label .. " native", 3)
    end
    return fn
end

function Util.callScriptNative(name, ...)
    if type(Crabe._callNative) ~= "function" then
        return false, nil
    end
    local results = { pcall(Crabe._callNative, name, ...) }
    if not results[1] or results[2] ~= true then
        return false, nil
    end
    return true, unpack(results, 3)
end

function Util.callActorNative(handle, name, ...)
    if not Util.isValidHandle(handle) then
        return false, nil
    end
    if type(Crabe._callNativeForActor) == "function" then
        local results = { pcall(Crabe._callNativeForActor, handle, name, ...) }
        if not results[1] or results[2] ~= true then
            return false, nil
        end
        return true, unpack(results, 3)
    end
    return Util.callScriptNative(name, ...)
end

function Util.normalizePoint(pos, y, z)
    if type(pos) == "table" then
        return tonumber(pos.x or pos[1]) or 0,
               tonumber(pos.y or pos[2]) or 0,
               tonumber(pos.z or pos[3]) or 0
    end
    return tonumber(pos) or 0, tonumber(y) or 0, tonumber(z) or 0
end

function Util.normalizeModels(def)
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

function Util.normalizePointLists(primary, fallback)
    local raw = {}
    if type(primary) == "table" and #primary > 0 then
        for _, list in ipairs(primary) do
            if type(list) == "table" and #list > 0 then
                raw[#raw + 1] = list
            end
        end
    elseif type(fallback) == "table" and #fallback > 0 then
        raw[1] = fallback
    end

    local out = {}
    for i, list in ipairs(raw) do
        local norm = {}
        for j, pt in ipairs(list) do
            local x, y, z = Util.normalizePoint(pt)
            norm[j] = { x = x, y = y, z = z }
        end
        out[i] = norm
    end
    return out
end

function Util.currentTime(fallback)
    if type(os) == "table" and type(os.clock) == "function" then
        return os.clock()
    end
    return fallback
end

function Util.actorPos(handle)
    if not Util.isValidHandle(handle) or type(Game.ActorPosition) ~= "function" then
        return nil
    end
    local ok, x, y, z = pcall(Game.ActorPosition, handle)
    if not ok or not x then return nil end
    return x, y, z
end

function Util.playerPos(playerId)
    if type(Game.GetAvatarHandle) ~= "function" then
        return nil
    end
    local okH, handle = pcall(Game.GetAvatarHandle, playerId)
    if not okH or not Util.isValidHandle(handle) then return nil end
    local x, y, z = Util.actorPos(handle)
    if not x then return nil end
    return x, y, z, handle
end

function Util.resolvePlayerPos(override)
    if type(override) == "table" then
        return Util.normalizePoint(override)
    end
    return Util.playerPos()
end

function Util.teleportPlayerTo(x, y, z, playerId)
    local _, _, _, h = Util.playerPos(playerId)
    if h and type(Game.PlaceActor) == "function" then
        return (pcall(Game.PlaceActor, h, x, y, z))
    end
    return false
end

function Util.ensureTick(state, tickFn)
    if Crabe.Mod and type(Crabe.Mod.dispatchUpdate) == "function" then return end
    if not state.tickRegistered and type(Game.onTick) == "function" then
        state.tickRegistered = true
        Game.onTick(tickFn)
    end
end

function Util.upsertOrdered(map, order, key, value)
    if not map[key] then
        order[#order + 1] = key
    end
    map[key] = value
    return value
end

function Util.removeOrdered(map, order, key)
    map[key] = nil
    for i = #order, 1, -1 do
        if order[i] == key then
            table.remove(order, i)
        end
    end
end

function Util.orderedValues(map, order)
    local out = {}
    for _, key in ipairs(order) do
        local v = map[key]
        if v then out[#out + 1] = v end
    end
    return out
end

function Util.drainPoolEntry(map, order, key, entitiesField, releaseFn, despawnFn)
    local entry = map[key]
    if not entry then return false end
    for _, entity in ipairs(entry[entitiesField]) do
        if entity.active then
            local h = entity.handle
            releaseFn(entry, entity, false)
            despawnFn(h)
        end
    end
    for _, bucket in pairs(entry.freeHandles) do
        for _, h in ipairs(bucket) do
            despawnFn(h)
        end
    end
    entry.freeHandles = {}
    Util.removeOrdered(map, order, key)
    return true
end

function Util.poolStats(state, map, order, entitiesField, countKey)
    local virtual, active = 0, 0
    for _, name in ipairs(order) do
        local entry = map[name]
        if entry then
            virtual = virtual + #entry[entitiesField]
            active = active + entry.activeCount
        end
    end
    return {
        [countKey] = #order,
        virtual = virtual,
        active = active,
        spawned = state.totalSpawned,
        recycled = state.totalRecycled,
        maxGlobalActive = state.maxGlobalActive,
    }
end

function Util.distSq3(ax, ay, az, bx, by, bz)
    local dx, dy, dz = ax - bx, ay - by, az - bz
    return dx * dx + dy * dy + dz * dz
end

function Util.despawnActor(handle, allowKillNativeFallback)
    if not Util.isValidHandle(handle) then return false end
    if type(Game.KillActor) == "function" then
        local ok, res = pcall(Game.KillActor, handle, 15)
        return ok and res == true
    end
    if allowKillNativeFallback then
        return (Util.callScriptNative("Kill", handle, 15))
    end
    return false
end

function Util.advanceWaypoint(agent)
    local n = #agent.route
    if n <= 1 then return end
    if agent.loop then
        agent.wpIndex = (agent.wpIndex % n) + 1
    else
        local nextIdx = agent.wpIndex + agent.dir
        if nextIdx > n then
            agent.dir = -1
            nextIdx = n - 1
        elseif nextIdx < 1 then
            agent.dir = 1
            nextIdx = 2
        end
        agent.wpIndex = nextIdx
    end
end

function Util.countActive(order, items)
    local total = 0
    for _, name in ipairs(order) do
        local entry = items[name]
        if entry then
            total = total + entry.activeCount
        end
    end
    return total
end

function Util.releasePooledHandle(state, pool, entity, recycle, onRelease)
    local handle = entity.handle
    if not handle then return end

    if onRelease then
        onRelease(handle, entity)
    end
    if type(Game.PathFollowingStopMoveTo) == "function" then
        pcall(Game.PathFollowingStopMoveTo, handle)
    end
    if recycle then
        local bucket = pool.freeHandles[entity.model]
        if not bucket then
            bucket = {}
            pool.freeHandles[entity.model] = bucket
        end
        bucket[#bucket + 1] = handle
        state.totalRecycled = state.totalRecycled + 1
    end

    entity.handle = nil
    entity.active = false
    entity.dispatched = false
    pool.activeCount = math.max(0, pool.activeCount - 1)
end

function Util.acquirePooledHandle(state, pool, entity, placeFn, yaw, onSpawn)
    local bucket = pool.freeHandles[entity.model]
    while bucket and #bucket > 0 do
        local reused = table.remove(bucket)
        local alive = true
        if type(Crabe._actorPosition) == "function" then
            local okPos, ax = pcall(Crabe._actorPosition, reused)
            alive = okPos and ax ~= nil
        end
        if alive and placeFn(reused, entity.pos.x, entity.pos.y, entity.pos.z, yaw) then
            entity.handle = reused
            entity.active = true
            entity.dispatched = false
            pool.activeCount = pool.activeCount + 1
            return reused
        end
    end

    if type(Game.CreateActor) ~= "function" then return nil end
    local okC, created = pcall(Game.CreateActor, entity.model, entity.pos.x, entity.pos.y, entity.pos.z, yaw)
    if okC and type(created) == "number" and created ~= 0 then
        entity.handle = created
        entity.active = true
        entity.dispatched = false
        pool.activeCount = pool.activeCount + 1
        state.totalSpawned = state.totalSpawned + 1
        if onSpawn then
            onSpawn(created, entity.pos.x, entity.pos.y, entity.pos.z, yaw)
        end
        return created
    end
    return nil
end

function Util.registerInspector(state, id, spec)
    if state.inspectorInstalled then return end
    if not Crabe.Debug or type(Crabe.Debug.RegisterInspector) ~= "function" then return end
    state.inspectorInstalled = true
    Crabe.Debug.RegisterInspector(id, spec)
end

if package and type(package.loaders) == "table" and not Crabe._diskLoaderInstalled then
    Crabe._diskLoaderInstalled = true
    table.insert(package.loaders, 2, function(modname)
        local subpath = string.gsub(modname, "%.", "/")
        local candidates = {
            "mods/disneyinfinitymp/" .. subpath .. ".lua",
            "mods/" .. subpath .. ".lua",
            "mods/" .. subpath .. "/init.lua",
            subpath .. ".lua"
        }
        for _, path in ipairs(candidates) do
            local chunk = loadfile(path)
            if chunk then
                return chunk
            end
        end
        return "\n\t[CrabeLoader] no file on disk matching '" .. modname .. "'"
    end)
end
