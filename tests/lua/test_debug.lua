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

return suite
