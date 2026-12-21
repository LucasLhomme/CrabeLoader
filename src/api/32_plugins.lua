-- CrabeLoader
-- File description:
-- Exposes the native .asi plugins CrabeLoader found under the Crabe.Plugins namespace.
-- Also shares string values with plugins that use the plugin API (include/sdk/crabe_plugin.h).
-- A plugin loads before the game starts and can never be loaded or unloaded from Lua.
--
-- Authors: @LucasLhomme

Crabe = Crabe or {}
Crabe.Plugins = {}

-- Every .asi plugin found, in load order, as
-- { file = "scripts/x.asi", source = "scripts", status = "loaded", detail = "at 0x..." }.
-- status is loaded, already_loaded, skipped, failed or crashed; detail says why.
-- Empty on a loader that predates the native.
function Crabe.Plugins.list()
    local rows = {}
    if not Crabe._asiReport then
        return rows
    end
    local text = Crabe._asiReport() or ""
    for file, source, status, detail in string.gmatch(text, "([^\t\n]+)\t([^\t\n]*)\t([^\t\n]*)\t([^\n]*)\n") do
        rows[#rows + 1] = { file = file, source = source, status = status, detail = detail }
    end
    return rows
end

-- A value a native plugin shared through the plugin API (setValue), or a mod through
-- Crabe.Plugins.set; nil when the key is not set or on a loader without the bridge.
function Crabe.Plugins.get(key)
    if type(key) ~= "string" or key == "" or not Crabe._pluginGetValue then
        return nil
    end
    return Crabe._pluginGetValue(key)
end

-- Shares a value with every native plugin (getValue) and every mod. Values are stored
-- as strings: numbers and booleans are converted with tostring, nil erases the key.
-- Returns false when the key is not a non-empty string or the loader lacks the bridge.
function Crabe.Plugins.set(key, value)
    if type(key) ~= "string" or key == "" or not Crabe._pluginSetValue then
        return false
    end
    if value == nil then
        Crabe._pluginSetValue(key)
    else
        Crabe._pluginSetValue(key, tostring(value))
    end
    return true
end

-- Atomically reads and erases a shared value; returns nil when unset or bridge is unavailable.
function Crabe.Plugins.take(key)
    if type(key) ~= "string" or key == "" or not Crabe._pluginTakeValue then
        return nil
    end
    return Crabe._pluginTakeValue(key)
end

Crabe.Plugins._watchers = Crabe.Plugins._watchers or {}

-- Watches shared keys starting with `prefix` ("" matches all keys). Automatically revoked on reload.
-- Callback receives (key, valueOrNil). Returns the callback so it can be passed to unwatch().
function Crabe.Plugins.watch(prefix, handler)
    if type(prefix) ~= "string" or type(handler) ~= "function" then
        error("Crabe.Plugins.watch: expected prefix (string) and handler (function)", 2)
    end
    local watchers = Crabe.Plugins._watchers
    local entry = { prefix = prefix, handler = handler }
    watchers[#watchers + 1] = entry
    if Crabe.Registry and Crabe.Registry.track then
        Crabe.Registry.track(function()
            for i = #watchers, 1, -1 do
                if watchers[i] == entry then
                    table.remove(watchers, i)
                    break
                end
            end
        end)
    end
    return handler
end

-- Unregisters a previously registered value watcher by callback identity.
function Crabe.Plugins.unwatch(handler)
    local watchers = Crabe.Plugins._watchers
    for i = #watchers, 1, -1 do
        if watchers[i].handler == handler then
            table.remove(watchers, i)
            return true
        end
    end
    return false
end

-- Dispatches a shared value change to matching Lua watchers safely.
function Crabe.Plugins._notifyChanged(key, value)
    local watchers = Crabe.Plugins._watchers
    if not watchers or #watchers == 0 or type(key) ~= "string" then
        return
    end
    local snapshot = {}
    for i = 1, #watchers do
        snapshot[i] = watchers[i]
    end
    for _, entry in ipairs(snapshot) do
        local p = entry.prefix
        if p == "" or string.sub(key, 1, #p) == p then
            local ok, err = pcall(entry.handler, key, value)
            if not ok and Crabe.write then
                Crabe.write("! [Crabe.Plugins] Error in watcher for '" .. tostring(p) .. "': " .. tostring(err))
            end
        end
    end
end

-- Whether a plugin of that file name (any folder, any case) is loaded right now.
function Crabe.Plugins.isLoaded(name)
    if type(name) ~= "string" or name == "" then
        return false
    end
    local wanted = string.lower(name)
    for _, plugin in ipairs(Crabe.Plugins.list()) do
        local base = string.lower(string.match(plugin.file, "([^/]+)$") or plugin.file)
        if base == wanted and (plugin.status == "loaded" or plugin.status == "already_loaded") then
            return true
        end
    end
    return false
end
