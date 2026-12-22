-- Game menu buttons and submenus -- src/api/41_menus.lua over src/api/21_settings.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local function assertThrows(fn, msg)
    local ok = pcall(fn)
    assertFalse(ok, msg or "expected function to throw")
end

local function idsIn(list)
    local ids = {}
    for _, row in ipairs(list or {}) do
        ids[#ids + 1] = row.id
    end
    return table.concat(ids, ",")
end

-- Mimics ClassFactory: a class table whose methods the subclass reaches through __index.
local function newClass(base)
    local class = {}
    if base then setmetatable(class, { __index = base }) end
    return class
end

local function newInstance(class)
    return setmetatable({ rebuilds = 0, gameSelected = {}, gameKeys = {} }, { __index = class })
end

-- PauseMenu reads the row from selectedIndex and closes itself on cancel.
local function newPauseMenu(state)
    local PauseMenu = newClass()
    function PauseMenu:BuildList()
        self.listData = { { id = "VirtualReader" }, { id = "Scn_Pause_Options" }, { id = "SharedText_Quit" } }
    end
    function PauseMenu:SelectItem()
        self.gameSelected[#self.gameSelected + 1] = self.listData[self.selectedIndex].id
    end
    function PauseMenu:onKeyDown(t)
        self.gameKeys[#self.gameKeys + 1] = t.action
    end
    function PauseMenu:Rebuild()
        self.rebuilds = self.rebuilds + 1
        self.restartedAt = self.startId or 1
        self.selectedId = self.restartedAt
        self.selectedIndex = self.restartedAt
    end
    state.PauseMenu = PauseMenu
    state.KeyMap = { GN_LST_CANCEL = "cancel", GN_LST_UNPAUSE = "unpause", GN_LST_SELECT = "select" }
    return PauseMenu
end

local function select(screen, index)
    screen.selectedId = index
    screen.selectedIndex = index
    screen:SelectItem()
end

local suite = { name = "Game menu buttons", cases = {} }

suite.cases[#suite.cases + 1] = {
    "a pause button lands after Options and runs its own handler only",
    function(state)
        local PauseMenu = newPauseMenu(state)
        local clicked = {}
        assertTrue(state.Game.AddPauseMenuButton({
            id = "MyMod_Heal", text = "Heal",
            onSelect = function(screen, row) clicked[#clicked + 1] = row.id end,
        }))

        local menu = newInstance(PauseMenu)
        menu:BuildList()
        assertEquals(idsIn(menu.listData), "VirtualReader,Scn_Pause_Options,MyMod_Heal,SharedText_Quit")

        select(menu, 3)
        assertEquals(table.concat(clicked, ","), "MyMod_Heal")
        assertEquals(#menu.gameSelected, 0, "the game's SelectItem must not see the mod row")

        select(menu, 4)
        assertEquals(table.concat(menu.gameSelected, ","), "SharedText_Quit", "game rows still reach the game")
    end,
}

suite.cases[#suite.cases + 1] = {
    "pause buttons sharing the Options anchor keep registration order",
    function(state)
        local PauseMenu = newPauseMenu(state)
        for _, id in ipairs({ "MyMod_A", "MyMod_B", "MyMod_C" }) do
            assertTrue(state.Game.AddPauseMenuButton({ id = id, text = id, onSelect = function() end }))
        end
        local menu = newInstance(PauseMenu)
        menu:BuildList()
        assertEquals(idsIn(menu.listData), "VirtualReader,Scn_Pause_Options,MyMod_A,MyMod_B,MyMod_C,SharedText_Quit")
    end,
}

suite.cases[#suite.cases + 1] = {
    "a submenu replaces the list in place and Back or cancel restores it",
    function(state)
        local PauseMenu = newPauseMenu(state)
        local picked = {}
        assertTrue(state.Game.AddPauseMenuButton({
            id = "MyMod_Tools", text = "Mod tools",
            items = {
                { id = "MyMod_A", text = "A", onSelect = function() picked[#picked + 1] = "A" end },
                { id = "MyMod_Deeper", text = "Deeper", items = {
                    { id = "MyMod_B", text = "B", onSelect = function() picked[#picked + 1] = "B" end },
                } },
            },
        }))

        local menu = newInstance(PauseMenu)
        menu:BuildList()
        local root = menu.listData

        select(menu, 3)
        assertEquals(idsIn(menu.listData), "MyMod_A,MyMod_Deeper,Crabe_Menu_Back")
        assertEquals(menu.rebuilds, 1)

        select(menu, 2)
        assertEquals(idsIn(menu.listData), "MyMod_B,Crabe_Menu_Back")
        select(menu, 1)
        assertEquals(table.concat(picked, ","), "B")

        select(menu, 2)
        assertEquals(idsIn(menu.listData), "MyMod_A,MyMod_Deeper,Crabe_Menu_Back", "Back pops one level")

        menu:onKeyDown({ action = "cancel" })
        assertTrue(menu.listData == root, "cancel restores the game's own list")
        assertEquals(menu.restartedAt, 3, "the cursor goes back to the submenu row")
        assertEquals(#menu.gameKeys, 0, "cancel inside a submenu does not close the pause menu")

        menu:onKeyDown({ action = "cancel" })
        assertEquals(table.concat(menu.gameKeys, ","), "cancel", "cancel on the root list reaches the game")
        assertEquals(#menu.gameSelected, 0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "dynamic items are built each time the submenu opens and a rebuild resets the page",
    function(state)
        local PauseMenu = newPauseMenu(state)
        local worlds = { "W1" }
        assertTrue(state.Game.AddMenuButton("PauseMenu", {
            id = "MyMod_Worlds", text = "Worlds",
            items = function(screen)
                local out = {}
                for _, w in ipairs(worlds) do
                    out[#out + 1] = { id = "MyMod_" .. w, text = w, onSelect = function() end }
                end
                return out
            end,
        }))

        local menu = newInstance(PauseMenu)
        menu:BuildList()
        assertEquals(menu.listData[4].id, "MyMod_Worlds", "no after: appended at the end")
        select(menu, 4)
        assertEquals(idsIn(menu.listData), "MyMod_W1,Crabe_Menu_Back")

        worlds[2] = "W2"
        menu:BuildList()
        assertEquals(menu.__crabeMenuStack, nil, "BuildList drops any open page")
        select(menu, 4)
        assertEquals(idsIn(menu.listData), "MyMod_W1,MyMod_W2,Crabe_Menu_Back")
    end,
}

suite.cases[#suite.cases + 1] = {
    "a settings button reaches SettingsMenu through InGameSettingsMenu without breaking its own BuildList",
    function(state)
        local InGame = newClass()
        function InGame:BuildList()
            self.listData = { { id = "Scn_AV_Options" } }
        end
        function InGame:SelectItem()
            self.gameSelected[#self.gameSelected + 1] = "ingame:" .. self.listData[self.selectedIndex].id
        end
        local Settings = newClass(InGame)
        function Settings:BuildList()
            InGame.BuildList(self)
            self.listData[#self.listData + 1] = { id = "Scn_Credits" }
        end
        function Settings:SelectItem()
            if self.listData[self.selectedIndex].id == "Scn_Credits" then
                self.gameSelected[#self.gameSelected + 1] = "credits"
            else
                InGame.SelectItem(self)
            end
        end
        state.InGameSettingsMenu = InGame
        state.SettingsMenu = Settings

        local hits = 0
        assertTrue(state.Game.AddSettingsMenuButton({
            id = "MyMod_Options", text = "My mod", onSelect = function() hits = hits + 1 end,
        }))
        -- A second screen installed after its parent must keep its own BuildList.
        assertTrue(state.Crabe.Settings.onBuild("SettingsMenu", function() end))

        local menu = newInstance(Settings)
        menu:BuildList()
        assertEquals(idsIn(menu.listData), "Scn_AV_Options,MyMod_Options,Scn_Credits")

        select(menu, 2)
        assertEquals(hits, 1)
        select(menu, 3)
        select(menu, 1)
        assertEquals(table.concat(menu.gameSelected, ","), "credits,ingame:Scn_AV_Options")
    end,
}

suite.cases[#suite.cases + 1] = {
    "a choice row in a submenu moves with LEFT/RIGHT and selecting it does nothing",
    function(state)
        local PauseMenu = newPauseMenu(state)
        local current = 1
        assertTrue(state.Game.AddPauseMenuButton({
            id = "MyMod_Settings", text = "Mod settings",
            items = { {
                id = "MyMod_Speed", text = "Speed", choices = { "Slow", "Fast" },
                get = function() return current end,
                set = function(_, _, index) current = index end,
            } },
        }))

        local menu = newInstance(PauseMenu)
        menu:BuildList()
        select(menu, 3)
        assertEquals(menu.listData[1].enumValue, "Slow")
        assertEquals(menu.listData[1].widgetType, "LR_Toggle")

        assertEquals(menu:NextEnumValue("1", "RIGHT"), "Fast")
        assertEquals(current, 2)

        select(menu, 1)
        assertEquals(#menu.gameSelected, 0)
        assertEquals(idsIn(menu.listData), "MyMod_Speed,Crabe_Menu_Back")
    end,
}

suite.cases[#suite.cases + 1] = {
    "bad specs raise and RemoveMenuButton drops a row on the next build",
    function(state)
        local PauseMenu = newPauseMenu(state)
        assertThrows(function() state.Game.AddPauseMenuButton({ id = "x", text = "x" }) end,
            "a row needs onSelect, items or choices")
        assertThrows(function() state.Game.AddPauseMenuButton({ id = "", text = "x", onSelect = print }) end)
        assertThrows(function() state.Game.AddMenuButton("", { id = "x", text = "x", onSelect = print }) end)
        assertThrows(function()
            state.Game.AddPauseMenuButton({ id = "x", text = "x", items = { { id = "y", text = "y" } } })
        end, "submenu items are validated too")

        assertTrue(state.Game.AddPauseMenuButton({ id = "MyMod_X", text = "X", onSelect = function() end }))
        local menu = newInstance(PauseMenu)
        menu:BuildList()
        assertEquals(#menu.listData, 4)

        assertTrue(state.Game.RemoveMenuButton("PauseMenu", "MyMod_X"))
        assertFalse(state.Game.RemoveMenuButton("PauseMenu", "MyMod_X"))
        menu:BuildList()
        assertEquals(idsIn(menu.listData), "VirtualReader,Scn_Pause_Options,SharedText_Quit")
    end,
}

return suite
