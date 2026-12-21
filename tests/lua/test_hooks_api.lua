-- Crabe.Hooks.wrapGlobal -- src/api/24_memory.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Crabe.Hooks.wrapGlobal", cases = {} }

suite.cases[#suite.cases + 1] = {
    "refuses to overwrite Crabe or any Crabe.* global",
    function(state)
        local okRoot = pcall(state.Crabe.Hooks.wrapGlobal, "Crabe", function(orig, ...) return orig(...) end)
        local okSub = pcall(state.Crabe.Hooks.wrapGlobal, "Crabe.write", function(orig, ...) return orig(...) end)
        local okDeep = pcall(state.Crabe.Hooks.wrapGlobal, "Crabe.Events.emit", function(orig, ...) return orig(...) end)
        assertFalse(okRoot, "Crabe refused")
        assertFalse(okSub, "Crabe.write refused")
        assertFalse(okDeep, "Crabe.Events.emit refused")
    end,
}

suite.cases[#suite.cases + 1] = {
    "wraps a global and dotted path, chains wrappers, and restores on unwrap",
    function(state)
        state._G = state
        state.TestGlobalFn = function(x) return x + 1 end
        state.TestTbl = { sub = function(x) return x * 2 end }

        local u1 = state.Crabe.Hooks.wrapGlobal("TestGlobalFn", function(orig, x)
            return orig(x) + 10
        end)
        local u2 = state.Crabe.Hooks.wrapGlobal("TestGlobalFn", function(orig, x)
            return orig(x) * 3
        end)
        assertEquals(state.TestGlobalFn(2), 39, "chained wrappers ((2+1)+10)*3")
        assertTrue(u1(), "unwrap first wrapper")
        assertEquals(state.TestGlobalFn(2), 9, "remaining wrapper (2+1)*3")
        assertTrue(u2(), "unwrap second wrapper")
        assertEquals(state.TestGlobalFn(2), 3, "original restored")

        local u3 = state.Crabe.Hooks.wrapGlobal("TestTbl.sub", function(orig, x)
            return orig(x) + 5
        end)
        assertEquals(state.TestTbl.sub(4), 13, "dotted path wrapped")
        u3()
        assertEquals(state.TestTbl.sub(4), 8, "dotted path restored")
    end,
}

suite.cases[#suite.cases + 1] = {
    "restores wrapped globals automatically on mod reload",
    function(state)
        state._G = state
        state.ReloadTarget = function() return "orig" end
        state.Crabe.Registry.setCurrentOwner("mod.wrapper")
        state.Crabe.Hooks.wrapGlobal("ReloadTarget", function(orig)
            return orig() .. "+wrapped"
        end)
        state.Crabe.Registry.setCurrentOwner(nil)

        assertEquals(state.ReloadTarget(), "orig+wrapped", "wrapper active")
        state.Crabe.Registry.revokeAllMods()
        assertEquals(state.ReloadTarget(), "orig", "restored on reload")
    end,
}

return suite
