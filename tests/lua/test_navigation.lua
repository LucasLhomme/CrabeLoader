-- Navigation, NavMesh & patrols -- src/api/35_navigation.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Game navigation and patrols", cases = {} }

suite.cases[#suite.cases + 1] = {
    "navmesh wrappers forward arguments and return false/nil without native",
    function(state)
        state._G = state
        assertFalse(state.Game.HasNavMesh(1))
        assertEquals(state.Game.NavMeshFindNearestSafePos(1, 0, 0, 0), nil)
        assertFalse(state.Game.MoveToPoint(1, 1, 2, 3))

        local calls = {}
        state.Crabe._callNative = function(name, ...)
            calls[#calls + 1] = { name = name, args = { ... } }
            if name == "UseNavMesh_HasNavMesh" then
                return true, true
            elseif name == "UseNavMesh_FindNearestSafeNavMeshPos" then
                return true, 1, 10, 2, 30
            elseif name == "UseNavMesh_GetPointOnMesh" then
                return true, 1
            elseif name == "UseNavMesh_GetPointOnMesh_Y" then
                return true, 1, 11, 2, 31
            elseif name == "UseNavMesh_TestPointOnMesh" then
                return true, 1
            end
            return true
        end

        assertTrue(state.Game.HasNavMesh(42))
        local x, y, z = state.Game.NavMeshFindNearestSafePos(42, 1, 2, 3)
        assertEquals(x, 10)
        assertEquals(y, 2)
        assertEquals(z, 30)
        assertTrue(state.Game.NavMeshGetPointOnMesh(42, 1, 2, 3))
        local gx, gy, gz = state.Game.NavMeshGetPointOnMeshY(42, 1, 2, 3, 2)
        assertEquals(gx, 11)
        assertEquals(gy, 2)
        assertEquals(gz, 31)
        assertTrue(state.Game.NavMeshTestPointOnMesh(42, { x = 1, y = 2, z = 3 }))
        assertTrue(state.Game.NavMeshSetDestination(42, 5, 6, 7))
        assertFalse(state.Game.NavMeshClearDestination(42))
        assertFalse(state.Game.NavMeshClearDestination(42, 1))
        assertTrue(state.Game.NavMeshClearDestination(42, 0x100000))
        assertTrue(state.Game.NavMeshClearPath(42))
        assertTrue(state.Game.NavMeshClearPath(42, 1))
        assertFalse(state.Game.NavMeshClearPath(42, 5))
        assertFalse(state.Game.NavMeshClearPath(42, -2))
        assertTrue(state.Game.NavMeshCreateObstruction(42, 8, 9, 10, 2.5))
        assertTrue(#calls >= 9)
    end,
}

suite.cases[#suite.cases + 1] = {
    "MoveActorTo prefers NavMesh when available and falls back to MoveToPoint",
    function(state)
        state._G = state
        local calls = {}
        state.Crabe._callNative = function(name, ...)
            calls[#calls + 1] = { name = name, args = { ... } }
            if name == "UseNavMesh_HasNavMesh" then
                return true, true
            end
            return true
        end

        local ok, mode = state.Game.MoveActorTo(7, 10, 0, 20, { radius = 1.0, goalRange = 2.0 })
        assertTrue(ok)
        assertEquals(mode, "navmesh")
        assertEquals(calls[1].name, "UseNavMesh_HasNavMesh")

        local ok2, mode2 = state.Game.MoveActorTo(7, 10, 0, 20, { useNavMesh = false, speed = 3.5 })
        assertTrue(ok2)
        assertEquals(mode2, "moveToPoint")
        assertEquals(calls[#calls].name, "MoveToPoint")
        assertEquals(calls[#calls].args[4], 3.5)
    end,
}

suite.cases[#suite.cases + 1] = {
    "StartPatrol advances waypoints on arrival and stops cleanly",
    function(state)
        state._G = state
        local calls = {}
        state.Crabe._callNative = function(name, ...)
            calls[#calls + 1] = { name = name, args = { ... } }
            return true
        end
        local px, py, pz = 0, 0, 0
        state.Game.ActorPosition = function() return px, py, pz end

        local reached = {}
        local completed = false
        state.Game.StartPatrol(99, {
            { 10, 0, 0 },
            { 20, 0, 0 },
        }, {
            loop = false,
            arrivalRadius = 1.5,
            wait = 2.0,
            useNavMesh = false,
            onReach = function(_, idx) reached[#reached + 1] = idx end,
            onComplete = function() completed = true end,
        })

        state.Crabe.Navigation._update(0.0)
        assertEquals(calls[#calls].name, "MoveToPoint")
        assertEquals(calls[#calls].args[1], 10)

        px, py, pz = 10, 0, 0
        state.Crabe.Navigation._update(0.5)
        assertEquals(#reached, 1)
        assertEquals(reached[1], 1)

        state.Crabe.Navigation._update(2.6)
        state.Crabe.Navigation._update(2.7)
        assertEquals(calls[#calls].args[1], 20)

        px, py, pz = 20, 0, 0
        state.Crabe.Navigation._update(3.0)
        state.Crabe.Navigation._update(5.1)
        assertTrue(completed)
        assertEquals(#state.Game.ListPatrols(), 1)
        assertTrue(state.Game.StopPatrol(99))
        assertEquals(#state.Game.ListPatrols(), 0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "Nav inspector registers, draws patrol paths, and probes SafePos/MeshY",
    function(state)
        state._G = state
        local paths, lines, markers = 0, 0, {}
        local clickLabel = nil
        local inspector = nil

        state.Crabe.Debug = {
            RegisterInspector = function(id, provider)
                if id == "nav" then inspector = provider end
            end,
            DrawPath3D = function()
                paths = paths + 1
                return 1
            end,
            DrawLine = function()
                lines = lines + 1
                return true
            end,
            DrawMarker = function(_, _, _, label)
                markers[#markers + 1] = label
            end,
        }
        state.Crabe.ImGui = {
            Text = function() end,
            TextDisabled = function() end,
            Separator = function() end,
            SameLine = function() end,
            Button = function(label) return label == clickLabel end,
        }
        state.Crabe._callNative = function(name)
            if name == "UseNavMesh_HasNavMesh" then
                return true, true
            elseif name == "UseNavMesh_FindNearestSafeNavMeshPos" then
                return true, 1, 12, 3, 14
            elseif name == "UseNavMesh_GetPointOnMesh_Y" then
                return true, 1, 15, 2, 16
            end
            return true
        end
        state.Game.GetAvatarHandle = function() return 7 end
        state.Game.ActorPosition = function() return 0, 0, 0 end

        state.Game.StartPatrol(55, { { 5, 0, 0 }, { 10, 0, 0 } }, { useNavMesh = false })
        assertTrue(inspector ~= nil, "Nav inspector registered")

        clickLabel = "Test SafePos##nav"
        inspector.drawPanel()
        assertEquals(state.Crabe.Navigation._state.lastProbe.label, "SafePos")
        assertTrue(state.Crabe.Navigation._state.probeStatus:find("12.00, 3.00, 14.00", 1, true) ~= nil)

        clickLabel = "Test MeshY##nav"
        inspector.drawPanel()
        assertEquals(state.Crabe.Navigation._state.lastProbe.label, "MeshY")
        assertTrue(state.Crabe.Navigation._state.probeStatus:find("15.00, 2.00, 16.00", 1, true) ~= nil)

        inspector.drawOverlay()
        assertEquals(paths, 1, "draws patrol polyline")
        assertEquals(lines, 1, "draws line to current waypoint")
        assertEquals(markers[1], "MeshY")

        clickLabel = "Stop##nav_55"
        inspector.drawPanel()
        assertEquals(#state.Game.ListPatrols(), 0)
    end,
}

return suite
