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

return suite
