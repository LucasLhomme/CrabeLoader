-- CrabeLoader
-- File description:
-- Adds custom worlds and buttons to the Play / Toy Box menu (PlaysetListWin32).
-- Crabe.Settings cannot extend PlaysetListWin32 because it has no BuildList; this
-- module wraps PopulateWorldCatagoryList (game typo) and SelectItem before the
-- menu opens for the first time.
--
-- Authors: @LucasLhomme

Game = Game or {}
Crabe = Crabe or {}
Crabe.PlayMenu = Crabe.PlayMenu or {}

local PlayMenu = Crabe.PlayMenu

PlayMenu._entries = PlayMenu._entries or {}
PlayMenu._armed = PlayMenu._armed or false
PlayMenu._retrying = PlayMenu._retrying or false

local kGlobals = (getfenv and getfenv(1)) or _G
local kPollTicks = 30
local kDefaultFilter = "Play"
local kDefaultPlaysetFilter = "ToyBox"
local kIdPrefix = "Crabe_PlayMenu_"

local scheduleRetry

local function warn(line)
    if Crabe.write then
        Crabe.write("! [Crabe.PlayMenu] " .. tostring(line))
    end
end

local function makeEntryId(worldOrId)
    return kIdPrefix .. worldOrId
end

local function filterMatches(entryFilter, currentFilter)
    if entryFilter == "*" then
        return true
    end
    return entryFilter == currentFilter
end

local function findEntryById(id)
    if id == nil then return nil end
    for _, entry in ipairs(PlayMenu._entries) do
        if entry.id == id then
            return entry
        end
    end
    return nil
end

local function hasListRow(listData, id)
    if type(listData) ~= "table" then return false end
    for _, row in ipairs(listData) do
        if type(row) == "table" and row.id == id then
            return true
        end
    end
    return false
end

local function appendEntries(screen)
    if type(screen.listData) ~= "table" then
        screen.listData = {}
    end

    local currentFilter = screen.worldFilter
    for _, entry in ipairs(PlayMenu._entries) do
        if filterMatches(entry.filter, currentFilter) and not hasListRow(screen.listData, entry.id) then
            local row = {
                id = entry.id,
                text = entry.label,
                effectName = entry.id,
                widgetType = "Button",
                buttonState = "",
                icon = entry.icon,
                get = nil,
                set = nil,
                __crabePlayMenu = true,
            }
            if type(screen.AddDataEntry) == "function" then
                screen:AddDataEntry(row)
            else
                screen.listData[#screen.listData + 1] = row
            end
        end
    end
end

local function handleAddedSelection(screen, row, entry)
    if type(entry.onSelect) == "function" then
        local ok, err = pcall(entry.onSelect, screen, row)
        if not ok then
            warn("onSelect '" .. tostring(entry.id) .. "': " .. tostring(err))
        end
        return
    end

    local setFilter = rawget(kGlobals, "SaveLoad_SetPlaysetFilter")
    if type(setFilter) == "function" then
        local ok, err = pcall(setFilter, entry.playsetFilter or kDefaultPlaysetFilter, -1)
        if not ok then
            warn("SaveLoad_SetPlaysetFilter '" .. tostring(entry.world) .. "': " .. tostring(err))
        end
    end

    if type(screen.HandleWorldSelect) == "function" then
        local ok, err = pcall(screen.HandleWorldSelect, screen, entry.world)
        if not ok then
            warn("HandleWorldSelect '" .. tostring(entry.world) .. "': " .. tostring(err))
        end
    else
        warn("PlaysetListWin32.HandleWorldSelect missing; cannot launch '" .. tostring(entry.world) .. "'")
    end
end

local function isInstalled()
    local plw = rawget(kGlobals, "PlaysetListWin32")
    return type(plw) == "table"
        and plw.__crabePlayMenuPopulateWrapper ~= nil
        and plw.PopulateWorldCatagoryList == plw.__crabePlayMenuPopulateWrapper
        and plw.__crabePlayMenuSelectWrapper ~= nil
        and plw.SelectItem == plw.__crabePlayMenuSelectWrapper
end

-- Wraps PlaysetListWin32.PopulateWorldCatagoryList and SelectItem (idempotent).
function PlayMenu._install()
    local plw = rawget(kGlobals, "PlaysetListWin32")
    if type(plw) ~= "table" then
        if rawget(kGlobals, "LevelSelectMenu") ~= nil and type(rawget(kGlobals, "require")) == "function" then
            pcall(require, "PlaysetListWin32")
            plw = rawget(kGlobals, "PlaysetListWin32")
        end
    end

    if type(plw) ~= "table"
        or type(plw.PopulateWorldCatagoryList) ~= "function"
        or type(plw.SelectItem) ~= "function" then
        return false
    end

    if plw.__crabePlayMenuOriginalPopulate == nil then
        plw.__crabePlayMenuOriginalPopulate = plw.PopulateWorldCatagoryList
    end
    local origPopulate = plw.__crabePlayMenuOriginalPopulate

    plw.PopulateWorldCatagoryList = function(self, ...)
        local result = origPopulate(self, ...)
        local ok, err = pcall(appendEntries, self)
        if not ok then
            warn("PopulateWorldCatagoryList: " .. tostring(err))
        end
        return result
    end
    plw.__crabePlayMenuPopulateWrapper = plw.PopulateWorldCatagoryList

    if plw.__crabePlayMenuOriginalSelect == nil then
        plw.__crabePlayMenuOriginalSelect = plw.SelectItem
    end
    local origSelect = plw.__crabePlayMenuOriginalSelect

    plw.SelectItem = function(self, ...)
        if self.cloudLoadStarted then
            return
        end
        local row = self.listData and self.listData[self.selectedIndex]
        if type(row) == "table" and row.__crabePlayMenu then
            local entry = findEntryById(row.id)
            if entry then
                handleAddedSelection(self, row, entry)
                return
            end
        end
        return origSelect(self, ...)
    end
    plw.__crabePlayMenuSelectWrapper = plw.SelectItem

    if not PlayMenu._installedLogged then
        PlayMenu._installedLogged = true
        if Crabe.write then
            Crabe.write("[Crabe.PlayMenu] installed on PlaysetListWin32")
        end
    end
    return true
end

function PlayMenu._retry()
    scheduleRetry()
end

local function armPatch()
    if PlayMenu._armed then return end
    PlayMenu._armed = true
    local installer = "if Crabe and Crabe.PlayMenu and "
        .. "not Crabe.PlayMenu._install() then Crabe.PlayMenu._retry() end"
    if Crabe.Hooks and Crabe.Hooks.patchNamedChunk then
        Crabe.Hooks.patchNamedChunk("presentation/playsetlistwin32.lua", installer)
    end
    if Crabe.Hooks and Crabe.Hooks.patchChunk then
        Crabe.Hooks.patchChunk("PlaysetListWin32", installer)
    end
end

function scheduleRetry()
    if PlayMenu._retrying then return end
    if not (Game and Game.onTick) then return end

    PlayMenu._retrying = true
    local ticks = 0

    local registry = Crabe.Registry
    local previous = registry and registry._current
    if registry then registry._current = nil end
    Game.onTick(function()
        ticks = ticks + 1
        if ticks % kPollTicks ~= 0 then return end
        if not isInstalled() then
            PlayMenu._install()
        end
    end)
    if registry then registry._current = previous end
end

local function registerEntry(record)
    local owner = (Crabe.Registry and Crabe.Registry._current) or "core"
    record.owner = owner

    local replaced = false
    for i, existing in ipairs(PlayMenu._entries) do
        if existing.id == record.id and existing.filter == record.filter then
            PlayMenu._entries[i] = record
            replaced = true
            break
        end
    end
    if not replaced then
        PlayMenu._entries[#PlayMenu._entries + 1] = record
    end

    if Crabe.Registry and Crabe.Registry.track then
        Crabe.Registry.track(function()
            for i = #PlayMenu._entries, 1, -1 do
                if PlayMenu._entries[i] == record and PlayMenu._entries[i].owner == owner then
                    table.remove(PlayMenu._entries, i)
                    break
                end
            end
        end)
    end

    PlayMenu._install()
    scheduleRetry()
    armPatch()
    return true
end

-- Adds a custom world row to the Play menu (PlaysetListWin32).
-- Options: { filter="Play"|"ToyBox"|"*", icon=string?, playsetFilter="ToyBox", onSelect=fn? }.
function Game.AddPlayMenuWorld(worldName, displayName, options)
    if type(worldName) ~= "string" or worldName == "" then
        error("Game.AddPlayMenuWorld: worldName must be a non-empty string", 2)
    end
    if displayName ~= nil and type(displayName) ~= "string" then
        error("Game.AddPlayMenuWorld: displayName must be a string", 2)
    end
    if options ~= nil and type(options) ~= "table" then
        error("Game.AddPlayMenuWorld: options must be a table", 2)
    end

    local opts = options or {}
    local label = (displayName and displayName ~= "") and displayName or worldName
    local filter = opts.filter or kDefaultFilter
    if type(filter) ~= "string" or filter == "" then
        error("Game.AddPlayMenuWorld: options.filter must be a non-empty string", 2)
    end

    return registerEntry({
        id = makeEntryId(worldName),
        world = worldName,
        label = label,
        filter = filter,
        icon = opts.icon,
        playsetFilter = opts.playsetFilter or kDefaultPlaysetFilter,
        onSelect = opts.onSelect,
    })
end

-- Adds a custom action button to the Play or Toy Box menu (PlaysetListWin32).
-- Spec: { id, text, icon?, filter="Play", onSelect(screen, row) }.
function Game.AddPlayMenuEntry(spec)
    if type(spec) ~= "table" then
        error("Game.AddPlayMenuEntry: spec must be a table", 2)
    end
    if type(spec.id) ~= "string" or spec.id == "" then
        error("Game.AddPlayMenuEntry: spec.id must be a non-empty string", 2)
    end
    if type(spec.text) ~= "string" or spec.text == "" then
        error("Game.AddPlayMenuEntry: spec.text must be a non-empty string", 2)
    end
    if type(spec.onSelect) ~= "function" then
        error("Game.AddPlayMenuEntry: spec.onSelect must be a function", 2)
    end

    local filter = spec.filter or kDefaultFilter
    if type(filter) ~= "string" or filter == "" then
        error("Game.AddPlayMenuEntry: spec.filter must be a non-empty string", 2)
    end

    return registerEntry({
        id = makeEntryId(spec.id),
        rawId = spec.id,
        label = spec.text,
        filter = filter,
        icon = spec.icon,
        onSelect = spec.onSelect,
    })
end

-- Removes a previously registered Play menu world (or entry) by name/id.
-- When filter is omitted, removes matching entries across all filters.
function Game.RemovePlayMenuWorld(worldName, filter)
    if type(worldName) ~= "string" or worldName == "" then
        error("Game.RemovePlayMenuWorld: worldName must be a non-empty string", 2)
    end

    local targetId = makeEntryId(worldName)
    local removed = false
    for i = #PlayMenu._entries, 1, -1 do
        local entry = PlayMenu._entries[i]
        if (entry.world == worldName or entry.id == targetId or entry.rawId == worldName)
            and (filter == nil or entry.filter == filter) then
            table.remove(PlayMenu._entries, i)
            removed = true
        end
    end
    return removed
end

-- Removes all custom Play menu worlds and entries.
function Game.ClearPlayMenuWorlds()
    PlayMenu._entries = {}
end

-- Returns a list of registered Play menu entries, optionally filtered by worldFilter.
function Game.ListPlayMenuWorlds(filter)
    local out = {}
    for _, entry in ipairs(PlayMenu._entries) do
        if filter == nil or filterMatches(entry.filter, filter) then
            out[#out + 1] = {
                id = entry.id,
                world = entry.world,
                label = entry.label,
                filter = entry.filter,
                icon = entry.icon,
                playsetFilter = entry.playsetFilter,
            }
        end
    end
    return out
end
