-- Crabe.Plugins -- src/api/32_plugins.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Crabe.Plugins", cases = {} }

local REPORT = "A.asi\tgame folder\tloaded\tat 0x10000000\n"
    .. "scripts/old.asi\tscripts\tskipped\tlisted in [plugins].skip in crabe.toml\n"
    .. "mods/beta/x64.asi\tmod com.test.beta\tfailed\tnot built for 32-bit Windows (a 64-bit build?)\n"
    .. "plugins/shared.asi\tplugins\talready_loaded\t\n"

suite.cases[#suite.cases + 1] = {
    "list is empty on a loader without the native",
    function(state)
        state.Crabe._asiReport = nil
        assertEquals(#state.Crabe.Plugins.list(), 0, "no native, no plugin")
        assertFalse(state.Crabe.Plugins.isLoaded("A.asi"), "nothing is loaded")
    end,
}

suite.cases[#suite.cases + 1] = {
    "list parses one row per plugin, in load order, empty detail included",
    function(state)
        state.Crabe._asiReport = function() return REPORT end
        local plugins = state.Crabe.Plugins.list()
        assertEquals(#plugins, 4, "four plugins")
        assertEquals(plugins[1].file, "A.asi", "file")
        assertEquals(plugins[1].source, "game folder", "source with a space")
        assertEquals(plugins[1].status, "loaded", "status")
        assertEquals(plugins[1].detail, "at 0x10000000", "detail")
        assertEquals(plugins[2].detail, "listed in [plugins].skip in crabe.toml", "skip reason")
        assertEquals(plugins[3].source, "mod com.test.beta", "mod source")
        assertEquals(plugins[4].status, "already_loaded", "already loaded")
        assertEquals(plugins[4].detail, "", "empty detail")
    end,
}

suite.cases[#suite.cases + 1] = {
    "isLoaded matches the file name in any folder and any case, loaded plugins only",
    function(state)
        state.Crabe._asiReport = function() return REPORT end
        assertTrue(state.Crabe.Plugins.isLoaded("a.ASI"), "loaded, other case")
        assertTrue(state.Crabe.Plugins.isLoaded("shared.asi"), "already loaded by another loader counts")
        assertFalse(state.Crabe.Plugins.isLoaded("old.asi"), "skipped is not loaded")
        assertFalse(state.Crabe.Plugins.isLoaded("x64.asi"), "failed is not loaded")
        assertFalse(state.Crabe.Plugins.isLoaded(""), "empty name")
        assertFalse(state.Crabe.Plugins.isLoaded(nil), "no name")
    end,
}

suite.cases[#suite.cases + 1] = {
    "get and set do nothing on a loader without the bridge",
    function(state)
        state.Crabe._pluginGetValue = nil
        state.Crabe._pluginSetValue = nil
        assertEquals(state.Crabe.Plugins.get("k"), nil, "no native, no value")
        assertFalse(state.Crabe.Plugins.set("k", "v"), "no native, nothing set")
    end,
}

suite.cases[#suite.cases + 1] = {
    "set stores strings, converts numbers and booleans, and nil erases",
    function(state)
        local store = {}
        state.Crabe._pluginSetValue = function(key, value) store[key] = value end
        state.Crabe._pluginGetValue = function(key) return store[key] end
        assertTrue(state.Crabe.Plugins.set("mod.name", "crabe"), "string")
        assertTrue(state.Crabe.Plugins.set("mod.count", 3), "number")
        assertTrue(state.Crabe.Plugins.set("mod.on", false), "boolean")
        assertEquals(state.Crabe.Plugins.get("mod.name"), "crabe", "string kept")
        assertEquals(state.Crabe.Plugins.get("mod.count"), "3", "number as text")
        assertEquals(state.Crabe.Plugins.get("mod.on"), "false", "boolean as text")
        assertTrue(state.Crabe.Plugins.set("mod.name", nil), "nil erases")
        assertEquals(state.Crabe.Plugins.get("mod.name"), nil, "erased")
    end,
}

suite.cases[#suite.cases + 1] = {
    "get and set refuse a missing or empty key",
    function(state)
        local called = false
        state.Crabe._pluginSetValue = function() called = true end
        state.Crabe._pluginGetValue = function() called = true end
        assertFalse(state.Crabe.Plugins.set("", "v"), "empty key")
        assertFalse(state.Crabe.Plugins.set(nil, "v"), "no key")
        assertEquals(state.Crabe.Plugins.get(42), nil, "number key")
        assertFalse(called, "natives are not called")
    end,
}

suite.cases[#suite.cases + 1] = {
    "take returns nil without the bridge and atomically consumes a value",
    function(state)
        state.Crabe._pluginTakeValue = nil
        assertEquals(state.Crabe.Plugins.take("k"), nil, "no native")

        local store = { ["mod.token"] = "abc" }
        state.Crabe._pluginTakeValue = function(key)
            local v = store[key]
            store[key] = nil
            return v
        end
        assertEquals(state.Crabe.Plugins.take(""), nil, "empty key")
        assertEquals(state.Crabe.Plugins.take(nil), nil, "nil key")
        assertEquals(state.Crabe.Plugins.take("mod.token"), "abc", "first take returns value")
        assertEquals(state.Crabe.Plugins.take("mod.token"), nil, "second take returns nil")
    end,
}

suite.cases[#suite.cases + 1] = {
    "watch matches prefix, unwatch removes by identity, and reload revokes owned watchers",
    function(state)
        local seen = {}
        local w = state.Crabe.Plugins.watch("portal.", function(k, v)
            seen[#seen + 1] = k .. "=" .. tostring(v)
        end)
        state.Crabe.Plugins._notifyChanged("portal.state", "ready")
        state.Crabe.Plugins._notifyChanged("other.key", "ignored")
        state.Crabe.Plugins._notifyChanged("portal.state", nil)
        assertEquals(#seen, 2, "two matching notifications")
        assertEquals(seen[1], "portal.state=ready", "set notification")
        assertEquals(seen[2], "portal.state=nil", "erase notification")

        assertTrue(state.Crabe.Plugins.unwatch(w), "unwatch removes registered watcher")
        assertFalse(state.Crabe.Plugins.unwatch(w), "second unwatch returns false")
        state.Crabe.Plugins._notifyChanged("portal.state", "after")
        assertEquals(#seen, 2, "no call after unwatch")

        state.Crabe.Registry.setCurrentOwner("mod.test")
        state.Crabe.Plugins.watch("", function(k, v)
            seen[#seen + 1] = "all:" .. k .. "=" .. tostring(v)
        end)
        state.Crabe.Registry.setCurrentOwner(nil)
        state.Crabe.Plugins._notifyChanged("x.y", "1")
        assertEquals(#seen, 3, "empty prefix matches all")
        state.Crabe.Registry.revokeAllMods()
        state.Crabe.Plugins._notifyChanged("x.y", "2")
        assertEquals(#seen, 3, "watcher revoked on reload")
    end,
}

return suite
