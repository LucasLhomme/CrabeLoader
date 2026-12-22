-- CrabeLoader
-- File description:
-- Adds buttons, choice rows and whole submenus to the game's own list menus
-- (PauseMenu, InGameSettingsMenu / SettingsMenu, or any MenuBase screen with a BuildList).
-- Turns specs into list rows; Crabe.Settings installs them and runs the selection.
-- A submenu replaces the screen's list in place, with a Back row; cancel goes back too.
--
-- Authors: @LucasLhomme

Game = Game or {}
Crabe = Crabe or {}

local buildRows

-- Converts one spec into a list row. Raises with `where` as the caller name.
local function makeRow(spec, where)
    if type(spec) ~= "table" then
        error(where .. ": spec must be a table", 3)
    end
    if type(spec.id) ~= "string" or spec.id == "" then
        error(where .. ": spec.id must be a non-empty string", 3)
    end
    if type(spec.text) ~= "string" or spec.text == "" then
        error(where .. ": '" .. spec.id .. "' needs a non-empty text", 3)
    end

    local row = {
        id = spec.id,
        text = spec.text,
        effectName = spec.id,
        widgetType = "Button",
        buttonState = "",
        icon = spec.icon,
        __crabe = true,
    }

    if spec.items ~= nil then
        if type(spec.items) == "function" then
            local items = spec.items
            -- Built each time the submenu opens, so the list can change while the game runs.
            row.__crabeItems = function(screen)
                return buildRows(items(screen), where)
            end
        elseif type(spec.items) == "table" then
            row.__crabeItems = buildRows(spec.items, where)
        else
            error(where .. ": '" .. spec.id .. "'.items must be a table or a function", 3)
        end
    elseif spec.choices ~= nil then
        if type(spec.choices) ~= "table" or #spec.choices == 0
                or type(spec.get) ~= "function" or type(spec.set) ~= "function" then
            error(where .. ": '" .. spec.id .. "' needs a non-empty choices list, get and set", 3)
        end
        row.widgetType = "LR_Toggle"
        row.enumValue = spec.choices[1]
        row.__crabeChoice = { choices = spec.choices, get = spec.get, set = spec.set }
    elseif type(spec.onSelect) == "function" then
        row.__crabeOnSelect = spec.onSelect
    else
        error(where .. ": '" .. spec.id .. "' needs onSelect, items or choices", 3)
    end
    return row
end

function buildRows(specs, where)
    if type(specs) ~= "table" then
        error(where .. ": submenu items must be a list of specs", 3)
    end
    local rows = {}
    for i, spec in ipairs(specs) do
        rows[i] = makeRow(spec, where)
    end
    return rows
end

local function addRow(screenName, spec, defaultAfter, where)
    if type(screenName) ~= "string" or screenName == "" then
        error(where .. ": screenName must be a non-empty string", 3)
    end
    local row = makeRow(spec, where)
    if spec.after ~= nil and type(spec.after) ~= "string" then
        error(where .. ": spec.after must be a row id string", 3)
    end
    row.after = spec.after or defaultAfter
    return Crabe.Settings.addOption(screenName, row)
end

-- Adds a button, a choice row or a submenu to a game list menu.
-- spec: { id, text, icon?, after?, onSelect(screen,row) | items={specs}|fn(screen) | choices,get,set }.
function Game.AddMenuButton(screenName, spec)
    return addRow(screenName, spec, nil, "Game.AddMenuButton")
end

-- Adds a button or submenu to the in-game pause menu (default: right after Options).
function Game.AddPauseMenuButton(spec)
    return addRow("PauseMenu", spec, "Scn_Pause_Options", "Game.AddPauseMenuButton")
end

-- Adds a button or submenu to the Options menu, in game and on the title screen
-- (SettingsMenu builds its list through InGameSettingsMenu.BuildList).
function Game.AddSettingsMenuButton(spec)
    return addRow("InGameSettingsMenu", spec, nil, "Game.AddSettingsMenuButton")
end

-- Removes a row added with Game.AddMenuButton; shows on the menu's next build.
function Game.RemoveMenuButton(screenName, id)
    return Crabe.Settings.removeOption(screenName, id)
end
