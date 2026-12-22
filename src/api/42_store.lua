-- CrabeLoader
-- File description:
-- Adds mod pages and items to the Toy Box store (the ToyStore screen opened by Game.OpenToyTree).
-- The screen reads every page through UI_GetToyTreeGridData(name) and asks lock state and
-- purchases through UI_GetItemArgumentsForPlayer; this module wraps both natives, answers for
-- its own pages and locks, and passes everything else through untouched.
--
-- Authors: @LucasLhomme

Game = Game or {}
Crabe = Crabe or {}
Crabe.Store = Crabe.Store or {}

local Store = Crabe.Store

Store._pages = Store._pages or {}   -- page id -> page record
Store._order = Store._order or {}   -- page ids in registration order
Store._locks = Store._locks or {}   -- lock name -> item record
Store._owned = Store._owned or {}   -- "lock#player" -> true, session purchases of items without `owned`
Store._armed = Store._armed or false

local kGlobals = (getfenv and getfenv(1)) or _G
local kRootGrid = "IN3_ToyStore_Top"  -- ToyStore2.cpp default root when UI_TriggerToyTree passes none
local kLockPrefix = "Crabe_Store_"
local kDefaultIcon = "TS_Crate_Decoration"
local kGridCost = -2                  -- the engine types a ChildGrid button with cost < -1 as "GRID"
local kColumns = 5

local function warn(line)
    if Crabe.write then
        Crabe.write("! [Crabe.Store] " .. tostring(line))
    end
end

local function ownedKey(item, playerId)
    return item.lock .. "#" .. tostring(tonumber(playerId) or playerId)
end

local function isOwned(item, playerId)
    if type(item.owned) == "function" then
        local ok, result = pcall(item.owned, playerId)
        if not ok then
            warn("owned '" .. item.lock .. "': " .. tostring(result))
            return false
        end
        return result == true
    end
    return Store._owned[ownedKey(item, playerId)] == true
end

local function isLocked(item, playerId)
    if type(item.locked) ~= "function" then return false end
    local ok, result = pcall(item.locked, playerId)
    if not ok then
        warn("locked '" .. item.lock .. "': " .. tostring(result))
        return false
    end
    return result == true
end

local function gridButton(page)
    return {
        Type = "GRID", Name = page.id, LockName = "", GroupName = "",
        UpgradeName = page.title, Description = page.description or "",
        IconName = page.icon, ChildGrid = page.id, Cost = kGridCost,
        __crabe = true,
    }
end

-- True when the page grid would show at least one entry; the screen refuses to open an empty grid.
local function hasContent(page, depth)
    if #page.items > 0 then return true end
    if depth > 8 then return false end  -- parent cycles (A under B under A) stop here
    local lower = string.lower(page.id)
    for _, id in ipairs(Store._order) do
        local child = Store._pages[id]
        if child and string.lower(child.parent) == lower and hasContent(child, depth + 1) then
            return true
        end
    end
    return false
end

-- Appends a GRID button for every non-empty mod page whose parent is gridName.
local function appendChildPages(data, gridName)
    if type(data) ~= "table" then return data end
    local lower = string.lower(gridName)
    local added = false
    for _, id in ipairs(Store._order) do
        local page = Store._pages[id]
        if page and string.lower(page.parent) == lower and hasContent(page, 0) then
            if type(data.GridData) ~= "table" then data.GridData = {} end
            data.GridData[#data.GridData + 1] = gridButton(page)
            added = true
        end
    end
    if added then
        data.Count = #data.GridData
        data.GridType = "MIXED"
        data.containsOnlyToysPacks = false
    end
    return data
end

local function buildPageGrid(page)
    local rows = {}
    for _, item in ipairs(page.items) do
        rows[#rows + 1] = {
            Type = "TOY", Name = item.lock, LockName = item.lock, GroupName = "",
            UpgradeName = item.name, Description = item.description or "",
            IconName = item.icon, ChildGrid = "", Cost = item.cost,
            __crabe = true,
        }
    end
    return {
        GridFileName = page.id, GridName = page.id, StartX = -1, StartY = -1,
        GridData = rows, Count = #rows, Columns = kColumns,
        Rows = math.ceil(#rows / kColumns),
        GridType = "TOY", containsOnlyToysPacks = true,
    }
end

local function getGridData(orig, name, ...)
    local page = type(name) == "string" and Store._pages[name]
    if page then
        return appendChildPages(buildPageGrid(page), name)
    end
    local data = orig(name, ...)
    if type(name) == "string" and #Store._order > 0 then
        local ok, err = pcall(appendChildPages, data, name)
        if not ok then warn("append to '" .. name .. "': " .. tostring(err)) end
    end
    return data
end

local function purchase(item, playerId)
    if isOwned(item, playerId) then return "true" end
    if isLocked(item, playerId) then return "false" end
    local getSparks = rawget(kGlobals, "UI_GetSparks")
    local addSparks = rawget(kGlobals, "UI_IncrementSparks")
    if item.cost > 0 then
        if type(getSparks) ~= "function" or type(addSparks) ~= "function" then
            warn("spark natives missing; cannot sell '" .. item.lock .. "'")
            return "false"
        end
        if (tonumber(getSparks()) or 0) < item.cost then return "false" end
        addSparks(-item.cost)
    end
    if type(item.owned) ~= "function" then
        Store._owned[ownedKey(item, playerId)] = true
    end
    if type(item.onBuy) == "function" then
        local ok, err = pcall(item.onBuy, playerId, item.id)
        if not ok then warn("onBuy '" .. item.lock .. "': " .. tostring(err)) end
    end
    return "true"
end

local function getItemArguments(orig, kind, playerId, op, lockName, ...)
    local item = type(lockName) == "string" and Store._locks[lockName]
    if not item then
        return orig(kind, playerId, op, lockName, ...)
    end
    if kind == "LockData" then
        if op == "IsStatePurchased" or op == "IsStateAvailable" then
            return tostring(isOwned(item, playerId))
        elseif op == "IsStateLocked" then
            return tostring(isLocked(item, playerId))
        elseif op == "IsStatePurchasable" then
            return tostring(not isOwned(item, playerId) and not isLocked(item, playerId))
        end
        return "false"
    elseif kind == "ToyStore" and op == "purchase" then
        return purchase(item, playerId)
    end
    return orig(kind, playerId, op, lockName, ...)
end

-- Wraps one native global once; returns false while the native is absent.
local function wrapNative(name, handler)
    local current = rawget(kGlobals, name)
    if type(current) ~= "function" then return false end
    local marker = Store["_wrap_" .. name]
    if current == marker then return true end
    local orig = current
    local wrapper = function(...) return handler(orig, ...) end
    Store["_wrap_" .. name] = wrapper
    rawset(kGlobals, name, wrapper)
    return true
end

-- Installs the two native wrappers (idempotent). Returns true once both are in place.
function Store._install()
    local a = wrapNative("UI_GetToyTreeGridData", getGridData)
    local b = wrapNative("UI_GetItemArgumentsForPlayer", getItemArguments)
    return a and b
end

local function armPatch()
    if Store._armed then return end
    Store._armed = true
    local installer = "if Crabe and Crabe.Store then Crabe.Store._install() end"
    if Crabe.Hooks and Crabe.Hooks.patchNamedChunk then
        Crabe.Hooks.patchNamedChunk("presentation/toystore.lua", installer)
    end
end

local function checkString(value, what, optional, fn, level)
    if optional and value == nil then return end
    if type(value) ~= "string" or value == "" then
        error((fn or "Game.AddStorePage") .. ": " .. what .. " must be a non-empty string", level or 3)
    end
end

local function makeItem(pageId, spec, index)
    if type(spec) ~= "table" then
        error("Game.AddStorePage: items[" .. index .. "] must be a table", 3)
    end
    checkString(spec.id, "items[" .. index .. "].id", false, nil, 4)
    checkString(spec.name, "items[" .. index .. "].name", false, nil, 4)
    local cost = spec.cost or 0
    if type(cost) ~= "number" or cost < 0 then
        error("Game.AddStorePage: items[" .. index .. "].cost must be a number >= 0", 3)
    end
    for _, key in ipairs({ "onBuy", "owned", "locked" }) do
        if spec[key] ~= nil and type(spec[key]) ~= "function" then
            error("Game.AddStorePage: items[" .. index .. "]." .. key .. " must be a function", 3)
        end
    end
    return {
        id = spec.id, page = pageId, lock = kLockPrefix .. pageId .. "_" .. spec.id,
        name = spec.name, description = spec.description, icon = spec.icon or kDefaultIcon,
        cost = math.floor(cost), onBuy = spec.onBuy, owned = spec.owned, locked = spec.locked,
    }
end

local function unregister(page)
    if Store._pages[page.id] ~= page then return end
    Store._pages[page.id] = nil
    for i = #Store._order, 1, -1 do
        if Store._order[i] == page.id then table.remove(Store._order, i) end
    end
    for _, item in ipairs(page.items) do
        if Store._locks[item.lock] == item then Store._locks[item.lock] = nil end
    end
end

-- Adds (or replaces) a page in the Toy Box store.
-- Spec: { id, title, icon?, description?, parent = "IN3_ToyStore_Top" | another page id,
--         items = { { id, name, cost = 0, icon?, description?, onBuy(playerId, itemId)?,
--                     owned(playerId)?, locked(playerId)? }, ... } }.
function Game.AddStorePage(spec)
    if type(spec) ~= "table" then
        error("Game.AddStorePage: spec must be a table", 2)
    end
    checkString(spec.id, "spec.id")
    checkString(spec.title, "spec.title")
    checkString(spec.parent, "spec.parent", true)
    if spec.items ~= nil and type(spec.items) ~= "table" then
        error("Game.AddStorePage: spec.items must be a table", 2)
    end
    if spec.parent == spec.id then
        error("Game.AddStorePage: a page cannot be its own parent", 2)
    end

    local page = {
        id = spec.id, title = spec.title, description = spec.description,
        icon = spec.icon or kDefaultIcon, parent = spec.parent or kRootGrid, items = {},
    }
    local seen = {}
    for i, itemSpec in ipairs(spec.items or {}) do
        local item = makeItem(page.id, itemSpec, i)
        if seen[item.id] then
            error("Game.AddStorePage: duplicate item id '" .. item.id .. "'", 2)
        end
        seen[item.id] = true
        -- '_' joins page and item ids, so "A_B"/"C" and "A"/"B_C" share a lock name.
        local other = Store._locks[item.lock]
        if other and other.page ~= page.id then
            error("Game.AddStorePage: item '" .. item.id .. "' clashes with item '" .. other.id
                .. "' of page '" .. other.page .. "' (same lock name)", 2)
        end
        page.items[#page.items + 1] = item
    end

    local previous = Store._pages[page.id]
    if previous then unregister(previous) end
    Store._pages[page.id] = page
    Store._order[#Store._order + 1] = page.id
    for _, item in ipairs(page.items) do Store._locks[item.lock] = item end

    if Crabe.Registry and Crabe.Registry.track then
        Crabe.Registry.track(function() unregister(page) end)
    end

    Store._install()
    armPatch()
    return true
end

-- Removes a store page added by Game.AddStorePage. Returns true when it existed.
function Game.RemoveStorePage(id)
    checkString(id, "id", false, "Game.RemoveStorePage")
    local page = Store._pages[id]
    if not page then return false end
    unregister(page)
    return true
end

-- Returns true when the store item is owned (purchased this session, or its owned() says so).
function Game.IsStoreItemOwned(pageId, itemId, playerId)
    local item = Store._locks[kLockPrefix .. tostring(pageId) .. "_" .. tostring(itemId)]
    return item ~= nil and isOwned(item, Crabe.hostPlayer and Crabe.hostPlayer(playerId) or playerId)
end
