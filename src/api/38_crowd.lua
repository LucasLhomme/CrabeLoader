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

local Util = Crabe._util
local normalizeModels = Util.normalizeModels
local requireName = Util.requireName
local actorPos = Util.actorPos
local function normalizeRoutes(def) return Util.normalizePointLists(def.routes, def.waypoints) end
local function currentTime() return Util.currentTime(0) end
local distSq3 = Util.distSq3
local advanceIndex = Util.advanceWaypoint
local function despawnActor(handle) return Util.despawnActor(handle, false) end

local function countGlobalActive()
    return Util.countActive(Crowd._state.order, Crowd._state.groups)
end

local function placeCrowdActor(handle, x, y, z)
    if type(Game.PlaceActor) ~= "function" then return false end
    local okPlace, placed = pcall(Game.PlaceActor, handle, x, y, z)
    return okPlace and placed ~= false
end

local function releaseHandle(group, agent, recycle)
    Util.releasePooledHandle(Crowd._state, group, agent, recycle, function(_, a)
        a.waitingUntil = nil
    end)
end

local function acquireHandle(group, agent)
    return Util.acquirePooledHandle(Crowd._state, group, agent, placeCrowdActor, 0)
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
        local ax, ay, az = actorPos(handle)
        if not ax then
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
    Util.registerInspector(Crowd._state, "crowd", {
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
                        if agent.active and agent.handle then
                            local ax, ay, az = actorPos(agent.handle)
                            if ax then x, y, z = ax, ay, az end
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
                        local p = g.agents[1].pos
                        Util.teleportPlayerTo(p.x, p.y, p.z)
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
    local px, py, pz = Util.resolvePlayerPos(playerPosOverride)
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
    Util.ensureTick(Crowd._state, function() Crowd._update() end)
end

--- Registers a distance-streamed crowd group with virtual agents and handle recycling.
function Game.RegisterCrowdGroup(def)
    if type(def) ~= "table" then
        error("Game.RegisterCrowdGroup: def must be a table", 2)
    end
    requireName(def.name, "Game.RegisterCrowdGroup", "def.name")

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
    return Util.drainPoolEntry(Crowd._state.groups, Crowd._state.order, name, "agents", releaseHandle, despawnActor)
end

--- Removes all registered crowd groups.
function Game.ClearCrowdGroups()
    while Crowd._state.order[1] do
        Game.RemoveCrowdGroup(Crowd._state.order[1])
    end
end

--- Returns an ordered shallow list of crowd group records.
function Game.ListCrowdGroups()
    return Util.orderedValues(Crowd._state.groups, Crowd._state.order)
end

--- Sets the global maximum number of simultaneously active crowd actors.
function Game.SetCrowdMaxActive(limit)
    local n = math.max(0, math.floor(tonumber(limit) or 30))
    Crowd._state.maxGlobalActive = n
    return n
end

--- Returns aggregate virtual/active/recycled counters for all crowd groups.
function Game.GetCrowdStats()
    return Util.poolStats(Crowd._state, Crowd._state.groups, Crowd._state.order, "agents", "groups")
end
