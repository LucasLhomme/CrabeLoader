-- Particles, Combat/EnvInfo/Spline helpers & Event Director -- src/api/36_events_director.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Game particles, helpers, and world event director", cases = {} }

suite.cases[#suite.cases + 1] = {
    "particle, combat, envinfo, and spline helpers wrap natives safely",
    function(state)
        state._G = state
        local okBare = state.Game.SpawnParticle("fx_boom", 1, 2, 3)
        assertFalse(okBare)
        assertFalse(state.Game.AddGlobalEnemy(1))
        assertEquals(state.Game.GetSplineName(1), nil)

        local calls = {}
        state.Crabe._callNative = function(name, ...)
            calls[#calls + 1] = { name = name, args = { ... } }
            if name == "ParticleEffect_Create" then
                return true
            elseif name == "ParticleEmitter_Create" then
                return true, 501
            elseif name == "ParticleEffect_CreateFromActor" then
                return true, 502
            elseif name == "EnvInfo_FindClosestMatchingActor" then
                return true, 77
            elseif name == "EnvInfo_FindRandomActorInGroup" then
                return true, 88
            elseif name == "Spline_GetPointFromDistance" then
                return true, 3, 4, 5
            elseif name == "Spline_GetName" then
                return true, "HighwaySpline"
            end
            return true
        end

        local okEff, hEff = state.Game.SpawnParticle("fx_boom", 1, 2, 3)
        assertTrue(okEff)
        assertEquals(hEff, nil)
        local okP, hP = state.Game.SpawnParticleEmitter("fx_boom", 1, 2, 3)
        assertTrue(okP)
        assertEquals(hP, 501)
        assertTrue(state.Game.DestroyParticle(501))
        assertTrue(state.Game.AddGlobalEnemy(12, 2.0, 1))
        assertFalse(state.Game.AddGlobalEnemy(0))
        assertTrue(state.Game.RemoveGlobalEnemy(12))
        assertTrue(state.Game.SendMessageToTeam(12, "Alert", 0))
        assertFalse(state.Game.SendMessageToTeam(0, "Alert"))
        assertTrue(state.Game.AddActorToGroup(12, 0x100000, 5.0))
        assertFalse(state.Game.AddActorToGroup(12, 1))
        assertFalse(state.Game.AddActorToGroup(12, "bad_string_id"))
        assertEquals(state.Game.FindClosestMatchingActor(0x100000, 1, 2, 3, 12), 77)
        assertEquals(state.Game.FindClosestMatchingActor(1, 1, 2, 3), nil)
        assertEquals(state.Game.FindClosestMatchingActor("bad_string_id", 1, 2, 3), nil)
        assertEquals(state.Game.FindRandomActorInGroup(0x100000), 88)
        assertEquals(state.Game.FindRandomActorInGroup(1), nil)
        assertEquals(state.Game.FindRandomActorInGroup("bad_string_id"), nil)
        local sx, sy, sz = state.Game.GetSplinePoint(5, 12.5)
        assertEquals(sx, 3)
        assertEquals(sy, 4)
        assertEquals(sz, 5)
        assertEquals(state.Game.GetSplineName(5), "HighwaySpline")
        assertTrue(#calls >= 10)
    end,
}

suite.cases[#suite.cases + 1] = {
    "event director runs idle -> active -> completed -> cooldown -> idle lifecycle",
    function(state)
        state._G = state
        local calls = {}
        state.Crabe._callNative = function(name, ...)
            calls[#calls + 1] = { name = name, args = { ... } }
            if name == "ParticleEmitter_Create" then return true, 501 end
            return true
        end

        local px, py, pz = 100, 0, 100
        local nextHandle = 1000
        state.Game.GetAvatarHandle = function() return 1 end
        state.Game.ActorPosition = function() return px, py, pz end
        state.Game.CreateActor = function()
            nextHandle = nextHandle + 1
            return nextHandle
        end

        local now = 0
        state.os = { clock = function() return now end }

        local log = {}
        local ev = state.Game.RegisterWorldEvent({
            name = "bank_heist",
            pos = { 0, 0, 0 },
            triggerRadius = 15,
            cleanupDistance = 40,
            cooldown = 30,
            onStart = function(ctx)
                log[#log + 1] = "start"
                ctx.spawn("baddie_thug", 1, 0, 1)
                ctx.spawnParticle("fx_smoke")
            end,
            onComplete = function()
                log[#log + 1] = "complete"
            end,
            onCleanup = function(_, reason)
                log[#log + 1] = "cleanup:" .. tostring(reason)
            end,
        })

        assertTrue(state.Crabe.Debug._state.inspectors["events"] ~= nil)

        state.Crabe.EventsDirector._update(0)
        assertEquals(ev.state, "idle")

        px, py, pz = 5, 0, 0
        now = 1
        state.Crabe.EventsDirector._update(1)
        assertEquals(ev.state, "active")
        assertEquals(#ev.spawned, 1)
        assertEquals(#ev.emitters, 1)
        assertEquals(log[1], "start")

        assertTrue(state.Game.CompleteWorldEvent("bank_heist"))
        assertEquals(ev.state, "completed")
        assertEquals(log[2], "complete")
        assertEquals(#ev.emitters, 0)

        now = 10
        state.Crabe.EventsDirector._update(10)
        assertEquals(ev.state, "completed")

        px, py, pz = 60, 0, 0
        now = 35
        state.Crabe.EventsDirector._update(35)
        assertEquals(ev.state, "idle")
        assertEquals(log[3], "cleanup:cooldown")
        assertEquals(#ev.spawned, 0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "event director cleans up active event when player leaves cleanupDistance",
    function(state)
        state._G = state
        state.Crabe._callNative = function() return true end
        local px, py, pz = 0, 0, 0
        state.Game.GetAvatarHandle = function() return 1 end
        state.Game.ActorPosition = function() return px, py, pz end

        local reasonSeen = nil
        local ev = state.Game.RegisterWorldEvent({
            name = "rooftop_ambush",
            pos = { 0, 0, 0 },
            triggerRadius = 10,
            cleanupDistance = 25,
            onCleanup = function(_, reason) reasonSeen = reason end,
        })

        state.Crabe.EventsDirector._update(0)
        assertEquals(ev.state, "active")

        px, py, pz = 50, 0, 0
        state.Crabe.EventsDirector._update(1)
        assertEquals(ev.state, "idle")
        assertEquals(reasonSeen, "distance")

        assertTrue(state.Game.UnregisterWorldEvent("rooftop_ambush"))
        assertEquals(#state.Game.ListWorldEvents(), 0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "event cleanup despawns spawned actors via Kill native",
    function(state)
        state._G = state
        local kills = {}
        local positions = {}
        local nextHandle = 3000

        state.Crabe._actorPosition = function(h)
            if h == 1 then return 0, 0, 0 end
            local p = positions[h]
            if not p then return nil end
            return p[1], p[2], p[3]
        end
        state.Crabe._callNative = function(name, ...)
            if name == "Kill" then
                kills[#kills + 1] = { ... }
            end
            return true
        end
        state.Game.GetAvatarHandle = function() return 1 end
        state.Game.CreateActor = function(_, x, y, z)
            nextHandle = nextHandle + 1
            positions[nextHandle] = { x, y, z }
            return nextHandle
        end

        state.Game.RegisterWorldEvent({
            name = "ambush_kill",
            pos = { 0, 0, 0 },
            triggerRadius = 10,
            onStart = function(ctx)
                ctx.spawn("enemy_a", 1, 0, 0)
                ctx.spawn("enemy_b", -1, 0, 0)
            end,
        })

        assertTrue(state.Game.StartWorldEvent("ambush_kill"))
        assertTrue(state.Game.ResetWorldEvent("ambush_kill"))
        assertEquals(#kills, 2, "both spawned actors were killed on cleanup")
        assertEquals(kills[1][1], 3001)
        assertEquals(kills[1][2], 15)
        assertEquals(kills[2][1], 3002)
        assertEquals(kills[2][2], 15)
    end,
}

suite.cases[#suite.cases + 1] = {
    "events inspector draws cleanupDistance sphere, spawned link lines, and supports Del",
    function(state)
        state._G = state
        local spheres, lines, markers = {}, {}, {}
        local clickLabel = nil
        local inspector = nil

        state.Crabe.Debug = {
            RegisterInspector = function(id, provider)
                if id == "events" then inspector = provider end
            end,
            DrawSphereWireframe = function(_, _, _, r, col)
                spheres[#spheres + 1] = { r = r, col = col }
            end,
            DrawLine = function(_, _, _, x2, _, z2, col)
                lines[#lines + 1] = { x2 = x2, z2 = z2, col = col }
                return true
            end,
            DrawMarker = function(_, _, _, label)
                markers[#markers + 1] = label
            end,
        }
        state.Crabe.ImGui = {
            Text = function() end,
            SameLine = function() end,
            Button = function(label) return label == clickLabel end,
        }
        state.Game.GetAvatarHandle = function() return 1 end
        state.Game.ActorPosition = function(h)
            if h == 4001 then return 8, 1, 9 end
            return 0, 0, 0
        end
        state.Game.CreateActor = function() return 4001 end
        state.Crabe._callNative = function() return true end

        state.Game.RegisterWorldEvent({
            name = "Mugging",
            pos = { 0, 0, 0 },
            triggerRadius = 10,
            cleanupDistance = 35,
            onStart = function(ctx) ctx.spawn("thug", 8, 1, 9) end,
        })
        assertTrue(inspector ~= nil, "events inspector registered")
        assertTrue(state.Game.StartWorldEvent("Mugging"))

        inspector.drawOverlay()
        assertEquals(#spheres, 2, "draws inner trigger and outer cleanup spheres")
        assertEquals(spheres[1].r, 10)
        assertEquals(spheres[2].r, 35)
        assertEquals(#lines, 1, "draws link line to spawned actor")
        assertEquals(lines[1].x2, 8)
        assertEquals(markers[1], "Mugging#1")

        clickLabel = "Del##ev_Mugging"
        inspector.drawPanel()
        assertEquals(#state.Game.ListWorldEvents(), 0, "Del unregisters world event")
    end,
}

return suite
