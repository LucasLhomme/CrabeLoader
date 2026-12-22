-- Zone triggers and transitions -- src/api/34_zones.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Game zone triggers and transitions", cases = {} }

suite.cases[#suite.cases + 1] = {
    "sphere trigger fires onEnter once when entering and onExit when leaving",
    function(state)
        local px, py, pz = 100, 0, 0
        local events = {}
        state.Game.GetAvatarHandle = function() return 7 end
        state.Game.ActorPosition = function() return px, py, pz end

        state.Game.AddZoneTrigger({
            name = "AvengersDoor",
            pos = { 0, 0, 0 },
            radius = 5.0,
            onEnter = function(tr) events[#events + 1] = "enter:" .. tr.name end,
            onExit = function(tr) events[#events + 1] = "exit:" .. tr.name end,
        })

        state.Game._runTicks(1)
        assertEquals(#events, 0, "outside initially")

        px = 2
        state.Game._runTicks(2)
        assertEquals(#events, 1, "fires enter only once while inside")
        assertEquals(events[1], "enter:AvengersDoor")

        px = 10
        state.Game._runTicks(1)
        assertEquals(#events, 2, "fires exit on leaving")
        assertEquals(events[2], "exit:AvengersDoor")
    end,
}

suite.cases[#suite.cases + 1] = {
    "box trigger detects AABB membership and supports once flag",
    function(state)
        local px, py, pz = 10, 0, 0
        local enters = 0
        state.Game.GetAvatarHandle = function() return 1 end
        state.Game.ActorPosition = function() return px, py, pz end

        state.Game.AddZoneTrigger({
            name = "Hallway",
            pos = { x = 0, y = 0, z = 0 },
            box = { hx = 3, hy = 2, hz = 4 },
            once = true,
            onEnter = function() enters = enters + 1 end,
        })

        px, py, pz = 2.5, 1.5, 3.5
        state.Game._runTicks(1)
        assertEquals(enters, 1, "inside box triggers")

        px = 10
        state.Game._runTicks(1)
        px = 0
        state.Game._runTicks(1)
        assertEquals(enters, 1, "once prevents second activation")
    end,
}

suite.cases[#suite.cases + 1] = {
    "TeleportWithFade fades out, teleports with sky/lights, then fades back in",
    function(state)
        local placed, loadedSky, appliedPreset
        local rects = 0
        local done = false
        state.Game.GetAvatarHandle = function() return 9 end
        state.Game.ActorPosition = function() return 0, 0, 0 end
        state.Game.PlaceActor = function(_, x, y, z)
            placed = { x = x, y = y, z = z }
            return true
        end
        state.Crabe._loadSkyDome = function(r) loadedSky = r return true end
        state.Crabe._lightSetIntensity = function(name, v)
            appliedPreset = { name = name, v = v }
            return true
        end
        state.Crabe.ImGui = {
            GetDisplaySize = function() return 1280, 720 end,
            DrawRect = function() rects = rects + 1 end,
        }

        state.Game.TeleportWithFade({ 50, 10, -20 }, {
            fade = 1.0,
            sky = "Interior_Dark",
            lights = { LabLight = 8.0 },
            onComplete = function() done = true end,
        })

        state.Crabe.Zones._update(0.25)
        state.Crabe.Zones.DrawFade()
        assertTrue(rects > 0, "draws fade rect during fade-out")
        assertEquals(placed, nil, "not teleported before midpoint")

        state.Crabe.Zones._update(0.3)
        assertEquals(placed.x, 50, "teleported at midpoint")
        assertEquals(loadedSky, "Interior_Dark", "switched sky")
        assertEquals(appliedPreset.name, "LabLight", "applied light preset")

        state.Crabe.Zones._update(0.6)
        assertTrue(done, "fade-in completed")
    end,
}

suite.cases[#suite.cases + 1] = {
    "cross-scene level trigger persists pending spawn and applies it after reload",
    function(state)
        state._G = state
        local storage = {}
        state.Crabe.Storage = {
            save = function(k, v) storage[k] = v end,
            load = function(k) return storage[k] end,
        }
        local loadedLevel, placed
        state.Game.GetAvatarHandle = function() return 3 end
        state.Game.ActorPosition = function() return 0, 0, 0 end
        state.Game.LoadLevel = function(lvl) loadedLevel = lvl end
        state.Game.PlaceActor = function(_, x, y, z)
            placed = { x = x, y = y, z = z }
            return true
        end
        state.UI_CurrentWorldName = function() return "Interior_StarkTower" end

        state.Game.AddZoneTrigger({
            name = "EnterTower",
            pos = { 0, 0, 0 },
            radius = 2.0,
            onEnter = {
                level = "Interior_StarkTower",
                teleport = { 12, 3, 45 },
            },
        })

        state.Game._runTicks(1)
        assertEquals(loadedLevel, "Interior_StarkTower")
        assertEquals(storage.crabe_zones_pending_spawn.x, 12)

        -- Next tick after load applies pending spawn and clears it.
        state.Game._runTicks(1)
        assertEquals(placed.x, 12)
        assertEquals(placed.z, 45)
        assertEquals(storage.crabe_zones_pending_spawn, nil)
    end,
}

suite.cases[#suite.cases + 1] = {
    "zones inspector draws TP link line and supports Add Here, Edit, Lua export, and Del",
    function(state)
        local lines, markers, written = {}, {}, {}
        local clickLabel = nil
        local inspector = nil
        local sliderOverrides = {}

        state.Game.GetAvatarHandle = function() return 5 end
        state.Game.ActorPosition = function() return 10, 2, 30 end
        state.Crabe.write = function(s) written[#written + 1] = s end
        state.Crabe.Debug = {
            RegisterInspector = function(id, provider)
                if id == "zones" then inspector = provider end
            end,
            DrawBoxWireframe = function() end,
            DrawSphereWireframe = function() end,
            DrawLine = function(x1, y1, z1, x2, y2, z2, col)
                lines[#lines + 1] = { x1, y1, z1, x2, y2, z2, col }
                return true
            end,
            DrawMarker = function(_, _, _, label, col)
                markers[#markers + 1] = { label = label, col = col }
            end,
        }
        state.Crabe.ImGui = {
            Text = function() end,
            TextDisabled = function() end,
            Separator = function() end,
            SameLine = function() end,
            Checkbox = function(_, v) return v end,
            Button = function(label) return label == clickLabel end,
            InputText = function(label, v)
                if label == "Zone Name" then return "HeroDoor", true end
                return v, false
            end,
            SliderFloat = function(label, v)
                if sliderOverrides[label] ~= nil then return sliderOverrides[label] end
                return v
            end,
        }

        state.Game.AddZoneTrigger({
            name = "PortalA",
            pos = { 1, 2, 3 },
            radius = 4.0,
            onEnter = { teleport = { 20, 5, 40 } },
        })
        assertTrue(inspector ~= nil, "zones inspector registered")

        inspector.drawOverlay()
        assertEquals(#lines, 1, "draws TP link line")
        assertEquals(lines[1][4], 20)
        assertEquals(lines[1][6], 40)
        assertEquals(markers[1].label, "TP -> PortalA")

        -- Add Here creates a box trigger at player pos and saves Lua snippet.
        clickLabel = "Add Here##zn_add"
        inspector.drawPanel()
        assertTrue(state.Crabe.Zones._state.triggers["HeroDoor"] ~= nil, "Add Here creates trigger")
        assertEquals(state.Crabe.Zones._state.triggers["HeroDoor"].pos.x, 10)
        assertTrue(state.Crabe.Zones._state.editor.lastExport:find("HeroDoor", 1, true) ~= nil)

        -- Edit opens resize sliders for PortalA.
        clickLabel = "Edit##zn_PortalA"
        inspector.drawPanel()
        assertEquals(state.Crabe.Zones._state.editor.selected, "PortalA")
        clickLabel = nil
        sliderOverrides["R##zn_PortalA"] = 12.5
        inspector.drawPanel()
        assertEquals(state.Crabe.Zones._state.triggers["PortalA"].radius, 12.5)

        -- Lua exports snippet via Crabe.write.
        sliderOverrides = {}
        clickLabel = "Lua##zn_PortalA"
        inspector.drawPanel()
        assertEquals(#written, 1)
        assertTrue(written[1]:find("Game.AddZoneTrigger", 1, true) ~= nil)
        assertTrue(written[1]:find("radius = 12.50", 1, true) ~= nil)

        -- Del removes trigger and clears selection.
        clickLabel = "Del##zn_PortalA"
        inspector.drawPanel()
        assertEquals(state.Crabe.Zones._state.triggers["PortalA"], nil)
        assertEquals(state.Crabe.Zones._state.editor.selected, nil)
    end,
}

return suite
