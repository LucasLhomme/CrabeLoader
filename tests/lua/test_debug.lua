-- Crabe.Camera.WorldToScreen and Crabe.Debug -- src/api/26_camera.lua, src/api/37_debug.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Crabe.Camera.WorldToScreen & Crabe.Debug", cases = {} }

suite.cases[#suite.cases + 1] = {
    "WorldToScreen multiplies by ImGui display size and normalizes properly",
    function(state)
        local captured = {}
        state.Crabe.ImGui = {
            GetDisplaySize = function() return 1920, 1080 end,
        }
        state.Crabe._worldToScreen = function(x, y, z, w, h, pid)
            captured = { x = x, y = y, z = z, w = w, h = h, pid = pid }
            return w * 0.5, h * 0.5, true, 12.5
        end

        local sx, sy, visible, depth = state.Crabe.Camera.WorldToScreen(1, 2, 3)
        assertEquals(captured.w, 1920)
        assertEquals(captured.h, 1080)
        assertEquals(sx, 960)
        assertEquals(sy, 540)
        assertTrue(visible)
        assertEquals(depth, 12.5)

        local u, v = state.Crabe.Camera.WorldToScreenNormalized(1, 2, 3)
        assertEquals(u, 0.5)
        assertEquals(v, 0.5)
    end,
}

suite.cases[#suite.cases + 1] = {
    "Debug waypoints save, list, teleport, and remove cleanly",
    function(state)
        state._G = state
        local placed
        state.Game.GetAvatarHandle = function() return 42 end
        state.Game.ActorPosition = function() return 10, 20, 30 end
        state.Game.PlaceActor = function(h, x, y, z)
            placed = { h = h, x = x, y = y, z = z }
            return true
        end
        state.UI_CurrentWorldName = function() return "Marvel_City" end
        state.UI_GetPlayerZoneName = function() return "TimesSquare" end

        local ok, wp = state.Crabe.Debug.SaveWaypoint("Tower")
        assertTrue(ok)
        assertEquals(wp.x, 10)
        assertEquals(wp.world, "Marvel_City")
        assertEquals(wp.zone, "TimesSquare")
        assertEquals(#state.Crabe.Debug.ListWaypoints(), 1)

        assertTrue(state.Crabe.Debug.TeleportToWaypoint("Tower"))
        assertEquals(placed.h, 42)
        assertEquals(placed.z, 30)

        assertTrue(state.Crabe.Debug.RemoveWaypoint("Tower"))
        assertEquals(#state.Crabe.Debug.ListWaypoints(), 0)
        assertFalse(state.Crabe.Debug.RemoveWaypoint("Tower"))
    end,
}

suite.cases[#suite.cases + 1] = {
    "Debug wireframe overlay draws lines and markers via WorldToScreen",
    function(state)
        local lines, circles, texts = 0, 0, 0
        state.Crabe.ImGui = {
            GetDisplaySize = function() return 1280, 720 end,
            DrawLine = function() lines = lines + 1 end,
            DrawCircle = function() circles = circles + 1 end,
            DrawText = function() texts = texts + 1 end,
        }
        state.Crabe._worldToScreen = function(x, y, z)
            return 640 + x * 10, 360 - y * 10, true, 10.0 + z
        end

        local sphereLines = state.Crabe.Debug.DrawSphereWireframe(0, 0, 0, 5, 0xFF00FFAA, 8, "ZoneA")
        assertEquals(sphereLines, 24, "8 segments * 3 rings")
        local boxLines = state.Crabe.Debug.DrawBoxWireframe(0, 0, 0, 2, 2, 2, 0xFFFFAA00, "BoxA")
        assertEquals(boxLines, 12, "12 box edges")
        assertEquals(lines, 36)
        assertEquals(circles, 2)
        assertEquals(texts, 2)
    end,
}

suite.cases[#suite.cases + 1] = {
    "Debug auto-registers Dev / Map Debug category in Crabe.Menu and runs inspectors",
    function(state)
        local overlayRan = false
        state.Crabe.Debug.RegisterInspector("test", {
            title = "Test",
            drawOverlay = function() overlayRan = true end,
        })
        local found = false
        for _, item in ipairs(state.Crabe.Menu.root.items) do
            if item.label == "Dev / Map Debug" and item.submenu then
                found = true
            end
        end
        assertTrue(found, "Dev / Map Debug category installed")

        state.Crabe.Debug.SetOverlayEnabled(true)
        state.Crabe.Debug.Draw()
        assertTrue(overlayRan, "inspector drawOverlay invoked")
    end,
}

suite.cases[#suite.cases + 1] = {
    "Debug panel ignores stale InputText snapshot when changed flag is false",
    function(state)
        local staleValue = "caca"
        local changedFlag = false
        state.Crabe.ImGui = {
            Begin = function() return true, true end,
            End = function() end,
            Text = function() end,
            TextDisabled = function() end,
            Checkbox = function(_, v) return v end,
            Button = function() return false end,
            Separator = function() end,
            SameLine = function() end,
            BeginTabBar = function() return true end,
            EndTabBar = function() end,
            BeginTabItem = function(label) return label == "Sky & Lights" end,
            EndTabItem = function() end,
            SliderFloat = function(_, v) return v end,
            InputText = function(label)
                if label == "Realm" then
                    return staleValue, changedFlag
                end
                return "", false
            end,
        }

        state.Crabe.Debug._state.skyInput = "tbx_basic_skydome"
        state.Crabe.Debug.SetPanelOpen(true)
        state.Crabe.Debug.Draw()
        assertEquals(state.Crabe.Debug._state.skyInput, "tbx_basic_skydome", "unchanged InputText must not revert skyInput")

        staleValue = "tbx_hoth_skydome"
        changedFlag = true
        state.Crabe.Debug.Draw()
        assertEquals(state.Crabe.Debug._state.skyInput, "tbx_hoth_skydome", "changed InputText must update skyInput")
    end,
}

suite.cases[#suite.cases + 1] = {
    "Sky & Lights tab exposes Cancel Blend, live light info, RGB color sliders, and light presets",
    function(state)
        local cancelled = false
        local colorCall = nil
        local presetCall = nil
        local disabledTexts = {}
        local clickLabel = nil
        local sliderOverrides = {}

        state.Crabe._lightGetInfo = function(name)
            if name == "KeyLight" then
                return 2.5, 0.8, 0.5, 0.2, 24.0, 0x173CF2C
            end
            return nil
        end
        state.Crabe._lightSetColor = function(name, r, g, b)
            colorCall = { name = name, r = r, g = g, b = b }
            return true
        end
        state.Crabe._lightSetIntensity = function() return true end
        state.Crabe._lightSetFalloffRadius = function() return true end
        state.Game.CancelSkyBlend = function()
            cancelled = true
        end
        state.Game.ApplyLightPreset = function(batch)
            presetCall = batch
            return 1, {}
        end

        state.Crabe.ImGui = {
            Begin = function() return true, true end,
            End = function() end,
            Text = function() end,
            TextDisabled = function(msg) disabledTexts[#disabledTexts + 1] = msg end,
            Checkbox = function(_, v) return v end,
            Button = function(label) return label == clickLabel end,
            Separator = function() end,
            SameLine = function() end,
            BeginTabBar = function() return true end,
            EndTabBar = function() end,
            BeginTabItem = function(label) return label == "Sky & Lights" end,
            EndTabItem = function() end,
            SliderFloat = function(label, v)
                if sliderOverrides[label] ~= nil then return sliderOverrides[label] end
                return v
            end,
            InputText = function(_, v) return v, false end,
        }

        state.Crabe.Debug.AddLightWatch("KeyLight")
        state.Crabe.Debug.SetPanelOpen(true)

        -- 1. Live light info readout + Cancel Blend button.
        clickLabel = "Cancel Blend"
        state.Crabe.Debug.Draw()
        assertTrue(cancelled, "Cancel Blend button calls Game.CancelSkyBlend")
        local sawLive = false
        for _, line in ipairs(disabledTexts) do
            if line:find("int=2.50", 1, true) and line:find("vt=0x173CF2C", 1, true) then
                sawLive = true
            end
        end
        assertTrue(sawLive, "live light readout displays intensity and vtableRva")

        -- 2. RGB slider invokes Game.SetWorldLightColor.
        clickLabel = nil
        sliderOverrides["R##KeyLight"] = 0.25
        state.Crabe.Debug.Draw()
        assertTrue(colorCall ~= nil, "RGB slider invokes SetWorldLightColor")
        assertEquals(colorCall.name, "KeyLight")
        assertEquals(colorCall.r, 0.25)

        -- 3. Day/Dusk/Night preset button calls Game.ApplyLightPreset.
        sliderOverrides = {}
        clickLabel = "Dusk##lightpreset"
        state.Crabe.Debug.Draw()
        assertTrue(presetCall ~= nil and presetCall["KeyLight"] ~= nil, "Dusk preset applies to watched lights")
        assertEquals(state.Crabe.Debug._state.lightStatus, "Dusk: 1 applied, 0 failed")
    end,
}

suite.cases[#suite.cases + 1] = {
    "Debug.DrawLine and Debug.DrawPath3D draw open and closed polylines with label",
    function(state)
        local lines, markers = 0, 0
        state.Crabe.ImGui = {
            GetDisplaySize = function() return 1280, 720 end,
            DrawLine = function() lines = lines + 1 end,
            DrawCircle = function() end,
            DrawText = function() markers = markers + 1 end,
        }
        state.Crabe._worldToScreen = function(x, y, z)
            return 640 + x * 10, 360 - y * 10, true, 10.0 + z
        end

        assertTrue(state.Crabe.Debug.DrawLine(0, 0, 0, 1, 1, 1, 0xFFFFFFFF, 1.5))
        assertEquals(lines, 1)

        local pts = { { 0, 0, 0 }, { x = 5, y = 0, z = 0 }, { 5, 0, 5 } }
        local openCount = state.Crabe.Debug.DrawPath3D(pts, 0xFF00FF00, false, "Open")
        assertEquals(openCount, 2)
        local closedCount = state.Crabe.Debug.DrawPath3D(pts, 0xFF00FF00, true, "Closed")
        assertEquals(closedCount, 3)
        assertEquals(lines, 6)
        assertEquals(markers, 2)
        assertEquals(state.Crabe.Debug.DrawPath3D({ { 0, 0, 0 } }), 0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "Sky & Lights preset only updates sliders for lights that succeeded",
    function(state)
        local clickLabel = nil
        state.Game.ApplyLightPreset = function()
            return 1, { "BadLight" }
        end
        state.Crabe.ImGui = {
            Begin = function() return true, true end,
            End = function() end,
            Text = function() end,
            TextDisabled = function() end,
            Checkbox = function(_, v) return v end,
            Button = function(label) return label == clickLabel end,
            Separator = function() end,
            SameLine = function() end,
            BeginTabBar = function() return true end,
            EndTabBar = function() end,
            BeginTabItem = function(label) return label == "Sky & Lights" end,
            EndTabItem = function() end,
            SliderFloat = function(_, v) return v end,
            InputText = function(_, v) return v, false end,
        }

        state.Crabe.Debug.AddLightWatch("GoodLight")
        state.Crabe.Debug.AddLightWatch("BadLight")
        state.Crabe.Debug._state.lightWatches["GoodLight"].intensity = 1.0
        state.Crabe.Debug._state.lightWatches["BadLight"].intensity = 7.5
        state.Crabe.Debug.SetPanelOpen(true)

        clickLabel = "Dusk##lightpreset"
        state.Crabe.Debug.Draw()

        assertEquals(state.Crabe.Debug._state.lightStatus, "Dusk: 1 applied, 1 failed")
        assertEquals(state.Crabe.Debug._state.lightWatches["BadLight"].intensity, 7.5,
            "failed light slider must stay unchanged")
        assertTrue(state.Crabe.Debug._state.lightWatches["GoodLight"].intensity ~= 1.0,
            "succeeded light slider updates to preset")
    end,
}

return suite
