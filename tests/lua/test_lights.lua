-- World lighting and sky blend API -- src/api/33_lights.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local function assertThrows(fn, msg)
    local ok = pcall(fn)
    assertFalse(ok, msg or "expected function to throw")
end

local suite = { name = "Game lights and sky blending", cases = {} }

suite.cases[#suite.cases + 1] = {
    "SetWorldPointLightIntensity validates arguments and calls native",
    function(state)
        local captured = {}
        state.Crabe._lightSetIntensity = function(name, intensity)
            captured[#captured + 1] = { name = name, intensity = intensity }
            return true
        end

        assertTrue(state.Game.SetWorldPointLightIntensity("StarkLamp_01", 5.5))
        assertEquals(#captured, 1)
        assertEquals(captured[1].name, "StarkLamp_01")
        assertEquals(captured[1].intensity, 5.5)

        assertThrows(function() state.Game.SetWorldPointLightIntensity("", 1.0) end)
        assertThrows(function() state.Game.SetWorldPointLightIntensity("Lamp", "loud") end)
    end,
}

suite.cases[#suite.cases + 1] = {
    "SetWorldLightColor and SetWorldLightFalloff forward flags properly",
    function(state)
        local colorCall, falloffCall
        state.Crabe._lightSetColor = function(name, r, g, b, isLinear)
            colorCall = { name = name, r = r, g = g, b = b, isLinear = isLinear }
            return true
        end
        state.Crabe._lightSetFalloffRadius = function(name, radius)
            falloffCall = { name = name, radius = radius }
            return true
        end

        assertTrue(state.Game.SetWorldLightColor("StreetLamp", 1.0, 0.8, 0.5))
        assertFalse(colorCall.isLinear, "defaults to sRGB")
        assertTrue(state.Game.SetWorldLightColor("StreetLamp", 0.5, 0.5, 0.5, true))
        assertTrue(colorCall.isLinear, "passes linear=true")

        assertTrue(state.Game.SetWorldLightFalloff("StreetLamp", 25.0))
        assertEquals(falloffCall.radius, 25.0)
        assertThrows(function() state.Game.SetWorldLightFalloff("StreetLamp", -1) end)
    end,
}

suite.cases[#suite.cases + 1] = {
    "GetWorldLightInfo returns structured table or nil",
    function(state)
        state.Crabe._lightGetInfo = function(name)
            if name == "Missing" then return nil end
            return 3.5, 1.0, 0.5, 0.25, 12.0, 0x0173CC4C
        end

        local info = state.Game.GetWorldLightInfo("PointA")
        assertEquals(info.intensity, 3.5)
        assertEquals(info.r, 1.0)
        assertEquals(info.g, 0.5)
        assertEquals(info.b, 0.25)
        assertEquals(info.falloff, 12.0)
        assertEquals(info.vtableRva, 0x0173CC4C)
        assertEquals(state.Game.GetWorldLightInfo("Missing"), nil)
    end,
}

suite.cases[#suite.cases + 1] = {
    "ApplyLightPreset applies numbers and tables and reports failures",
    function(state)
        local intensities, colors, falloffs = {}, {}, {}
        state.Crabe._lightSetIntensity = function(name, v)
            if name == "Broken" then return false end
            intensities[name] = v
            return true
        end
        state.Crabe._lightSetColor = function(name, r, g, b)
            colors[name] = { r, g, b }
            return true
        end
        state.Crabe._lightSetFalloffRadius = function(name, rad)
            falloffs[name] = rad
            return true
        end

        local applied, failed = state.Game.ApplyLightPreset({
            LampA = 0.0,
            LampB = { intensity = 4.0, color = { 0.2, 0.4, 0.9 }, falloff = 30.0 },
            Broken = 2.0,
        })

        assertEquals(applied, 2)
        assertEquals(#failed, 1)
        assertEquals(failed[1], "Broken")
        assertEquals(intensities.LampA, 0.0)
        assertEquals(intensities.LampB, 4.0)
        assertEquals(colors.LampB[3], 0.9)
        assertEquals(falloffs.LampB, 30.0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "SetWorldLightGroup* functions validate arguments and return changed count",
    function(state)
        local intensityCall, colorCall, falloffCall
        state.Crabe._lightSetGroupIntensity = function(pattern, intensity)
            intensityCall = { pattern = pattern, intensity = intensity }
            return 584
        end
        state.Crabe._lightSetGroupColor = function(pattern, r, g, b, isLinear)
            colorCall = { pattern = pattern, r = r, g = g, b = b, isLinear = isLinear }
            return 12
        end
        state.Crabe._lightSetGroupFalloffRadius = function(pattern, radius)
            falloffCall = { pattern = pattern, radius = radius }
            return 7
        end

        assertEquals(state.Game.SetWorldLightGroupIntensity("StreetLamp_*", 5.0), 584)
        assertEquals(intensityCall.pattern, "StreetLamp_*")
        assertEquals(intensityCall.intensity, 5.0)
        assertThrows(function() state.Game.SetWorldLightGroupIntensity("", 1.0) end)
        assertThrows(function() state.Game.SetWorldLightGroupIntensity("StreetLamp_*", "bright") end)

        assertEquals(state.Game.SetWorldLightGroupColor("Sign_*", 1.0, 0.5, 0.25), 12)
        assertFalse(colorCall.isLinear, "defaults to sRGB")
        assertEquals(state.Game.SetWorldLightGroupColor("Sign_*", 0.5, 0.5, 0.5, true), 12)
        assertTrue(colorCall.isLinear, "forwards linear flag")
        assertThrows(function() state.Game.SetWorldLightGroupColor("", 1, 1, 1) end)
        assertThrows(function() state.Game.SetWorldLightGroupColor("Sign_*", 1, "g", 1) end)

        assertEquals(state.Game.SetWorldLightGroupFalloff("StreetLamp_*", 18.0), 7)
        assertEquals(falloffCall.radius, 18.0)
        assertThrows(function() state.Game.SetWorldLightGroupFalloff("StreetLamp_*", -0.5) end)
    end,
}

suite.cases[#suite.cases + 1] = {
    "SetLightBehaviorLevel validates integer index and forwards to native",
    function(state)
        local captured = {}
        state.Crabe._lightSetBehaviorLevel = function(index, level)
            captured[#captured + 1] = { index = index, level = level }
            return index == 2
        end

        assertTrue(state.Game.SetLightBehaviorLevel(2, 100))
        assertFalse(state.Game.SetLightBehaviorLevel(99, 0))
        assertEquals(#captured, 2)
        assertEquals(captured[1].index, 2)
        assertEquals(captured[1].level, 100)

        assertThrows(function() state.Game.SetLightBehaviorLevel(-1, 50) end)
        assertThrows(function() state.Game.SetLightBehaviorLevel(1.5, 50) end)
        assertThrows(function() state.Game.SetLightBehaviorLevel("2", 50) end)
        assertThrows(function() state.Game.SetLightBehaviorLevel(2, "full") end)
    end,
}

suite.cases[#suite.cases + 1] = {
    "SetSkyBlend clamps weight and calls RealmManager blend natives",
    function(state)
        local calls = {}
        state.Crabe._skyGetRealmCrc = function(name)
            return name == "Night" and 12345 or nil
        end
        state.Crabe._skySetBlendAmount = function(crc, amount, clampMax)
            calls[#calls + 1] = { crc = crc, amount = amount, clampMax = clampMax }
            return true
        end

        assertTrue(state.Game.SetSkyBlend("Night", 1.8))
        assertEquals(calls[1].crc, 12345)
        assertEquals(calls[1].amount, 1.0, "clamps > 1 to 1")
        assertEquals(calls[1].clampMax, 1.0)

        assertTrue(state.Game.SetSkyBlend("Night", -0.5))
        assertEquals(calls[2].amount, 0.0, "clamps < 0 to 0")

        assertFalse(state.Game.SetSkyBlend("UnknownRealm", 0.5))
    end,
}

suite.cases[#suite.cases + 1] = {
    "BlendToSky interpolates over ticks and fires onComplete",
    function(state)
        local weights = {}
        local done = false
        local loadedSky = nil
        local clockNow = 0.0
        state.os = { clock = function() return clockNow end }
        state.Crabe._skyGetRealmCrc = function() return 999 end
        state.Crabe._skySetBlendAmount = function(_, amount)
            weights[#weights + 1] = amount
            return true
        end
        state.Crabe._loadSkyDome = function(name)
            loadedSky = name
            return true
        end

        assertTrue(state.Game.BlendToSky("Marvel_Night", 1.0, {
            from = 0.0,
            target = 1.0,
            swapAtEnd = true,
            onComplete = function(ok) done = ok end,
        }))

        clockNow = 0.5
        state.Game._runTicks(1)
        assertTrue(not done, "not finished at 0.5s")
        assertTrue(weights[#weights] > 0.4 and weights[#weights] < 0.6, "halfway weight")

        clockNow = 1.0
        state.Game._runTicks(1)
        assertTrue(done, "completed at 1.0s")
        assertEquals(weights[#weights], 1.0, "ended at target weight")
        assertEquals(loadedSky, "Marvel_Night", "swapped sky at end")
    end,
}

return suite
