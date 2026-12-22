-- Distance-streamed crowd & pedestrian pool -- src/api/38_crowd.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Game crowd streaming pool", cases = {} }

suite.cases[#suite.cases + 1] = {
    "caps active actors, recycles handles on exit, and reuses them on re-entry",
    function(state)
        state._G = state
        local nextHandle = 100
        local positions = {}
        local created, placed = 0, 0

        state.Crabe._actorPosition = function(h)
            local p = positions[h]
            if not p then return nil end
            return p[1], p[2], p[3]
        end
        state.Crabe._actorCreate = function(_, x, y, z)
            nextHandle = nextHandle + 1
            created = created + 1
            positions[nextHandle] = { x, y, z }
            return nextHandle
        end
        state.Crabe._actorPlace = function(h, x, y, z)
            placed = placed + 1
            positions[h] = { x, y, z }
            return true
        end
        state.Crabe._callNative = function() return true end

        state.Game.SetCrowdMaxActive(3)
        state.Game.RegisterCrowdGroup({
            name = "Downtown",
            model = "DNAFile=characters/avg_ultronbotmba_npc.dnax",
            routes = {
                { { 0, 0, 0 }, { 10, 0, 0 } },
                { { 2, 0, 0 }, { 12, 0, 0 } },
            },
            count = 10,
            maxActive = 3,
            spawnRadius = 30,
            despawnRadius = 50,
            updatesPerTick = 10,
        })

        state.Crabe.Crowd._update(1.0, { 0, 0, 0 })
        local s1 = state.Game.GetCrowdStats()
        assertEquals(s1.virtual, 10)
        assertEquals(s1.active, 3)
        assertEquals(created, 3)

        -- Move far away -> all 3 active actors are recycled into freeHandles.
        state.Crabe.Crowd._update(1.5, { 500, 0, 0 })
        local s2 = state.Game.GetCrowdStats()
        assertEquals(s2.active, 0)
        assertEquals(s2.recycled, 3)

        -- Return near street -> reuses all 3 handles via PlaceActor (0 new CreateActor calls).
        state.Crabe.Crowd._update(2.0, { 0, 0, 0 })
        local s3 = state.Game.GetCrowdStats()
        assertEquals(s3.active, 3)
        assertEquals(created, 3)
        assertEquals(placed, 3)

        assertTrue(state.Game.RemoveCrowdGroup("Downtown"))
        assertFalse(state.Game.RemoveCrowdGroup("Downtown"))
        assertEquals(state.Game.GetCrowdStats().groups, 0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "time-slices updates and recovers cleanly from despawned handles",
    function(state)
        state._G = state
        local nextHandle = 200
        local positions = {}
        local moveCalls = 0

        state.Crabe._actorPosition = function(h)
            local p = positions[h]
            if not p then return nil end
            return p[1], p[2], p[3]
        end
        state.Crabe._actorCreate = function(_, x, y, z)
            nextHandle = nextHandle + 1
            positions[nextHandle] = { x, y, z }
            return nextHandle
        end
        state.Crabe._callNative = function(name)
            if name == "LocomotionMoveToPoint" or name == "MoveToPoint" then
                moveCalls = moveCalls + 1
            end
            return true
        end

        state.Game.RegisterCrowdGroup({
            name = "SliceTest",
            model = "DNAFile=characters/avg_ultronbotmba_npc.dnax",
            waypoints = { { 0, 0, 0 }, { 20, 0, 0 } },
            count = 6,
            maxActive = 6,
            updatesPerTick = 2,
        })

        state.Crabe.Crowd._update(0.0, { 0, 0, 0 })
        assertEquals(state.Game.GetCrowdStats().active, 2)
        assertEquals(moveCalls, 2)

        -- Simulate engine despawning the first actor handle; guard prevents MoveToPoint crash.
        positions[201] = nil
        assertFalse(state.Game.MoveToPoint(201, 5, 0, 0, 2.0))

        state.Crabe.Crowd._update(0.5, { 0, 0, 0 })
        -- 201 is not in cursor yet; tick again to walk full ring safely.
        state.Crabe.Crowd._update(1.0, { 0, 0, 0 })
        state.Crabe.Crowd._update(1.5, { 0, 0, 0 })
        local stats = state.Game.GetCrowdStats()
        assertEquals(stats.active, 5)
    end,
}

suite.cases[#suite.cases + 1] = {
    "RemoveCrowdGroup kills both active and pooled handles and acquireHandle skips dead ones",
    function(state)
        state._G = state
        local nextHandle = 400
        local positions = {}
        local kills = {}

        state.Crabe._actorPosition = function(h)
            local p = positions[h]
            if not p then return nil end
            return p[1], p[2], p[3]
        end
        state.Crabe._actorCreate = function(_, x, y, z)
            nextHandle = nextHandle + 1
            positions[nextHandle] = { x, y, z }
            return nextHandle
        end
        state.Crabe._actorPlace = function(h, x, y, z)
            positions[h] = { x, y, z }
            return true
        end
        state.Crabe._callNative = function(name, ...)
            if name == "Kill" then
                kills[#kills + 1] = { ... }
            end
            return true
        end

        state.Game.RegisterCrowdGroup({
            name = "PoolCleanup",
            model = "civilian_m",
            waypoints = { { 0, 0, 0 }, { 10, 0, 0 } },
            count = 2,
            maxActive = 2,
            spawnRadius = 30,
            despawnRadius = 50,
            updatesPerTick = 2,
        })

        state.Crabe.Crowd._update(0.0, { 0, 0, 0 })
        assertEquals(state.Game.GetCrowdStats().active, 2)

        -- Move away so both handles enter freeHandles pool.
        state.Crabe.Crowd._update(0.5, { 500, 0, 0 })
        assertEquals(state.Game.GetCrowdStats().active, 0)

        -- Kill one pooled handle externally; re-entry should skip it and spawn a replacement.
        positions[402] = nil
        state.Crabe.Crowd._update(1.0, { 0, 0, 0 })
        assertEquals(state.Game.GetCrowdStats().active, 2)
        assertEquals(nextHandle, 403, "skipped dead pooled handle 402 and created 403")

        -- Remove group -> active handles 401 and 403 are killed with damageType=15.
        assertTrue(state.Game.RemoveCrowdGroup("PoolCleanup"))
        assertEquals(#kills, 2)
        local killedIds = {}
        for _, k in ipairs(kills) do
            assertEquals(k[2], 15)
            killedIds[k[1]] = true
        end
        assertTrue(killedIds[401] == true)
        assertTrue(killedIds[403] == true)
    end,
}

suite.cases[#suite.cases + 1] = {
    "crowd debug overlay tags inactive virtual agents with [virt]",
    function(state)
        state._G = state
        local markers = {}
        local inspector = nil

        state.Crabe.Debug = {
            RegisterInspector = function(id, provider)
                if id == "crowd" then inspector = provider end
            end,
            DrawMarker = function(_, _, _, label, col)
                markers[label] = col
            end,
        }
        state.Crabe._actorPosition = function() return 0, 0, 0 end
        state.Crabe._actorCreate = function() return 701 end
        state.Crabe._callNative = function() return true end

        state.Game.RegisterCrowdGroup({
            name = "Plaza",
            model = "civilian_m",
            waypoints = { { 0, 0, 0 }, { 10, 0, 0 } },
            count = 2,
            maxActive = 1,
            spawnRadius = 30,
            despawnRadius = 50,
            updatesPerTick = 2,
        })
        state.Crabe.Crowd._update(0.0, { 0, 0, 0 })
        assertTrue(inspector ~= nil, "crowd inspector registered")
        inspector.drawOverlay()

        assertEquals(markers["Plaza#1"], 0xFF44FF88, "active agent has no [virt] suffix and green color")
        assertEquals(markers["Plaza#2 [virt]"], 0xAA888888, "inactive agent has [virt] suffix and grey color")
    end,
}

suite.cases[#suite.cases + 1] = {
    "crowd inspector draws routes, target lines, and supports Pause/Resume and Recycle",
    function(state)
        state._G = state
        local paths, lines = 0, 0
        local clickLabel = nil
        local inspector = nil

        state.Crabe.Debug = {
            RegisterInspector = function(id, provider)
                if id == "crowd" then inspector = provider end
            end,
            DrawPath3D = function()
                paths = paths + 1
                return 1
            end,
            DrawLine = function()
                lines = lines + 1
                return true
            end,
            DrawMarker = function() end,
        }
        state.Crabe.ImGui = {
            Text = function() end,
            SameLine = function() end,
            Button = function(label) return label == clickLabel end,
            SliderFloat = function(_, v) return v end,
        }
        state.Crabe._actorPosition = function() return 0, 0, 0 end
        state.Crabe._actorCreate = function() return 801 end
        state.Crabe._callNative = function() return true end

        local g = state.Game.RegisterCrowdGroup({
            name = "Market",
            model = "civilian_m",
            waypoints = { { 0, 0, 0 }, { 12, 0, 0 } },
            count = 2,
            maxActive = 1,
            spawnRadius = 30,
            despawnRadius = 50,
            updatesPerTick = 2,
        })
        state.Crabe.Crowd._update(0.0, { 0, 0, 0 })
        inspector.drawOverlay()
        assertEquals(paths, 1, "draws crowd route polyline")
        assertEquals(lines, 1, "draws line from active agent to target waypoint")

        clickLabel = "Pause##crowd_tgl_Market"
        inspector.drawPanel()
        assertFalse(g.enabled, "Pause disables crowd group")

        clickLabel = "Recycle##crowd_rec_Market"
        inspector.drawPanel()
        assertEquals(g.activeCount, 0, "Recycle releases active handles")
        assertEquals(state.Game.GetCrowdStats().recycled, 1)

        clickLabel = "Resume##crowd_tgl_Market"
        inspector.drawPanel()
        assertTrue(g.enabled, "Resume re-enables crowd group")
    end,
}

return suite
