-- CrabeLoader
-- File description:
-- Declarative zone triggers and smooth teleport/scene transitions with
-- sphere and AABB volumes, screen fades via Crabe.ImGui.DrawRect, sky/light
-- presets, and cross-scene Game.LoadLevel arrival persistence.
--
-- Authors: @LucasLhomme

Game = Game or {}
Crabe = Crabe or {}
Crabe.Zones = Crabe.Zones or {}

local Zones = Crabe.Zones
local PENDING_SPAWN_KEY = "crabe_zones_pending_spawn"

Zones._state = Zones._state or {
    triggers = {},
    order = {},
    tickRegistered = false,
    inspectorInstalled = false,
    editor = {
        name = "Zone_1",
        isBox = true,
        radius = 3.0,
        hx = 2.5,
        hy = 2.0,
        hz = 2.5,
        selected = nil,
        lastExport = "",
    },
    fade = {
        active = false,
        phase = "idle", -- "out", "in", "idle"
        alpha = 0.0,
        duration = 0.5,
        color = 0x000000, -- RGB (alpha applied dynamically)
        elapsed = 0.0,
        lastTime = nil,
        onMidpoint = nil,
        onComplete = nil,
    },
    pendingSpawn = nil,
}

local function currentTime()
    if type(os) == "table" and type(os.clock) == "function" then
        return os.clock()
    end
    return nil
end

local function stepDt(stateObj)
    local now = currentTime()
    local dt = 1.0 / 60.0
    if now then
        if stateObj.lastTime then
            local measured = now - stateObj.lastTime
            if measured > 0 and measured < 1.0 then
                dt = measured
            end
        end
        stateObj.lastTime = now
    end
    return dt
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

local function isPointInside(trigger, x, y, z)
    local p = trigger.pos
    local dx, dy, dz = x - p.x, y - p.y, z - p.z
    if trigger.box then
        local b = trigger.box
        return math.abs(dx) <= b.hx and math.abs(dy) <= b.hy and math.abs(dz) <= b.hz
    end
    local r = trigger.radius or 3.0
    return (dx * dx + dy * dy + dz * dz) <= (r * r)
end

local function savePendingSpawn(data)
    Zones._state.pendingSpawn = data
    if Crabe.Storage and type(Crabe.Storage.save) == "function" then
        pcall(Crabe.Storage.save, PENDING_SPAWN_KEY, data)
    end
end

local function loadPendingSpawn()
    if Zones._state.pendingSpawn then return Zones._state.pendingSpawn end
    if Crabe.Storage and type(Crabe.Storage.load) == "function" then
        local ok, data = pcall(Crabe.Storage.load, PENDING_SPAWN_KEY)
        if ok and type(data) == "table" then
            Zones._state.pendingSpawn = data
            return data
        end
    end
    return nil
end

local function clearPendingSpawn()
    Zones._state.pendingSpawn = nil
    if Crabe.Storage and type(Crabe.Storage.save) == "function" then
        pcall(Crabe.Storage.save, PENDING_SPAWN_KEY, nil)
    end
end

local function applySkyAndLights(spec)
    if type(spec) ~= "table" then return end
    if type(spec.sky) == "string" and spec.sky ~= "" then
        if type(Game.LoadSkyDome) == "function" then
            pcall(Game.LoadSkyDome, spec.sky)
        end
    elseif type(spec.sky) == "table" and type(spec.sky.realm) == "string" then
        local dur = tonumber(spec.sky.blend) or 0
        if dur > 0 and type(Game.BlendToSky) == "function" then
            pcall(Game.BlendToSky, spec.sky.realm, dur, { swapAtEnd = true })
        elseif type(Game.LoadSkyDome) == "function" then
            pcall(Game.LoadSkyDome, spec.sky.realm)
        end
    end
    if type(spec.lights) == "table" and type(Game.ApplyLightPreset) == "function" then
        pcall(Game.ApplyLightPreset, spec.lights)
    end
end

local function startFade(duration, colorRgb, onMidpoint, onComplete)
    local fade = Zones._state.fade
    if duration <= 0 then
        if type(onMidpoint) == "function" then pcall(onMidpoint) end
        if type(onComplete) == "function" then pcall(onComplete) end
        return
    end
    fade.active = true
    fade.phase = "out"
    fade.alpha = 0.0
    fade.duration = duration * 0.5
    fade.color = colorRgb or 0x000000
    fade.elapsed = 0.0
    fade.lastTime = currentTime()
    fade.onMidpoint = onMidpoint
    fade.onComplete = onComplete
end

-- Executes a same-scene teleport with optional fade, sky, lights, and callback.
function Game.TeleportWithFade(targetPos, options)
    if type(targetPos) ~= "table" then
        error("Game.TeleportWithFade: targetPos must be a table {x, y, z}", 2)
    end
    local opts = type(options) == "table" and options or {}
    local tx = tonumber(targetPos.x or targetPos[1]) or 0
    local ty = tonumber(targetPos.y or targetPos[2]) or 0
    local tz = tonumber(targetPos.z or targetPos[3]) or 0
    local fadeDur = 0.6
    local fadeColor = 0x000000
    if type(opts.fade) == "number" then
        fadeDur = opts.fade
    elseif type(opts.fade) == "table" then
        fadeDur = tonumber(opts.fade.duration) or 0.6
        fadeColor = tonumber(opts.fade.color) or 0x000000
    elseif opts.fade == false then
        fadeDur = 0
    end

    Zones._ensureTick()

    local function doTeleport()
        local _, _, _, handle = playerPosAndHandle(opts.playerId)
        if handle and type(Game.PlaceActor) == "function" then
            pcall(Game.PlaceActor, handle, tx, ty, tz)
        end
        applySkyAndLights(opts)
        if type(opts.onMidpoint) == "function" then
            pcall(opts.onMidpoint)
        end
    end

    startFade(fadeDur, fadeColor, doTeleport, opts.onComplete)
    return true
end

local function executeAction(action, trigger, x, y, z)
    if type(action) == "function" then
        pcall(action, trigger, x, y, z)
        return
    end
    if type(action) ~= "table" then return end

    if action.message and type(Game.ShowMessage) == "function" then
        pcall(Game.ShowMessage, tostring(action.message))
    end

    if type(action.level) == "string" and action.level ~= "" then
        local fadeDur = type(action.fade) == "number" and action.fade
            or (type(action.fade) == "table" and tonumber(action.fade.duration)) or 0
        local fadeColor = type(action.fade) == "table" and tonumber(action.fade.color) or 0x000000
        local function doLevelLoad()
            if action.teleport then
                savePendingSpawn({
                    level = action.level,
                    x = tonumber(action.teleport.x or action.teleport[1]) or 0,
                    y = tonumber(action.teleport.y or action.teleport[2]) or 0,
                    z = tonumber(action.teleport.z or action.teleport[3]) or 0,
                    sky = action.sky,
                    lights = action.lights,
                })
            end
            if type(action.callback) == "function" then
                pcall(action.callback, trigger, x, y, z)
            end
            if type(Game.LoadLevel) == "function" then
                pcall(Game.LoadLevel, action.level, true)
            end
        end
        startFade(fadeDur, fadeColor, doLevelLoad, nil)
        return
    end

    if type(action.teleport) == "table" then
        Game.TeleportWithFade(action.teleport, {
            fade = action.fade,
            sky = action.sky,
            lights = action.lights,
            onMidpoint = function()
                if type(action.callback) == "function" then
                    pcall(action.callback, trigger, x, y, z)
                end
            end,
        })
        return
    end

    applySkyAndLights(action)
    if type(action.callback) == "function" then
        pcall(action.callback, trigger, x, y, z)
    end
end

local function formatTriggerLua(tr)
    local p = tr.pos
    if tr.box then
        return string.format(
            'Game.AddZoneTrigger({ name = %q, pos = { %.2f, %.2f, %.2f }, box = { hx = %.2f, hy = %.2f, hz = %.2f } })',
            tr.name, p.x, p.y, p.z, tr.box.hx, tr.box.hy, tr.box.hz
        )
    end
    return string.format(
        'Game.AddZoneTrigger({ name = %q, pos = { %.2f, %.2f, %.2f }, radius = %.2f })',
        tr.name, p.x, p.y, p.z, tr.radius or 3.0
    )
end

local function installInspector()
    if Zones._state.inspectorInstalled then return end
    if not Crabe.Debug or type(Crabe.Debug.RegisterInspector) ~= "function" then return end
    Zones._state.inspectorInstalled = true

    Crabe.Debug.RegisterInspector("zones", {
        title = "Zones",
        drawOverlay = function()
            for _, name in ipairs(Zones._state.order) do
                local tr = Zones._state.triggers[name]
                if tr then
                    local col = tr.enabled == false and 0xAA888888
                        or (tr.inside and 0xFF44FF44 or (tr.color or 0xFF00CCFF))
                    local p = tr.pos
                    if tr.box then
                        Crabe.Debug.DrawBoxWireframe(p.x, p.y, p.z, tr.box.hx, tr.box.hy, tr.box.hz, col, tr.name)
                    else
                        Crabe.Debug.DrawSphereWireframe(p.x, p.y, p.z, tr.radius or 3.0, col, 16, tr.name)
                    end
                    -- Draw 3D link line to teleport destination when configured on enter.
                    if type(tr.onEnter) == "table" and type(tr.onEnter.teleport) == "table"
                       and type(Crabe.Debug.DrawLine) == "function" then
                        local tp = tr.onEnter.teleport
                        local tx = tonumber(tp.x or tp[1]) or 0
                        local ty = tonumber(tp.y or tp[2]) or 0
                        local tz = tonumber(tp.z or tp[3]) or 0
                        Crabe.Debug.DrawLine(p.x, p.y, p.z, tx, ty, tz, 0xFFFF88FF, 1.4)
                        Crabe.Debug.DrawMarker(tx, ty + 0.5, tz, "TP -> " .. tr.name, 0xFFFF88FF)
                    end
                end
            end
        end,
        drawPanel = function()
            local imgui = Crabe.ImGui
            if not imgui then return end
            local ed = Zones._state.editor
            imgui.Text(string.format("Triggers: %d", #Zones._state.order))

            local nm, nmChanged = imgui.InputText("Zone Name", ed.name, 64)
            if nmChanged then ed.name = nm end
            ed.isBox = imgui.Checkbox("Box Volume", ed.isBox)
            if ed.isBox then
                ed.hx = imgui.SliderFloat("New HX", ed.hx, 0.5, 40.0)
                ed.hy = imgui.SliderFloat("New HY", ed.hy, 0.5, 25.0)
                ed.hz = imgui.SliderFloat("New HZ", ed.hz, 0.5, 40.0)
            else
                ed.radius = imgui.SliderFloat("New Radius", ed.radius, 0.5, 40.0)
            end
            if imgui.Button("Add Here##zn_add") and ed.name ~= "" then
                local px, py, pz = playerPosAndHandle()
                if px then
                    local def = { name = ed.name, pos = { px, py, pz } }
                    if ed.isBox then
                        def.box = { hx = ed.hx, hy = ed.hy, hz = ed.hz }
                    else
                        def.radius = ed.radius
                    end
                    Game.AddZoneTrigger(def)
                    ed.selected = ed.name
                    ed.lastExport = formatTriggerLua(Zones._state.triggers[ed.name])
                end
            end
            imgui.Separator()

            local toRemove = nil
            for _, name in ipairs(Zones._state.order) do
                local tr = Zones._state.triggers[name]
                if tr then
                    local status = tr.enabled == false and "OFF" or (tr.inside and "INSIDE" or "OUT")
                    local kind = tr.box and "box" or "sph"
                    imgui.Text(string.format("%s [%s|%s]", tr.name, kind, status))
                    imgui.SameLine()
                    if imgui.Button("TP##zn_" .. tr.name) then
                        local _, _, _, h = playerPosAndHandle()
                        if h then pcall(Game.PlaceActor, h, tr.pos.x, tr.pos.y, tr.pos.z) end
                    end
                    imgui.SameLine()
                    if imgui.Button("Fire##zn_" .. tr.name) then
                        executeAction(tr.onEnter, tr, tr.pos.x, tr.pos.y, tr.pos.z)
                    end
                    imgui.SameLine()
                    local toggleLabel = (tr.enabled == false and "On" or "Off") .. "##zn_" .. tr.name
                    if imgui.Button(toggleLabel) then
                        tr.enabled = not (tr.enabled ~= false)
                    end
                    imgui.SameLine()
                    if imgui.Button("Edit##zn_" .. tr.name) then
                        ed.selected = (ed.selected == tr.name) and nil or tr.name
                    end
                    imgui.SameLine()
                    if imgui.Button("Lua##zn_" .. tr.name) then
                        local snippet = formatTriggerLua(tr)
                        ed.lastExport = snippet
                        if Crabe.write then pcall(Crabe.write, snippet) end
                    end
                    imgui.SameLine()
                    if imgui.Button("Del##zn_" .. tr.name) then
                        toRemove = tr.name
                    end
                    if ed.selected == tr.name then
                        if tr.box then
                            tr.box.hx = imgui.SliderFloat("HX##zn_" .. tr.name, tr.box.hx, 0.5, 50.0)
                            tr.box.hy = imgui.SliderFloat("HY##zn_" .. tr.name, tr.box.hy, 0.5, 30.0)
                            tr.box.hz = imgui.SliderFloat("HZ##zn_" .. tr.name, tr.box.hz, 0.5, 50.0)
                        else
                            tr.radius = imgui.SliderFloat("R##zn_" .. tr.name, tr.radius or 3.0, 0.5, 50.0)
                        end
                    end
                end
            end
            if toRemove then
                Game.RemoveZoneTrigger(toRemove)
                if ed.selected == toRemove then ed.selected = nil end
            end
            if ed.lastExport ~= "" then
                imgui.Separator()
                imgui.TextDisabled(ed.lastExport)
            end
        end,
    })
end

function Zones._update(dtOverride)
    local st = Zones._state

    -- 1) Update active screen fade transition.
    local fade = st.fade
    if fade.active then
        local dt = dtOverride or stepDt(fade)
        fade.elapsed = fade.elapsed + dt
        local t = fade.duration <= 0 and 1.0 or (fade.elapsed / fade.duration)
        if t > 1.0 then t = 1.0 end

        if fade.phase == "out" then
            fade.alpha = t
            if t >= 1.0 then
                local mid = fade.onMidpoint
                fade.onMidpoint = nil
                if type(mid) == "function" then pcall(mid) end
                fade.phase = "in"
                fade.elapsed = 0.0
            end
        elseif fade.phase == "in" then
            fade.alpha = 1.0 - t
            if t >= 1.0 then
                fade.active = false
                fade.phase = "idle"
                fade.alpha = 0.0
                local done = fade.onComplete
                fade.onComplete = nil
                if type(done) == "function" then pcall(done) end
            end
        end
    end

    -- 2) Apply any pending cross-scene spawn once the avatar is ready.
    local pending = loadPendingSpawn()
    if pending then
        local px, _, _, handle = playerPosAndHandle()
        if px and handle then
            local world = (type(Game.CurrentWorld) == "function") and select(2, pcall(Game.CurrentWorld)) or nil
            if not pending.level or not world or world == pending.level or world == "" then
                clearPendingSpawn()
                if type(Game.PlaceActor) == "function" then
                    pcall(Game.PlaceActor, handle, pending.x, pending.y, pending.z)
                end
                applySkyAndLights(pending)
            end
        end
    end

    -- 3) Poll zone triggers against player position.
    if #st.order == 0 then return end
    local px, py, pz = playerPosAndHandle()
    if not px then return end

    local now = currentTime() or 0
    for _, name in ipairs(st.order) do
        local tr = st.triggers[name]
        if tr and tr.enabled ~= false then
            local insideNow = isPointInside(tr, px, py, pz)
            if insideNow and not tr.inside then
                tr.inside = true
                local ready = not tr.consumed and (tr.cooldown <= 0 or (now - tr.lastTriggered) >= tr.cooldown)
                if ready then
                    tr.lastTriggered = now
                    if tr.once then tr.consumed = true end
                    executeAction(tr.onEnter, tr, px, py, pz)
                end
            elseif not insideNow and tr.inside then
                tr.inside = false
                executeAction(tr.onExit, tr, px, py, pz)
            end
        end
    end
end

function Zones._ensureTick()
    if Crabe.Mod and type(Crabe.Mod.dispatchUpdate) == "function" then return end
    if Zones._state.tickRegistered then return end
    if type(Game.onTick) ~= "function" then return end
    Zones._state.tickRegistered = true
    Game.onTick(function()
        Zones._update()
    end)
end

-- Renders the active fullscreen fade rectangle via Crabe.ImGui.DrawRect.
function Zones.DrawFade()
    local fade = Zones._state.fade
    if not fade.active and fade.alpha <= 0.0 then return end
    local imgui = Crabe.ImGui
    if not imgui or type(imgui.DrawRect) ~= "function" or type(imgui.GetDisplaySize) ~= "function" then
        return
    end
    local w, h = imgui.GetDisplaySize()
    if not w or not h or w <= 0 or h <= 0 then return end
    local a = math.floor(math.max(0.0, math.min(1.0, fade.alpha)) * 255.0)
    if a <= 0 then return end
    local packed = a * 0x1000000 + (fade.color % 0x1000000)
    imgui.DrawRect(0, 0, w, h, packed, 0, 0)
end

-- Registers or replaces a declarative zone trigger.
function Game.AddZoneTrigger(def)
    if type(def) ~= "table" then
        error("Game.AddZoneTrigger: expected trigger definition table", 2)
    end
    if type(def.name) ~= "string" or def.name == "" then
        error("Game.AddZoneTrigger: name must be a non-empty string", 2)
    end
    if type(def.pos) ~= "table" then
        error("Game.AddZoneTrigger: pos must be a table {x, y, z}", 2)
    end

    local pos = {
        x = tonumber(def.pos.x or def.pos[1]) or 0,
        y = tonumber(def.pos.y or def.pos[2]) or 0,
        z = tonumber(def.pos.z or def.pos[3]) or 0,
    }
    local box = nil
    if type(def.box) == "table" then
        box = {
            hx = math.abs(tonumber(def.box.hx or def.box.x or def.box[1]) or 1),
            hy = math.abs(tonumber(def.box.hy or def.box.y or def.box[2]) or 1),
            hz = math.abs(tonumber(def.box.hz or def.box.z or def.box[3]) or 1),
        }
    end

    local trigger = {
        name = def.name,
        pos = pos,
        radius = box and nil or math.abs(tonumber(def.radius) or 3.0),
        box = box,
        once = def.once == true,
        cooldown = math.max(0, tonumber(def.cooldown) or 0),
        enabled = def.enabled ~= false,
        color = def.color,
        onEnter = def.onEnter,
        onExit = def.onExit,
        inside = false,
        consumed = false,
        lastTriggered = -1e9,
    }

    local st = Zones._state
    if not st.triggers[def.name] then
        st.order[#st.order + 1] = def.name
    end
    st.triggers[def.name] = trigger
    Zones._ensureTick()
    installInspector()
    return trigger
end

-- Removes a zone trigger by name.
function Game.RemoveZoneTrigger(name)
    local st = Zones._state
    if not st.triggers[name] then return false end
    st.triggers[name] = nil
    for i = #st.order, 1, -1 do
        if st.order[i] == name then
            table.remove(st.order, i)
        end
    end
    return true
end

-- Enables or disables a registered zone trigger by name.
function Game.SetZoneTriggerEnabled(name, enabled)
    local tr = Zones._state.triggers[name]
    if not tr then return false end
    tr.enabled = enabled == true
    return true
end

-- Removes all registered zone triggers.
function Game.ClearZoneTriggers()
    Zones._state.triggers = {}
    Zones._state.order = {}
end

-- Returns an ordered list of all registered zone triggers.
function Game.ListZoneTriggers()
    local out = {}
    for _, name in ipairs(Zones._state.order) do
        if Zones._state.triggers[name] then
            out[#out + 1] = Zones._state.triggers[name]
        end
    end
    return out
end
