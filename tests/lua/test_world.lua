-- Game.LoadLevel -- src/api/14_world.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Game.LoadLevel", cases = {} }

suite.cases[#suite.cases + 1] = {
    "calls System_LockController with string '0' before UI_LaunchLevel",
    function(state)
        state._G = state
        local calls = {}
        state.System_LockController = function(index)
            calls[#calls + 1] = {
                name = "System_LockController",
                arg = index,
                argType = type(index),
            }
        end
        state.UI_LaunchLevel = function(levelName, mode, a, b, c)
            calls[#calls + 1] = {
                name = "UI_LaunchLevel",
                args = { levelName, mode, a, b, c },
            }
        end

        local ret = state.Game.LoadLevel("DOR_Reef", true)

        assertEquals(ret, "DOR_Reef", "returns level name")
        assertEquals(#calls, 2, "two native calls")
        assertEquals(calls[1].name, "System_LockController", "locks controller first")
        assertEquals(calls[1].arg, "0", "passes '0'")
        assertEquals(calls[1].argType, "string", "passes string '0', never integer 0")
        assertEquals(calls[2].name, "UI_LaunchLevel", "launches level second")
        assertEquals(calls[2].args[1], "DOR_Reef", "forwards level name")
        assertEquals(calls[2].args[2], "world", "forwards world mode")
    end,
}

suite.cases[#suite.cases + 1] = {
    "locks controller '0' when GetLockedControllerIndex returns -1",
    function(state)
        state._G = state
        local lockArgs = {}
        local launched = false
        state.GetLockedControllerIndex = function(playerId)
            assertEquals(playerId, 0, "queries player 0")
            return -1
        end
        state.System_LockController = function(index)
            lockArgs[#lockArgs + 1] = index
        end
        state.UI_LaunchLevel = function()
            launched = true
        end

        state.Game.LoadLevel("DOR_Reef", true)

        assertEquals(#lockArgs, 1, "locks controller once")
        assertEquals(lockArgs[1], "0", "passes string '0'")
        assertEquals(type(lockArgs[1]), "string", "controller index is a string")
        assertTrue(launched, "UI_LaunchLevel runs")
    end,
}

suite.cases[#suite.cases + 1] = {
    "skips System_LockController when player 0 already has a locked controller",
    function(state)
        state._G = state
        local lockCalled = false
        local launched = false
        state.GetLockedControllerIndex = function()
            return 0
        end
        state.System_LockController = function()
            lockCalled = true
        end
        state.UI_LaunchLevel = function()
            launched = true
        end

        state.Game.LoadLevel("DOR_Reef", true)

        assertFalse(lockCalled, "does not re-lock an already locked controller")
        assertTrue(launched, "UI_LaunchLevel runs")
    end,
}

suite.cases[#suite.cases + 1] = {
    "falls back to locking controller '0' if GetLockedControllerIndex errors",
    function(state)
        state._G = state
        local lockArg = nil
        local launched = false
        state.GetLockedControllerIndex = function()
            error("boom")
        end
        state.System_LockController = function(index)
            lockArg = index
        end
        state.UI_LaunchLevel = function()
            launched = true
        end

        state.Game.LoadLevel("DOR_Reef", true)

        assertEquals(lockArg, "0", "locks controller '0' after guard error")
        assertTrue(launched, "UI_LaunchLevel runs")
    end,
}

suite.cases[#suite.cases + 1] = {
    "missing System_LockController does not crash Game.LoadLevel",
    function(state)
        state._G = state
        local launchedLevel = nil
        state.System_LockController = nil
        state.UI_LaunchLevel = function(levelName)
            launchedLevel = levelName
        end

        local ret = state.Game.LoadLevel("DOR_Reef", true)

        assertEquals(ret, "DOR_Reef", "returns level name")
        assertEquals(launchedLevel, "DOR_Reef", "UI_LaunchLevel still runs")
    end,
}

suite.cases[#suite.cases + 1] = {
    "error inside System_LockController is caught and UI_LaunchLevel still runs",
    function(state)
        state._G = state
        local lockAttempted = false
        local launchedLevel = nil
        state.System_LockController = function()
            lockAttempted = true
            error("lock failed")
        end
        state.UI_LaunchLevel = function(levelName)
            launchedLevel = levelName
        end

        local ret = state.Game.LoadLevel("DOR_Reef", true)

        assertTrue(lockAttempted, "attempted System_LockController")
        assertEquals(ret, "DOR_Reef", "returns level name")
        assertEquals(launchedLevel, "DOR_Reef", "UI_LaunchLevel still runs")
    end,
}

suite.cases[#suite.cases + 1] = {
    "does not lock controller when transition is refused",
    function(state)
        state._G = state
        local lockCalled = false
        local launchCalled = false
        state.UI_CanTransitionToLevel = function()
            return false
        end
        state.System_LockController = function()
            lockCalled = true
        end
        state.UI_LaunchLevel = function()
            launchCalled = true
        end

        local ok = pcall(state.Game.LoadLevel, "DOR_Reef", false)

        assertFalse(ok, "refused transition raises")
        assertFalse(lockCalled, "must not lock controller on refused transition")
        assertFalse(launchCalled, "must not launch level on refused transition")
    end,
}

return suite
