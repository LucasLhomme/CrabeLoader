-- CrabeLoader
-- File description:
-- Distance-streamed crowd and pedestrian pool manager with handle recycling,
-- time-sliced updates, virtual route simulation, and Crabe.Debug integration
-- for populating city maps while capping active actors (default 30).
--
-- Authors: @LucasLhomme

Game = Game or {}
Crabe = Crabe or {}
Crabe.Crowd = Crabe.Crowd or {}

local Crowd = Crabe.Crowd

Crowd._state = Crowd._state or {
    groups = {},
    order = {},
    maxGlobalActive = 30,
    totalSpawned = 0,
    totalRecycled = 0,
    tickRegistered = false,
    inspectorInstalled = false,
}

local function normalizePoint(pos, y, z)
    if type(pos) == "table" then
        return tonumber(pos.x or pos[1]) or 0,
               tonumber(pos.y or pos[2]) or 0,
               tonumber(pos.z or pos[3]) or 0
    end
    return tonumber(pos) or 0, tonumber(y) or 0, tonumber(z) or 0
end

local function normalizeRoutes(def)
    local rawRoutes = {}
    if type(def.routes) == "table" and #def.routes > 0 then
        for _, r in ipairs(def.routes) do
            if type(r) == "table" and #r > 0 then
                rawRoutes[#rawRoutes + 1] = r
            end
        end
    elseif type(def.waypoints) == "table" and #def.waypoints > 0 then
        rawRoutes[1] = def.waypoints
    end

    local routes = {}
    for ri, r in ipairs(rawRoutes) do
        local norm = {}
        for wi, wp in ipairs(r) do
            local x, y, z = normalizePoint(wp)
            norm[wi] = { x = x, y = y, z = z }
        end
        routes[ri] = norm
    end
    return routes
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
    return x, y, z
end

local function distSq3(ax, ay, az, bx, by, bz)
    local dx, dy, dz = ax - bx, ay - by, az - bz
    return dx * dx + dy * dy + dz * dz
end

local function countGlobalActive()
    local total = 0
    for _, name in ipairs(Crowd._state.order) do
        local g = Crowd._state.groups[name]
        if g then
            total = total + g.activeCount
        end
    end
    return total
end

local function advanceIndex(agent)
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

local function releaseHandle(group, agent, recycle)
    local handle = agent.handle
    if not handle then return end

    if type(Game.PathFollowingStopMoveTo) == "function" then
        pcall(Game.PathFollowingStopMoveTo, handle)
    end
    if recycle then
        local bucket = group.freeHandles[agent.model]
        if not bucket then
            bucket = {}
            group.freeHandles[agent.model] = bucket
        end
        bucket[#bucket + 1] = handle
        Crowd._state.totalRecycled = Crowd._state.totalRecycled + 1
    end

    agent.handle = nil
    agent.active = false
    agent.dispatched = false
    agent.waitingUntil = nil
    group.activeCount = math.max(0, group.activeCount - 1)
end

local function despawnActor(handle)
    if type(handle) ~= "number" or handle == 0 then return false end
    if type(Game.KillActor) == "function" then
        local ok, res = pcall(Game.KillActor, handle, 15)
        return ok and res == true
    end
    return false
end

local function acquireHandle(group, agent)
    local bucket = group.freeHandles[agent.model]
    while bucket and #bucket > 0 do
        local reused = table.remove(bucket)
        local alive = true
        if type(Crabe._actorPosition) == "function" then
            local okPos, ax = pcall(Crabe._actorPosition, reused)
            alive = okPos and ax ~= nil
        end
        if alive and type(Game.PlaceActor) == "function" then
            local okPlace, placed = pcall(Game.PlaceActor, reused, agent.pos.x, agent.pos.y, agent.pos.z)
            if okPlace and placed ~= false then
                agent.handle = reused
                agent.active = true
                agent.dispatched = false
                group.activeCount = group.activeCount + 1
                return reused
            end
        end
    end

    if type(Game.CreateActor) ~= "function" then return nil end
    local okC, created = pcall(Game.CreateActor, agent.model, agent.pos.x, agent.pos.y, agent.pos.z, 0)
    if okC and type(created) == "number" and created ~= 0 then
        agent.handle = created
        agent.active = true
        agent.dispatched = false
        group.activeCount = group.activeCount + 1
        Crowd._state.totalSpawned = Crowd._state.totalSpawned + 1
        return created
    end
    return nil
end

local function stepVirtualAgent(group, agent, dt)
    if #agent.route <= 1 then return end
    local target = agent.route[agent.wpIndex]
    local dx = target.x - agent.pos.x
    local dy = target.y - agent.pos.y
    local dz = target.z - agent.pos.z
    local dSq = dx * dx + dy * dy + dz * dz
    local r = group.arrivalRadius
    if dSq <= r * r then
        advanceIndex(agent)
        return
    end
    local dist = math.sqrt(dSq)
    local move = math.min(dist, group.speed * dt)
    if dist > 0.0001 then
        local inv = move / dist
        agent.pos.x = agent.pos.x + dx * inv
        agent.pos.y = agent.pos.y + dy * inv
        agent.pos.z = agent.pos.z + dz * inv
    end
end

local function updateActiveAgent(group, agent, now)
    local handle = agent.handle
    if not handle then return end

    if type(Game.ActorPosition) == "function" then
        local okP, ax, ay, az = pcall(Game.ActorPosition, handle)
        if not okP or ax == nil then
            releaseHandle(group, agent, false)
            return
        end
        agent.pos.x, agent.pos.y, agent.pos.z = ax, ay, az
    end

    if #agent.route <= 1 then return end
    local wp = agent.route[agent.wpIndex]
    local r = group.arrivalRadius
    if not agent.dispatched then
        agent.dispatched = true
        agent.waitingUntil = nil
        if type(Game.MoveActorTo) == "function" then
            pcall(Game.MoveActorTo, handle, wp.x, wp.y, wp.z, {
                speed = group.speed,
                useNavMesh = group.useNavMesh,
                mode = group.mode,
                goalRange = r,
            })
        end
        return
    end

    if distSq3(agent.pos.x, agent.pos.y, agent.pos.z, wp.x, wp.y, wp.z) <= r * r then
        if not agent.waitingUntil then
            agent.waitingUntil = now + group.wait
        end
        if now >= agent.waitingUntil then
            agent.waitingUntil = nil
            agent.dispatched = false
            advanceIndex(agent)
        end
    end
end

local function installInspector()
    if Crowd._state.inspectorInstalled then return end
    if not Crabe.Debug or type(Crabe.Debug.RegisterInspector) ~= "function" then return end
    Crowd._state.inspectorInstalled = true

    Crabe.Debug.RegisterInspector("crowd", {
        title = "Crowd",
        drawOverlay = function()
            for _, name in ipairs(Crowd._state.order) do
                local g = Crowd._state.groups[name]
                if g and g.enabled ~= false then
                    if type(Crabe.Debug.DrawPath3D) == "function" then
                        for ri, route in ipairs(g.routes) do
                            Crabe.Debug.DrawPath3D(route, 0xAAFFBB33, g.loop ~= false,
                                ri == 1 and (g.name .. " route") or nil)
                        end
                    end
                    for _, agent in ipairs(g.agents) do
                        local x, y, z = agent.pos.x, agent.pos.y, agent.pos.z
                        if agent.active and agent.handle and type(Game.ActorPosition) == "function" then
                            local okP, ax, ay, az = pcall(Game.ActorPosition, agent.handle)
                            if okP and ax then
                                x, y, z = ax, ay, az
                            end
                        end
                        local col = agent.active and 0xFF44FF88 or 0xAA888888
                        if agent.active and agent.route and agent.wpIndex and type(Crabe.Debug.DrawLine) == "function" then
                            local wp = agent.route[agent.wpIndex]
                            if wp then
                                Crabe.Debug.DrawLine(x, y + 1.0, z, wp.x, wp.y + 0.3, wp.z, 0xAA44FF88, 1.0)
                            end
                        end
                        Crabe.Debug.DrawMarker(
                            x, y + 2.1, z,
                            string.format("%s#%d%s", g.name, agent.id, agent.active and "" or " [virt]"), col
                        )
                    end
                end
            end
        end,
        drawPanel = function()
            local imgui = Crabe.ImGui
            if not imgui then return end
            local stats = Game.GetCrowdStats()
            imgui.Text(string.format(
                "Groups: %d | Virtual: %d | Active: %d / %d",
                stats.groups, stats.virtual, stats.active, stats.maxGlobalActive
            ))
            imgui.Text(string.format(
                "Spawned: %d | Recycled: %d",
                stats.spawned, stats.recycled
            ))
            local toRemove = nil
            for _, name in ipairs(Crowd._state.order) do
                local g = Crowd._state.groups[name]
                if g then
                    local stateTag = g.enabled == false and "PAUSED" or "ON"
                    imgui.Text(string.format(
                        "%s [%s]: %d/%d active",
                        g.name, stateTag, g.activeCount, #g.agents
                    ))
                    imgui.SameLine()
                    if imgui.Button((g.enabled == false and "Resume" or "Pause") .. "##crowd_tgl_" .. g.name) then
                        g.enabled = not (g.enabled ~= false)
                    end
                    imgui.SameLine()
                    if imgui.Button("TP##crowd_tp_" .. g.name) and g.agents[1] then
                        local okH, h = pcall(Game.GetAvatarHandle)
                        if okH and h and h ~= 0 and type(Game.PlaceActor) == "function" then
                            local p = g.agents[1].pos
                            pcall(Game.PlaceActor, h, p.x, p.y, p.z)
                        end
                    end
                    imgui.SameLine()
                    if imgui.Button("Recycle##crowd_rec_" .. g.name) then
                        for _, ag in ipairs(g.agents) do
                            if ag.active then
                                releaseHandle(g, ag, true)
                            end
                        end
                    end
                    imgui.SameLine()
                    if imgui.Button("Del##crowd_" .. g.name) then
                        toRemove = g.name
                    end
                    g.speed = imgui.SliderFloat("Spd##crowd_" .. g.name, g.speed, 0.5, 12.0)
                    g.maxActive = math.floor(imgui.SliderFloat("Max##crowd_" .. g.name, g.maxActive, 0, 60))
                    g.spawnRadius = imgui.SliderFloat("SpawnR##crowd_" .. g.name, g.spawnRadius, 10.0, 200.0)
                    g.despawnRadius = imgui.SliderFloat("DespR##crowd_" .. g.name, g.despawnRadius, g.spawnRadius, 250.0)
                end
            end
            if toRemove then
                Game.RemoveCrowdGroup(toRemove)
            end
        end,
    })
end

function Crowd._update(nowOverride, playerPosOverride)
    local st = Crowd._state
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
        local g = st.groups[name]
        if g and g.enabled ~= false and #g.agents > 0 then
            local dt = now - (g.lastTime or now)
            if dt < 0 then dt = 0 end
            if dt > 0.5 then dt = 0.5 end
            g.lastTime = now

            local despawnSq = g.despawnRadius * g.despawnRadius
            local spawnSq = g.spawnRadius * g.spawnRadius

            -- Pass 1: recycle any active agent that drifted beyond despawnRadius.
            for _, agent in ipairs(g.agents) do
                if agent.active then
                    local dSq = distSq3(px, py, pz, agent.pos.x, agent.pos.y, agent.pos.z)
                    if dSq > despawnSq then
                        releaseHandle(g, agent, true)
                        globalActive = math.max(0, globalActive - 1)
                    end
                end
            end

            -- Pass 2: time-sliced updates across the group's virtual population.
            local total = #g.agents
            local budget = math.min(total, g.updatesPerTick)
            for _ = 1, budget do
                g.cursor = (g.cursor % total) + 1
                local agent = g.agents[g.cursor]
                if agent.active then
                    updateActiveAgent(g, agent, now)
                else
                    local dSq = distSq3(px, py, pz, agent.pos.x, agent.pos.y, agent.pos.z)
                    if dSq <= spawnSq and g.activeCount < g.maxActive and globalActive < st.maxGlobalActive then
                        if acquireHandle(g, agent) then
                            globalActive = globalActive + 1
                            updateActiveAgent(g, agent, now)
                        end
                    else
                        stepVirtualAgent(g, agent, dt)
                    end
                end
            end
        end
    end
end

function Crowd._ensureTick()
    if Crabe.Mod and type(Crabe.Mod.dispatchUpdate) == "function" then return end
    if Crowd._state.tickRegistered then return end
    if type(Game.onTick) == "function" then
        Crowd._state.tickRegistered = true
        Game.onTick(function()
            Crowd._update()
        end)
    end
end

--- Registers a distance-streamed crowd group with virtual agents and handle recycling.
function Game.RegisterCrowdGroup(def)
    if type(def) ~= "table" then
        error("Game.RegisterCrowdGroup: def must be a table", 2)
    end
    if type(def.name) ~= "string" or def.name == "" then
        error("Game.RegisterCrowdGroup: def.name must be a non-empty string", 2)
    end

    local models = normalizeModels(def)
    if #models == 0 then
        error("Game.RegisterCrowdGroup: def.model or def.models must be non-empty", 2)
    end

    local routes = normalizeRoutes(def)
    if #routes == 0 then
        error("Game.RegisterCrowdGroup: def.routes or def.waypoints must be non-empty", 2)
    end

    local st = Crowd._state
    if st.groups[def.name] then
        Game.RemoveCrowdGroup(def.name)
    end

    local count = math.max(1, math.floor(tonumber(def.count) or #routes))
    local maxActive = math.max(0, math.floor(tonumber(def.maxActive) or st.maxGlobalActive))
    local spawnRadius = tonumber(def.spawnRadius) or 65.0
    local despawnRadius = tonumber(def.despawnRadius) or math.max(spawnRadius + 20.0, 85.0)
    local loop = def.loop ~= false

    local agents = {}
    for i = 1, count do
        local route = routes[((i - 1) % #routes) + 1]
        local startIdx = ((i - 1) % #route) + 1
        local nextIdx = #route > 1 and ((startIdx % #route) + 1) or 1
        local startWp = route[startIdx]
        local nextWp = route[nextIdx]
        local frac = ((i - 1) % 4) * 0.2
        agents[i] = {
            id = i,
            model = models[((i - 1) % #models) + 1],
            route = route,
            wpIndex = nextIdx,
            dir = 1,
            loop = loop,
            pos = {
                x = startWp.x + (nextWp.x - startWp.x) * frac,
                y = startWp.y + (nextWp.y - startWp.y) * frac,
                z = startWp.z + (nextWp.z - startWp.z) * frac,
            },
            handle = nil,
            active = false,
            dispatched = false,
            waitingUntil = nil,
        }
    end

    local group = {
        name = def.name,
        models = models,
        routes = routes,
        agents = agents,
        freeHandles = {},
        activeCount = 0,
        maxActive = maxActive,
        spawnRadius = spawnRadius,
        despawnRadius = despawnRadius,
        speed = tonumber(def.speed) or 2.8,
        arrivalRadius = tonumber(def.arrivalRadius) or 1.8,
        wait = tonumber(def.wait) or 0.0,
        useNavMesh = def.useNavMesh == true,
        mode = def.mode or "locomotion",
        updatesPerTick = math.max(1, math.floor(tonumber(def.updatesPerTick) or 8)),
        enabled = def.enabled ~= false,
        cursor = 0,
        lastTime = currentTime(),
    }

    st.groups[group.name] = group
    st.order[#st.order + 1] = group.name
    Crowd._ensureTick()
    installInspector()
    return group
end

--- Releases and despawns all active and pooled handles for a crowd group and removes it.
function Game.RemoveCrowdGroup(name)
    local st = Crowd._state
    local g = st.groups[name]
    if not g then return false end
    for _, agent in ipairs(g.agents) do
        if agent.active then
            local h = agent.handle
            releaseHandle(g, agent, false)
            despawnActor(h)
        end
    end
    for _, bucket in pairs(g.freeHandles) do
        for _, h in ipairs(bucket) do
            despawnActor(h)
        end
    end
    g.freeHandles = {}
    st.groups[name] = nil
    for i = #st.order, 1, -1 do
        if st.order[i] == name then
            table.remove(st.order, i)
        end
    end
    return true
end

--- Removes all registered crowd groups.
function Game.ClearCrowdGroups()
    local names = {}
    for _, name in ipairs(Crowd._state.order) do
        names[#names + 1] = name
    end
    for _, name in ipairs(names) do
        Game.RemoveCrowdGroup(name)
    end
end

--- Returns an ordered shallow list of crowd group records.
function Game.ListCrowdGroups()
    local out = {}
    for _, name in ipairs(Crowd._state.order) do
        if Crowd._state.groups[name] then
            out[#out + 1] = Crowd._state.groups[name]
        end
    end
    return out
end

--- Sets the global maximum number of simultaneously active crowd actors.
function Game.SetCrowdMaxActive(limit)
    local n = math.max(0, math.floor(tonumber(limit) or 30))
    Crowd._state.maxGlobalActive = n
    return n
end

--- Returns aggregate virtual/active/recycled counters for all crowd groups.
function Game.GetCrowdStats()
    local st = Crowd._state
    local virtual, active = 0, 0
    for _, name in ipairs(st.order) do
        local g = st.groups[name]
        if g then
            virtual = virtual + #g.agents
            active = active + g.activeCount
        end
    end
    return {
        groups = #st.order,
        virtual = virtual,
        active = active,
        spawned = st.totalSpawned,
        recycled = st.totalRecycled,
        maxGlobalActive = st.maxGlobalActive,
    }
end
