-- CrabeLoader
-- File description:
-- In-game map debugging utilities: waypoints, light watches, 3D wireframe overlays
-- projected through Crabe.Camera.WorldToScreen, inspector hooks for zones/events,
-- and an ImGui panel auto-registered under Crabe.Menu ("Dev / Map Debug").
--
-- Authors: @LucasLhomme

Crabe = Crabe or {}
Crabe.Debug = Crabe.Debug or {}

local Debug = Crabe.Debug

Debug._state = Debug._state or {
    overlayEnabled = false,
    panelOpen = false,
    waypoints = {},
    waypointOrder = {},
    lightWatches = {},
    lightOrder = {},
    inspectors = {},
    inspectorOrder = {},
    skyInput = "tbx_basic_skydome",
    skyDuration = 1.5,
    skyStatus = "",
    lightStatus = "",
    spawnInput = "",
    waypointName = "Point_1",
    lightNameInput = "",
    lightIntensityInput = 1.0,
    lightFalloffInput = 15.0,
    menuInstalled = false,
}

local function safePlayerPos(playerId)
    if type(Game.GetAvatarHandle) ~= "function" or type(Game.ActorPosition) ~= "function" then
        return nil
    end
    local okH, handle = pcall(Game.GetAvatarHandle, playerId)
    if not okH or type(handle) ~= "number" or handle == 0 then return nil end
    local okP, x, y, z = pcall(Game.ActorPosition, handle)
    if not okP or not x then return nil end
    return x, y, z, handle
end

local function safeCall(fn, ...)
    if type(fn) ~= "function" then return nil end
    local ok, a, b, c = pcall(fn, ...)
    if not ok then return nil end
    return a, b, c
end

-- Enables or disables the 3D wireframe debug overlay.
function Debug.SetOverlayEnabled(enabled)
    Debug.InstallMenu()
    Debug._state.overlayEnabled = enabled == true
    return Debug._state.overlayEnabled
end

-- Returns whether the 3D wireframe debug overlay is enabled.
function Debug.IsOverlayEnabled()
    return Debug._state.overlayEnabled == true
end

-- Opens or closes the ImGui Map Debug panel.
function Debug.SetPanelOpen(open)
    Debug.InstallMenu()
    Debug._state.panelOpen = open == true
    return Debug._state.panelOpen
end

-- Returns whether the ImGui Map Debug panel is open.
function Debug.IsPanelOpen()
    return Debug._state.panelOpen == true
end

-- Saves a named waypoint; defaults to current player position when coordinates are omitted.
function Debug.SaveWaypoint(name, x, y, z)
    if type(name) ~= "string" or name == "" then
        error("Crabe.Debug.SaveWaypoint: name must be a non-empty string", 2)
    end
    if x == nil or y == nil or z == nil then
        local px, py, pz = safePlayerPos()
        if not px then return false, "player position unavailable" end
        x, y, z = px, py, pz
    end
    local st = Debug._state
    if not st.waypoints[name] then
        st.waypointOrder[#st.waypointOrder + 1] = name
    end
    Debug.InstallMenu()
    st.waypoints[name] = {
        name = name,
        x = x,
        y = y,
        z = z,
        world = safeCall(Game.CurrentWorld) or "",
        zone = safeCall(Game.CurrentZone) or "",
    }
    return true, st.waypoints[name]
end

-- Removes a saved waypoint by name.
function Debug.RemoveWaypoint(name)
    local st = Debug._state
    if not st.waypoints[name] then return false end
    st.waypoints[name] = nil
    for i = #st.waypointOrder, 1, -1 do
        if st.waypointOrder[i] == name then
            table.remove(st.waypointOrder, i)
        end
    end
    return true
end

-- Returns an ordered list of saved waypoint tables.
function Debug.ListWaypoints()
    local st = Debug._state
    local out = {}
    for _, name in ipairs(st.waypointOrder) do
        if st.waypoints[name] then
            out[#out + 1] = st.waypoints[name]
        end
    end
    return out
end

-- Teleports the player avatar to a saved waypoint.
function Debug.TeleportToWaypoint(name, playerId)
    local wp = Debug._state.waypoints[name]
    if not wp then return false, "unknown waypoint" end
    local _, _, _, handle = safePlayerPos(playerId)
    if not handle then return false, "no avatar" end
    return Game.PlaceActor(handle, wp.x, wp.y, wp.z)
end

-- Adds a world light node name to the debug panel watch list.
function Debug.AddLightWatch(name, intensity, falloff)
    if type(name) ~= "string" or name == "" then
        error("Crabe.Debug.AddLightWatch: name must be a non-empty string", 2)
    end
    local st = Debug._state
    if not st.lightWatches[name] then
        st.lightOrder[#st.lightOrder + 1] = name
    end
    Debug.InstallMenu()
    local info = safeCall(Game.GetWorldLightInfo, name)
    local r = 1.0
    local g = 1.0
    local b = 1.0
    local finalIntensity = tonumber(intensity) or (info and info.intensity) or 1.0
    local finalFalloff = tonumber(falloff) or (info and info.falloff) or 15.0
    if type(info) == "table" then
        r = tonumber(info.r) or 1.0
        g = tonumber(info.g) or 1.0
        b = tonumber(info.b) or 1.0
    end
    st.lightWatches[name] = {
        name = name,
        intensity = finalIntensity,
        falloff = finalFalloff,
        r = r,
        g = g,
        b = b,
    }
    return st.lightWatches[name]
end

-- Removes a watched light by name.
function Debug.RemoveLightWatch(name)
    local st = Debug._state
    if not st.lightWatches[name] then return false end
    st.lightWatches[name] = nil
    for i = #st.lightOrder, 1, -1 do
        if st.lightOrder[i] == name then
            table.remove(st.lightOrder, i)
        end
    end
    return true
end

-- Returns the ordered list of watched light entries.
function Debug.ListLightWatches()
    local st = Debug._state
    local out = {}
    for _, name in ipairs(st.lightOrder) do
        if st.lightWatches[name] then
            out[#out + 1] = st.lightWatches[name]
        end
    end
    return out
end

-- Registers an inspector extension ({ drawPanel = fn(), drawOverlay = fn() }).
-- Used by 34_zones.lua and 36_events_director.lua to stay decoupled from the UI.
function Debug.RegisterInspector(id, provider)
    if type(id) ~= "string" or id == "" then
        error("Crabe.Debug.RegisterInspector: id must be a non-empty string", 2)
    end
    if type(provider) ~= "table" then
        error("Crabe.Debug.RegisterInspector: provider must be a table", 2)
    end
    local st = Debug._state
    if not st.inspectors[id] then
        st.inspectorOrder[#st.inspectorOrder + 1] = id
    end
    Debug.InstallMenu()
    st.inspectors[id] = provider
    return provider
end

local function projectPoint(x, y, z)
    if not Crabe.Camera or type(Crabe.Camera.WorldToScreen) ~= "function" then
        return nil
    end
    local sx, sy, visible, depth = Crabe.Camera.WorldToScreen(x, y, z)
    if sx == nil or depth == nil or depth <= 0.001 then
        return nil
    end
    return sx, sy, visible, depth
end

local function drawLine3D(x1, y1, z1, x2, y2, z2, color, thickness)
    local imgui = Crabe.ImGui
    if not imgui then return false end
    if type(imgui.DrawLine3D) == "function" then
        imgui.DrawLine3D(x1, y1, z1, x2, y2, z2, color or 0xFF00FFFF, thickness or 1.5, 0)
        return true
    end
    if type(imgui.DrawLine) ~= "function" then return false end
    local sx1, sy1, v1 = projectPoint(x1, y1, z1)
    local sx2, sy2, v2 = projectPoint(x2, y2, z2)
    if not sx1 or not sx2 or (not v1 and not v2) then return false end
    imgui.DrawLine(sx1, sy1, sx2, sy2, color or 0xFF00FFFF, thickness or 1.5)
    return true
end

-- Draws a 3D world-space line segment, projected in Present when supported.
function Debug.DrawLine(x1, y1, z1, x2, y2, z2, color, thickness)
    return drawLine3D(x1, y1, z1, x2, y2, z2, color, thickness)
end

-- Draws a 3D polyline through an ordered list of {x, y, z} points.
function Debug.DrawPath3D(points, color, loop, label)
    if type(points) ~= "table" or #points < 2 then return 0 end
    local col = color or 0xFF00CCFF
    local drawn = 0
    local n = #points
    for i = 1, n - 1 do
        local a, b = points[i], points[i + 1]
        if a and b and drawLine3D(a.x or a[1], a.y or a[2], a.z or a[3],
                                  b.x or b[1], b.y or b[2], b.z or b[3], col, 1.4) then
            drawn = drawn + 1
        end
    end
    if loop and n > 2 then
        local a, b = points[n], points[1]
        if a and b and drawLine3D(a.x or a[1], a.y or a[2], a.z or a[3],
                                  b.x or b[1], b.y or b[2], b.z or b[3], col, 1.4) then
            drawn = drawn + 1
        end
    end
    if label and label ~= "" then
        local first = points[1]
        if first then
            Debug.DrawMarker(first.x or first[1], (first.y or first[2]) + 0.5, first.z or first[3], label, col)
        end
    end
    return drawn
end

-- Draws a 3D world-space label and small crosshair marker.
function Debug.DrawMarker(x, y, z, label, color)
    local imgui = Crabe.ImGui
    if not imgui then return false end
    local col = color or 0xFF00FFAA
    if type(imgui.DrawMarker3D) == "function" then
        imgui.DrawMarker3D(x, y, z, label and tostring(label) or "", col, 16, 1, 0xEE000000, 0)
        return true
    end
    local sx, sy, visible = projectPoint(x, y, z)
    if not sx or not visible then return false end
    if type(imgui.DrawCircle) == "function" then
        imgui.DrawCircle(sx, sy, 4.0, col, 1.5)
    end
    if label and label ~= "" and type(imgui.DrawText) == "function" then
        imgui.DrawText(sx + 8.0, sy - 8.0, tostring(label), col, 16, 1, 0, 0, 0xEE000000)
    end
    return true
end

-- Draws a 3D wireframe sphere (XZ, XY, YZ rings), projected in Present when supported.
function Debug.DrawSphereWireframe(cx, cy, cz, radius, color, segments, label)
    local segs = segments or 16
    local r = radius or 1.0
    local col = color or 0xFF00FFAA
    local imgui = Crabe.ImGui
    if imgui and type(imgui.DrawSphere3D) == "function" then
        imgui.DrawSphere3D(cx, cy, cz, r, col, segs, label and tostring(label) or "", 1.2, 0)
        return segs * 3
    end
    local drawn = 0
    local step = (2.0 * math.pi) / segs
    for i = 0, segs - 1 do
        local a0 = i * step
        local a1 = (i + 1) * step
        local c0, s0 = math.cos(a0) * r, math.sin(a0) * r
        local c1, s1 = math.cos(a1) * r, math.sin(a1) * r
        if drawLine3D(cx + c0, cy, cz + s0, cx + c1, cy, cz + s1, col, 1.2) then drawn = drawn + 1 end
        if drawLine3D(cx + c0, cy + s0, cz, cx + c1, cy + s1, cz, col, 1.0) then drawn = drawn + 1 end
        if drawLine3D(cx, cy + c0, cz + s0, cx, cy + c1, cz + s1, col, 1.0) then drawn = drawn + 1 end
    end
    if label then
        Debug.DrawMarker(cx, cy + r * 0.5, cz, label, col)
    end
    return drawn
end

-- Draws a 3D wireframe axis-aligned box centered at (cx, cy, cz) with half-extents (hx, hy, hz).
function Debug.DrawBoxWireframe(cx, cy, cz, hx, hy, hz, color, label)
    local col = color or 0xFFFFAA00
    local imgui = Crabe.ImGui
    if imgui and type(imgui.DrawBox3D) == "function" then
        imgui.DrawBox3D(cx, cy, cz, hx, hy, hz, col, label and tostring(label) or "", 1.2, 0)
        return 12
    end
    local corners = {
        { cx - hx, cy - hy, cz - hz },
        { cx + hx, cy - hy, cz - hz },
        { cx + hx, cy - hy, cz + hz },
        { cx - hx, cy - hy, cz + hz },
        { cx - hx, cy + hy, cz - hz },
        { cx + hx, cy + hy, cz - hz },
        { cx + hx, cy + hy, cz + hz },
        { cx - hx, cy + hy, cz + hz },
    }
    local edges = {
        { 1, 2 }, { 2, 3 }, { 3, 4 }, { 4, 1 },
        { 5, 6 }, { 6, 7 }, { 7, 8 }, { 8, 5 },
        { 1, 5 }, { 2, 6 }, { 3, 7 }, { 4, 8 },
    }
    local drawn = 0
    for _, e in ipairs(edges) do
        local a, b = corners[e[1]], corners[e[2]]
        if drawLine3D(a[1], a[2], a[3], b[1], b[2], b[3], col, 1.2) then
            drawn = drawn + 1
        end
    end
    if label then
        Debug.DrawMarker(cx, cy + hy, cz, label, col)
    end
    return drawn
end

local function drawOverlay()
    local st = Debug._state
    if not st.overlayEnabled then return end
    for _, name in ipairs(st.waypointOrder) do
        local wp = st.waypoints[name]
        if wp then
            Debug.DrawMarker(wp.x, wp.y + 1.0, wp.z, "WP: " .. wp.name, 0xFF66CCFF)
        end
    end
    for _, id in ipairs(st.inspectorOrder) do
        local provider = st.inspectors[id]
        if provider and type(provider.drawOverlay) == "function" then
            pcall(provider.drawOverlay)
        end
    end
end

local function drawPanel()
    local st = Debug._state
    local imgui = Crabe.ImGui
    if not st.panelOpen or not imgui or type(imgui.Begin) ~= "function" then return end

    if type(imgui.SetNextWindowSize) == "function" then
        imgui.SetNextWindowSize(560, 540, 2) -- FirstUseEver = 2
    end
    local visible, open = imgui.Begin("Crabe Map Debug", st.panelOpen)
    st.panelOpen = open ~= false
    if not visible then
        imgui.End()
        return
    end

    local px, py, pz = safePlayerPos()
    local world = safeCall(Game.CurrentWorld) or "?"
    local zone = safeCall(Game.CurrentZone) or "?"
    imgui.Text(string.format("World: %s  |  Zone: %s", tostring(world), tostring(zone)))
    if px then
        imgui.Text(string.format("Player: %.2f, %.2f, %.2f", px, py, pz))
    else
        imgui.TextDisabled("Player: unavailable")
    end

    st.overlayEnabled = imgui.Checkbox("3D Wireframe Overlay", st.overlayEnabled)
    if imgui.Button("TP to FreeCam") and Crabe.Camera and type(Crabe.Camera.MovePlayerToCamera) == "function" then
        pcall(Crabe.Camera.MovePlayerToCamera)
    end
    imgui.Separator()

    if imgui.BeginTabBar("CrabeMapDebugTabs") then
        if imgui.BeginTabItem("Waypoints") then
            local nameVal, nameChanged = imgui.InputText("Name", st.waypointName, 64)
            if nameChanged then st.waypointName = nameVal end
            if imgui.Button("Save Current Pos") and st.waypointName ~= "" then
                Debug.SaveWaypoint(st.waypointName)
            end
            for _, name in ipairs(st.waypointOrder) do
                local wp = st.waypoints[name]
                if wp then
                    imgui.Text(string.format("%s (%.1f, %.1f, %.1f)", wp.name, wp.x, wp.y, wp.z))
                    imgui.SameLine()
                    if imgui.Button("TP##wp_" .. wp.name) then
                        Debug.TeleportToWaypoint(wp.name)
                    end
                    imgui.SameLine()
                    if imgui.Button("Del##wp_" .. wp.name) then
                        Debug.RemoveWaypoint(wp.name)
                    end
                end
            end
            imgui.EndTabItem()
        end

        if imgui.BeginTabItem("Sky & Lights") then
            local skyVal, skyChanged = imgui.InputText("Realm", st.skyInput, 64)
            if skyChanged then st.skyInput = skyVal end
            st.skyDuration = imgui.SliderFloat("Blend (s)", st.skyDuration, 0.0, 10.0)
            if imgui.Button("Load Sky") and type(Game.LoadSkyDome) == "function" and st.skyInput ~= "" then
                local okCall, loaded = pcall(Game.LoadSkyDome, st.skyInput)
                if okCall and loaded then
                    st.skyStatus = "Loaded: " .. st.skyInput
                else
                    st.skyStatus = "Failed: '" .. st.skyInput .. "' not found (sky unchanged)"
                end
            end
            imgui.SameLine()
            if imgui.Button("Blend Sky") and type(Game.BlendToSky) == "function" and st.skyInput ~= "" then
                local okCall, started = pcall(Game.BlendToSky, st.skyInput, st.skyDuration, {
                    swapAtEnd = true,
                    onComplete = function(done, realm)
                        st.skyStatus = done and ("Blended: " .. tostring(realm))
                            or ("Blend failed: " .. tostring(realm))
                    end,
                })
                if okCall and started then
                    st.skyStatus = "Blending to: " .. st.skyInput
                else
                    st.skyStatus = "Blend unavailable for '" .. st.skyInput .. "'"
                end
            end
            imgui.SameLine()
            if imgui.Button("Cancel Blend") and type(Game.CancelSkyBlend) == "function" then
                pcall(Game.CancelSkyBlend)
                st.skyStatus = "Blend cancelled"
            end
            local presets = {
                { "Basic", "tbx_basic_skydome" },
                { "Spidey", "tbx_spd_skydome" },
                { "Hoth", "tbx_hoth_skydome" },
                { "Tat", "tbx_tat_skydome" },
                { "Night", "krt_dc_skydome_alt_a_night" },
            }
            for i, preset in ipairs(presets) do
                if i > 1 then imgui.SameLine() end
                if imgui.Button(preset[1] .. "##skypreset") then
                    st.skyInput = preset[2]
                    if type(Game.LoadSkyDome) == "function" then
                        local okCall, loaded = pcall(Game.LoadSkyDome, preset[2])
                        st.skyStatus = (okCall and loaded) and ("Loaded: " .. preset[2])
                            or ("Failed: " .. preset[2])
                    end
                end
            end
            if st.skyStatus ~= "" then
                imgui.TextDisabled(st.skyStatus)
            end
            imgui.Separator()
            local lightVal, lightChanged = imgui.InputText("Light Node", st.lightNameInput, 96)
            if lightChanged then st.lightNameInput = lightVal end
            if imgui.Button("Watch Light") and st.lightNameInput ~= "" then
                Debug.AddLightWatch(st.lightNameInput, st.lightIntensityInput, st.lightFalloffInput)
            end
            if #st.lightOrder > 0 then
                local lightPresets = {
                    { "Day", { intensity = 2.0, color = { 1.0, 0.98, 0.92 }, falloff = 25.0 } },
                    { "Dusk", { intensity = 1.4, color = { 1.0, 0.62, 0.32 }, falloff = 20.0 } },
                    { "Night", { intensity = 0.6, color = { 0.45, 0.58, 1.0 }, falloff = 16.0 } },
                }
                for i, presetDef in ipairs(lightPresets) do
                    if i > 1 then imgui.SameLine() end
                    if imgui.Button(presetDef[1] .. "##lightpreset") and type(Game.ApplyLightPreset) == "function" then
                        local batch = {}
                        local spec = presetDef[2]
                        for _, name in ipairs(st.lightOrder) do
                            batch[name] = {
                                intensity = spec.intensity,
                                color = { spec.color[1], spec.color[2], spec.color[3] },
                                falloff = spec.falloff,
                            }
                        end
                        local okPreset, applied, failed = pcall(Game.ApplyLightPreset, batch)
                        if okPreset then
                            local failedSet = {}
                            local failCount = 0
                            if type(failed) == "table" then
                                failCount = #failed
                                for _, fname in ipairs(failed) do
                                    failedSet[fname] = true
                                end
                            end
                            st.lightStatus = string.format("%s: %d applied, %d failed",
                                presetDef[1], tonumber(applied) or 0, failCount)
                            for _, name in ipairs(st.lightOrder) do
                                local w = st.lightWatches[name]
                                if w and not failedSet[name] then
                                    w.intensity = spec.intensity
                                    w.falloff = spec.falloff
                                    w.r = spec.color[1]
                                    w.g = spec.color[2]
                                    w.b = spec.color[3]
                                end
                            end
                        else
                            st.lightStatus = "Preset failed: " .. presetDef[1]
                        end
                    end
                end
            end
            if st.lightStatus ~= "" then
                imgui.TextDisabled(st.lightStatus)
            end
            for _, name in ipairs(st.lightOrder) do
                local watch = st.lightWatches[name]
                if watch then
                    imgui.Text(watch.name)
                    local info = safeCall(Game.GetWorldLightInfo, watch.name)
                    if type(info) == "table" then
                        imgui.TextDisabled(string.format(
                            "Live: int=%.2f rgb=(%.2f, %.2f, %.2f) fall=%.1f vt=0x%X",
                            tonumber(info.intensity) or 0.0,
                            tonumber(info.r) or 0.0,
                            tonumber(info.g) or 0.0,
                            tonumber(info.b) or 0.0,
                            tonumber(info.falloff) or 0.0,
                            tonumber(info.vtableRva) or 0
                        ))
                    elseif type(Game.GetWorldLightInfo) == "function" then
                        imgui.TextDisabled("Live: unavailable / node not found")
                    end
                    local newInt = imgui.SliderFloat("Int##" .. watch.name, watch.intensity, 0.0, 20.0)
                    if newInt ~= watch.intensity then
                        watch.intensity = newInt
                        if type(Game.SetWorldPointLightIntensity) == "function" then
                            pcall(Game.SetWorldPointLightIntensity, watch.name, newInt)
                        end
                    end
                    local newFall = imgui.SliderFloat("Fall##" .. watch.name, watch.falloff, 0.0, 100.0)
                    if newFall ~= watch.falloff then
                        watch.falloff = newFall
                        if type(Game.SetWorldLightFalloff) == "function" then
                            pcall(Game.SetWorldLightFalloff, watch.name, newFall)
                        end
                    end
                    local newR = imgui.SliderFloat("R##" .. watch.name, watch.r or 1.0, 0.0, 1.0)
                    local newG = imgui.SliderFloat("G##" .. watch.name, watch.g or 1.0, 0.0, 1.0)
                    local newB = imgui.SliderFloat("B##" .. watch.name, watch.b or 1.0, 0.0, 1.0)
                    if newR ~= watch.r or newG ~= watch.g or newB ~= watch.b then
                        watch.r, watch.g, watch.b = newR, newG, newB
                        if type(Game.SetWorldLightColor) == "function" then
                            pcall(Game.SetWorldLightColor, watch.name, newR, newG, newB)
                        end
                    end
                end
            end
            imgui.EndTabItem()
        end

        if imgui.BeginTabItem("Spawn") then
            local spawnVal, spawnChanged = imgui.InputText("Actor Params", st.spawnInput, 128)
            if spawnChanged then st.spawnInput = spawnVal end
            if imgui.Button("Spawn Near Player") and st.spawnInput ~= ""
               and type(Game.SpawnActorNearPlayer) == "function" then
                pcall(Game.SpawnActorNearPlayer, st.spawnInput, 1, 4)
            end
            imgui.EndTabItem()
        end

        for _, id in ipairs(st.inspectorOrder) do
            local provider = st.inspectors[id]
            if provider and type(provider.drawPanel) == "function" then
                if imgui.BeginTabItem(provider.title or id) then
                    pcall(provider.drawPanel)
                    imgui.EndTabItem()
                end
            end
        end
        imgui.EndTabBar()
    end

    imgui.End()
end

-- Renders the active 3D debug overlay and/or ImGui debug panel for the current frame.
function Debug.Draw()
    drawOverlay()
    drawPanel()
end

-- Registers the "Dev / Map Debug" submenu entries in Crabe.Menu (idempotent).
function Debug.InstallMenu()
    if Debug._state.menuInstalled then return true end
    if not Crabe.Menu or type(Crabe.Menu.registerInCategory) ~= "function" then
        return false
    end
    Debug._state.menuInstalled = true

    local cat = "Dev / Map Debug"
    Crabe.Menu.registerInCategory(cat, {
        label = "Map Debug Panel",
        toggle = true,
        state = Debug._state.panelOpen,
        onToggle = function(on)
            Debug.SetPanelOpen(on)
            return on and "Map Debug panel open" or "Map Debug panel closed"
        end,
    })
    Crabe.Menu.registerInCategory(cat, {
        label = "3D Wireframe Overlay",
        toggle = true,
        state = Debug._state.overlayEnabled,
        onToggle = function(on)
            Debug.SetOverlayEnabled(on)
            return on and "3D overlay enabled" or "3D overlay disabled"
        end,
    })
    Crabe.Menu.registerInCategory(cat, {
        label = "Save Current Waypoint",
        action = function()
            local idx = #Debug._state.waypointOrder + 1
            local ok, res = Debug.SaveWaypoint("WP_" .. idx)
            if ok then
                return string.format("Saved %s (%.1f, %.1f, %.1f)", res.name, res.x, res.y, res.z)
            end
            return "Failed: " .. tostring(res)
        end,
    })
    Crabe.Menu.registerInCategory(cat, {
        label = "Print Coords / World / Zone",
        action = function()
            local px, py, pz = safePlayerPos()
            local world = safeCall(Game.CurrentWorld) or "?"
            local zone = safeCall(Game.CurrentZone) or "?"
            local msg = px
                and string.format("World=%s Zone=%s Pos=(%.2f, %.2f, %.2f)", world, zone, px, py, pz)
                or string.format("World=%s Zone=%s Pos=unavailable", world, zone)
            if Crabe.write then Crabe.write(msg) end
            return msg
        end,
    })
    Crabe.Menu.registerInCategory(cat, {
        label = "Teleport to FreeCam",
        action = function()
            if not Crabe.Camera or type(Crabe.Camera.MovePlayerToCamera) ~= "function" then
                return "FreeCam unavailable"
            end
            local ok, err = Crabe.Camera.MovePlayerToCamera()
            return ok and "Teleported to FreeCam" or ("Failed: " .. tostring(err))
        end,
    })
    return true
end

