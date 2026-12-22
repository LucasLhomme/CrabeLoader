-- Vehicle natives & distance-streamed traffic lanes -- src/api/39_traffic.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Game vehicle natives and traffic lanes", cases = {} }

suite.cases[#suite.cases + 1] = {
    "vehicle and traffic Script VM wrappers handle absent and present natives",
    function(state)
        state._G = state
        assertFalse(state.Game.TrafficRecycleActor(0))
        assertFalse(state.Game.TrafficRecycleActor(10))
        assertEquals(state.Game.GetVehicleFromDriver(10), nil)
        assertEquals(state.Game.GetVehicleDriver(20), nil)
        assertEquals(state.Game.GetVehicleNumPassengers(20), 0)
        assertFalse(state.Game.IsVehicleDrifting(20))

        local calls = {}
        state.Crabe._callNative = function(name, ...)
            calls[#calls + 1] = { name = name, args = { ... } }
            if name == "GetVehicleFromDriver" then
                return true, 200
            elseif name == "BulletVehicle_GetDriver" then
                return true, 100
            elseif name == "Vehicle_GetFwdDirection" then
                return true, 0, 0, 1
            elseif name == "Vehicle_GetUpDirection" then
                return true, 0, 1, 0
            elseif name == "Vehicle_GetNumPassengers" then
                return true, 2
            elseif name == "Vehicle_IsDrifting" then
                return true, 1
            end
            return true
        end

        assertTrue(state.Game.TrafficRecycleActor(200))
        assertEquals(state.Game.GetVehicleFromDriver(100), 200)
        assertEquals(state.Game.GetVehicleDriver(200), 100)
        assertTrue(state.Game.SetVehicleEnabled(200, true))
        assertTrue(state.Game.VehicleForcePull(200, 3.5))
        local fx, fy, fz = state.Game.GetVehicleFwdDirection(200)
        assertEquals(fx, 0)
        assertEquals(fy, 0)
        assertEquals(fz, 1)
        local ux, uy, uz = state.Game.GetVehicleUpDirection(200)
        assertEquals(uy, 1)
        assertEquals(ux, 0)
        assertEquals(uz, 0)
        assertEquals(state.Game.GetVehicleNumPassengers(200), 2)
        assertTrue(state.Game.IsVehicleDrifting(200))
        assertTrue(state.Game.PlayVehicleMusic(200))
        assertTrue(state.Game.StopVehicleMusic(200))
        assertTrue(#calls >= 11)
    end,
}

suite.cases[#suite.cases + 1] = {
    "traffic lanes cap active vehicles, recycle on exit, reuse on re-entry, and clean up",
    function(state)
        state._G = state
        local nextHandle = 500
        local positions = {}
        local created, placed, recycledNative, killedNative = 0, 0, 0, 0

        state.Crabe._actorPosition = function(h)
            local p = positions[h]
            if not p then return nil end
            return p[1], p[2], p[3]
        end
        state.Game.CreateActor = function(_, x, y, z)
            nextHandle = nextHandle + 1
            created = created + 1
            positions[nextHandle] = { x, y, z }
            return nextHandle
        end
        state.Game.PlaceActor = function(h, x, y, z)
            placed = placed + 1
            positions[h] = { x, y, z }
            return true
        end
        state.Game.ActorPosition = function(h)
            local p = positions[h]
            if not p then return nil end
            return p[1], p[2], p[3]
        end
        state.Crabe._callNative = function(name, h, x, y, z)
            if name == "TrafficActor_Recycle" then
                recycledNative = recycledNative + 1
            elseif name == "Kill" then
                killedNative = killedNative + 1
            elseif name == "KinematicStatePlaceWithPositionAndOrientation" then
                placed = placed + 1
                positions[h] = { x, y, z }
            end
            return true
        end

        state.Game.SetTrafficMaxActive(2)
        state.Game.RegisterTrafficLane({
            name = "Broadway",
            model = "veh_taxi",
            lanes = {
                { { 0, 0, 0 }, { 40, 0, 0 } },
                { { 0, 0, 6 }, { 40, 0, 6 } },
            },
            count = 4,
            maxActive = 2,
            spawnRadius = 60,
            despawnRadius = 80,
            updatesPerTick = 4,
        })

        state.Crabe.Traffic._update(1.0, { 0, 0, 0 })
        local s1 = state.Game.GetTrafficStats()
        assertEquals(s1.lanes, 1)
        assertEquals(s1.virtual, 4)
        assertEquals(s1.active, 2)
        assertEquals(created, 2)

        -- Move far away -> active vehicles recycled into freeHandles.
        state.Crabe.Traffic._update(1.5, { 500, 0, 0 })
        local s2 = state.Game.GetTrafficStats()
        assertEquals(s2.active, 0)
        assertEquals(s2.recycled, 2)

        -- Return near lane -> reuses handles without new CreateActor calls.
        state.Crabe.Traffic._update(2.0, { 0, 0, 0 })
        local s3 = state.Game.GetTrafficStats()
        assertEquals(s3.active, 2)
        assertEquals(created, 2)
        assertTrue(placed >= 2, "reused handles placed via PlaceActor")

        assertTrue(state.Game.RemoveTrafficLane("Broadway"))
        assertFalse(state.Game.RemoveTrafficLane("Broadway"))
        assertEquals(recycledNative, 2, "RemoveTrafficLane attempts TrafficActor_Recycle")
        assertEquals(killedNative, 2, "RemoveTrafficLane also calls Kill so CreateActor vehicles despawn")
        assertEquals(state.Game.GetTrafficStats().lanes, 0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "traffic inspector draws lane splines, vehicle boxes, heading lines, [virt] markers, and panel controls",
    function(state)
        state._G = state
        local paths, boxes, lines = 0, 0, 0
        local markers = {}
        local clickLabel = nil
        local inspector = nil

        state.Crabe.Debug = {
            RegisterInspector = function(id, provider)
                if id == "traffic" then inspector = provider end
            end,
            DrawPath3D = function()
                paths = paths + 1
                return 1
            end,
            DrawBoxWireframe = function()
                boxes = boxes + 1
                return 12
            end,
            DrawLine = function()
                lines = lines + 1
                return true
            end,
            DrawMarker = function(_, _, _, label, col)
                markers[label] = col
            end,
        }
        state.Crabe.ImGui = {
            Text = function() end,
            TextDisabled = function() end,
            Separator = function() end,
            SameLine = function() end,
            Button = function(label) return label == clickLabel end,
            SliderFloat = function(_, v) return v end,
        }
        state.Game.CreateActor = function() return 601 end
        state.Game.ActorPosition = function(h)
            if h == 601 then return 0, 0, 0 end
            return 0, 0, 0
        end
        state.Crabe._callNative = function(name)
            if name == "Vehicle_GetFwdDirection" then return true, 1, 0, 0 end
            return true
        end

        local lane = state.Game.RegisterTrafficLane({
            name = "Ave5",
            model = "veh_taxi",
            waypoints = { { 0, 0, 0 }, { 20, 0, 0 } },
            count = 2,
            maxActive = 1,
            spawnRadius = 50,
            despawnRadius = 70,
            updatesPerTick = 2,
        })
        state.Crabe.Traffic._update(0.0, { 0, 0, 0 })
        assertTrue(inspector ~= nil, "traffic inspector registered")

        inspector.drawOverlay()
        assertEquals(paths, 1, "draws lane spline")
        assertEquals(boxes, 1, "draws 3D box for active vehicle")
        assertEquals(lines, 1, "draws heading arrow for active vehicle")
        assertEquals(markers["Ave5#2 [virt]"], 0xAA888888, "draws [virt] marker for inactive vehicle")

        clickLabel = "Pause##trf_tgl_Ave5"
        inspector.drawPanel()
        assertFalse(lane.enabled)

        clickLabel = "Recycle##trf_rec_Ave5"
        inspector.drawPanel()
        assertEquals(lane.activeCount, 0)
        assertEquals(state.Game.GetTrafficStats().recycled, 1)

        clickLabel = "Resume##trf_tgl_Ave5"
        inspector.drawPanel()
        assertTrue(lane.enabled)

        clickLabel = "Del##trf_Ave5"
        inspector.drawPanel()
        assertEquals(state.Game.GetTrafficStats().lanes, 0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "active vehicles steer with ActorSetRotationY and velocity/kinematic modes, advance waypoints, and stop on pause",
    function(state)
        state._G = state
        local positions = {}
        local lastRot, lastVel = nil, nil
        local zeroed = false
        local placed = {}

        state.Crabe._callNative = function(name, handle, a, b, c)
            if name == "ActorSetRotationY" then
                lastRot = { handle = handle, yaw = a }
            elseif name == "ActorSetVelocityWithoutGravityOverride" then
                lastVel = { handle = handle, vx = a, vy = b, vz = c }
                if a == 0 and b == 0 and c == 0 then zeroed = true end
            end
            return true
        end
        state.Game.CreateActor = function(_, x, y, z)
            positions[701] = { x, y, z }
            return 701
        end
        state.Game.ActorPosition = function(h)
            local p = positions[h]
            if not p then return nil end
            return p[1], p[2], p[3]
        end
        state.Game.PlaceActor = function(h, x, y, z)
            positions[h] = { x, y, z }
            placed[#placed + 1] = { x, y, z }
            return true
        end

        local lane = state.Game.RegisterTrafficLane({
            name = "DriveTest",
            model = "veh_taxi",
            waypoints = { { 0, 0, 0 }, { 20, 0, 0 } },
            count = 1,
            maxActive = 1,
            speed = 5.0,
            arrivalRadius = 2.0,
            driveMode = "velocity",
            spawnRadius = 50,
            despawnRadius = 70,
        })

        -- Velocity mode (opt-in): sets yaw (+X => pi/2) and linear velocity (+5, 0, 0).
        state.Crabe.Traffic._update(1.0, { 0, 0, 0 })
        assertTrue(lastRot ~= nil, "calls ActorSetRotationY")
        assertTrue(math.abs(lastRot.yaw - (math.pi / 2)) < 0.001, "yaw faces +X")
        assertTrue(lastVel ~= nil, "calls ActorSetVelocityWithoutGravityOverride")
        assertTrue(math.abs(lastVel.vx - 5.0) < 0.001 and math.abs(lastVel.vz) < 0.001, "velocity along +X")

        -- Reach waypoint #2 -> advances back to waypoint #1 (loop) and flips velocity to -X.
        positions[701] = { 19.5, 0, 0 }
        state.Crabe.Traffic._update(1.5, { 0, 0, 0 })
        assertEquals(lane.vehicles[1].wpIndex, 1, "advances to next waypoint on arrival")
        assertTrue(lastVel.vx < -4.9, "velocity reverses toward waypoint #1")

        -- Pause zeroes velocity.
        zeroed = false
        assertTrue(state.Game.SetTrafficLaneEnabled("DriveTest", false))
        assertTrue(zeroed, "pausing lane zeroes active vehicle velocity")

        -- Default kinematic mode: atomic KinematicStatePlaceWithPositionAndOrientation
        -- (falls back to PlaceActor then ActorSetRotationY when absent).
        local atomicCalls = {}
        state.Crabe._callNative = function(name, handle, x, y, z, qw, qx, qy, qz)
            if name == "KinematicStatePlaceWithPositionAndOrientation" then
                atomicCalls[#atomicCalls + 1] = { handle = handle, x = x, y = y, z = z, qw = qw, qx = qx, qy = qy, qz = qz }
                positions[handle] = { x, y, z }
                return true
            end
            return false
        end
        state.Game.RegisterTrafficLane({
            name = "AtomicTest",
            model = "veh_taxi",
            waypoints = { { 0, 0, 0 }, { 20, 0, 0 } },
            count = 1,
            maxActive = 1,
            speed = 4.0,
            arrivalRadius = 2.0,
            spawnRadius = 50,
            despawnRadius = 70,
        })
        state.Crabe.Traffic._update(2.0, { 0, 0, 0 })
        atomicCalls = {}
        state.Crabe.Traffic._update(2.5, { 0, 0, 0 })
        assertTrue(#atomicCalls >= 1, "kinematic mode calls KinematicStatePlaceWithPositionAndOrientation")
        assertTrue(positions[701][1] >= 1.9, "vehicle translated by speed * dt (4 * 0.5 = 2.0)")
        local last = atomicCalls[#atomicCalls]
        assertTrue(math.abs(last.qw - math.cos(-math.pi / 4)) < 0.001, "quaternion qw matches +X yaw")
        assertTrue(math.abs(last.qy - math.sin(-math.pi / 4)) < 0.001, "quaternion qy uses DI3 negated half-yaw")

        -- Fallback when KinematicStatePlaceWithPositionAndOrientation is unavailable: PlaceActor then ActorSetRotationY.
        local order = {}
        state.Crabe._callNative = function(name, handle, a)
            if name == "ActorSetRotationY" then
                order[#order + 1] = "rot"
                lastRot = { handle = handle, yaw = a }
                return true
            end
            return false
        end
        state.Game.PlaceActor = function(h, x, y, z)
            order[#order + 1] = "place"
            positions[h] = { x, y, z }
            placed[#placed + 1] = { x, y, z }
            return true
        end
        state.Game.RegisterTrafficLane({
            name = "KinTest",
            model = "veh_taxi",
            waypoints = { { 0, 0, 0 }, { 20, 0, 0 } },
            count = 1,
            maxActive = 1,
            speed = 4.0,
            arrivalRadius = 2.0,
            spawnRadius = 50,
            despawnRadius = 70,
        })
        placed = {}
        state.Crabe.Traffic._update(3.0, { 0, 0, 0 })
        order = {}
        state.Crabe.Traffic._update(3.5, { 0, 0, 0 })
        assertTrue(#placed >= 1, "fallback kinematic mode calls PlaceActor")
        assertEquals(order[1], "place", "PlaceActor runs before ActorSetRotationY")
        assertEquals(order[2], "rot", "ActorSetRotationY runs after PlaceActor")
    end,
}

suite.cases[#suite.cases + 1] = {
    "smooth corner fillets round 90-degree road turns without snapping heading",
    function(state)
        state._G = state
        local positions = {}
        local yaws = {}
        local placedPts = {}

        state.Crabe._callNative = function(name, handle, x, y, z, qw, _, qy)
            if name == "KinematicStatePlaceWithPositionAndOrientation" then
                positions[handle] = { x, y, z }
                placedPts[#placedPts + 1] = { x = x, y = y, z = z }
                -- Recover yaw from DI3 negated half-yaw quaternion (qy = sin(-yaw/2), qw = cos(-yaw/2)).
                local yaw = -2.0 * math.atan2(qy, qw)
                yaws[#yaws + 1] = yaw
                return true
            end
            return false
        end
        state.Game.CreateActor = function(_, x, y, z)
            positions[801] = { x, y, z }
            return 801
        end
        state.Game.ActorPosition = function(h)
            local p = positions[h]
            if not p then return nil end
            return p[1], p[2], p[3]
        end

        local lane = state.Game.RegisterTrafficLane({
            name = "CityBlock",
            model = "veh_taxi",
            waypoints = {
                { 0, 0, 0 },
                { 20, 0, 0 },
                { 20, 0, 20 },
                { 0, 0, 20 },
            },
            count = 1,
            maxActive = 1,
            speed = 8.0,
            cornerRadius = 5.0,
            cornerSegments = 6,
            spawnRadius = 100,
            despawnRadius = 120,
        })

        assertTrue(lane.smoothTurns, "smoothTurns enabled by default")
        local sr = lane.smoothRoutes[1]
        assertTrue(sr ~= nil and sr.closed, "closed loop built for 4-corner road")
        assertTrue(#sr.points > 4, "corners subdivided into smooth Bezier curve points")

        -- Walk the car completely around the first corner (t = 0 .. 4.0 s at 0.05 s steps).
        local t = 0.0
        for _ = 1, 80 do
            state.Crabe.Traffic._update(t, { 10, 0, 10 })
            t = t + 0.05
        end

        -- Verify no single tick jumped by more than ~20 degrees (no 90-degree snap).
        local maxDelta = 0
        for i = 2, #yaws do
            local d = yaws[i] - yaws[i - 1]
            while d > math.pi do d = d - math.pi * 2 end
            while d < -math.pi do d = d + math.pi * 2 end
            if math.abs(d) > maxDelta then maxDelta = math.abs(d) end
        end
        assertTrue(maxDelta < math.rad(20), "heading turned smoothly around 90-deg corner, maxDelta=" .. tostring(maxDelta))

        -- Verify we actually turned around the corner (z progressed well past 5m and yaw changed > 60 deg).
        local sawCorner = false
        for _, p in ipairs(placedPts) do
            if p.x > 14 and p.x < 19.8 and p.z > 0.5 and p.z < 6 then
                sawCorner = true
                break
            end
        end
        assertTrue(sawCorner, "vehicle followed inside Bezier arc through the corner")

        local totalTurn = math.abs(yaws[#yaws] - yaws[1])
        assertTrue(totalTurn > math.rad(60), "vehicle completed the 90-degree turn")
    end,
}

suite.cases[#suite.cases + 1] = {
    "actor messaging and mount/dismount wrappers enforce LIFO argument order and fallback lookup",
    function(state)
        state._G = state
        assertFalse(state.Game.SendMessageToActor("", 100, 0))
        assertFalse(state.Game.SendMessageToActor("Ping", 0, 0))
        assertFalse(state.Game.SendMessageToActorFromActor("MountDriverToVehicle", 200, 0, 0))
        assertFalse(state.Game.MountDriverToVehicle(0, 100))
        assertFalse(state.Game.MountDriverToVehicle(200, 0))
        assertFalse(state.Game.DismountDriverFromVehicle(0, 0))

        local calls = {}
        state.Crabe._callNative = function(name, ...)
            calls[#calls + 1] = { name = name, args = { ... } }
            if name == "BulletVehicle_GetDriver" then
                return true, 100
            end
            return true
        end

        assertTrue(state.Game.SendMessageToActor("Horn", 200, 7))
        assertEquals(calls[1].name, "SendMessageToActor")
        assertEquals(calls[1].args[1], "Horn")
        assertEquals(calls[1].args[2], 7)
        assertEquals(calls[1].args[3], 200)

        assertTrue(state.Game.MountDriverToVehicle(200, 100))
        assertEquals(calls[2].name, "SendMessageToActorFromActor")
        assertEquals(calls[2].args[1], "MountDriverToVehicle")
        assertEquals(calls[2].args[2], 0)
        assertEquals(calls[2].args[3], 200)
        assertEquals(calls[2].args[4], 100)

        -- Absent _actorDismount returns false cleanly.
        assertFalse(state.Game.DismountDriverFromVehicle(200, 100))

        local dismounted = {}
        state.Crabe._actorDismount = function(handle)
            dismounted[#dismounted + 1] = handle
            return true
        end

        -- Explicit driver handle.
        assertTrue(state.Game.DismountDriverFromVehicle(200, 100))
        assertEquals(dismounted[1], 100)

        -- Omitted driver handle falls back to Game.GetVehicleDriver(vehicleHandle).
        assertTrue(state.Game.DismountDriverFromVehicle(200))
        assertEquals(calls[3].name, "BulletVehicle_GetDriver")
        assertEquals(dismounted[2], 100)
    end,
}

return suite
