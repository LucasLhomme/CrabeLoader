-- Play menu world injection API -- src/api/40_playmenu.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local function assertThrows(fn, msg)
    local ok = pcall(fn)
    assertFalse(ok, msg or "expected function to throw")
end

local function makeMockPlaysetList()
    local screen = {
        listData = {},
        selectedIndex = 1,
        worldFilter = "Play",
        cloudLoadStarted = false,
        added = {},
        originalSelected = {},
        launched = {},
    }
    function screen:AddDataEntry(row)
        self.added[#self.added + 1] = row
        self.listData[#self.listData + 1] = row
    end
    function screen:PopulateWorldCatagoryList()
        self.listData = {
            { id = "TheCloneWars", text = "@TheCloneWars", widgetType = "Button" },
        }
    end
    function screen:SelectItem()
        local row = self.listData[self.selectedIndex]
        self.originalSelected[#self.originalSelected + 1] = row and row.id or nil
    end
    function screen:HandleWorldSelect(world)
        self.launched[#self.launched + 1] = world
    end
    return screen
end

local suite = { name = "Game Play menu worlds", cases = {} }

suite.cases[#suite.cases + 1] = {
    "AddPlayMenuWorld appends rows only for matching worldFilter and launches via HandleWorldSelect",
    function(state)
        local screen = makeMockPlaysetList()
        local filters = {}
        state.PlaysetListWin32 = screen
        state.SaveLoad_SetPlaysetFilter = function(name, idx)
            filters[#filters + 1] = { name = name, idx = idx }
        end

        assertTrue(state.Game.AddPlayMenuWorld("LMH_City_Test001", "Manhattan"))

        -- Play filter receives the row.
        screen.worldFilter = "Play"
        screen:PopulateWorldCatagoryList(true)
        assertEquals(#screen.listData, 2, "original + custom row")
        assertEquals(screen.listData[2].text, "Manhattan", "uses raw display name without @")
        assertEquals(screen.listData[2].widgetType, "Button")

        -- Non-Play filter does not receive the Play-only row.
        screen.worldFilter = "ToyBox"
        screen:PopulateWorldCatagoryList(true)
        assertEquals(#screen.listData, 1, "ToyBox filter skips Play-only row")

        -- Selecting the added row sets ToyBox filter and calls HandleWorldSelect.
        screen.worldFilter = "Play"
        screen:PopulateWorldCatagoryList(true)
        screen.selectedIndex = 2
        screen:SelectItem()
        assertEquals(#filters, 1)
        assertEquals(filters[1].name, "ToyBox")
        assertEquals(filters[1].idx, -1)
        assertEquals(#screen.launched, 1)
        assertEquals(screen.launched[1], "LMH_City_Test001")
        assertEquals(#screen.originalSelected, 0, "does not fall through to original SelectItem")

        -- Selecting a vanilla row still calls original SelectItem.
        screen.selectedIndex = 1
        screen:SelectItem()
        assertEquals(#screen.originalSelected, 1)
        assertEquals(screen.originalSelected[1], "TheCloneWars")
    end,
}

suite.cases[#suite.cases + 1] = {
    "AddPlayMenuWorld requires PlaysetListWin32 as soon as LevelSelectMenu exists",
    function(state)
        local screen = makeMockPlaysetList()
        local required = {}
        state.LevelSelectMenu = {}
        state.require = function(name)
            required[#required + 1] = name
            if name == "PlaysetListWin32" then
                state.PlaysetListWin32 = screen
                return screen
            end
        end

        assertTrue(state.Game.AddPlayMenuWorld("TestWorld", "Test World"))
        assertEquals(#required, 1)
        assertEquals(required[1], "PlaysetListWin32")

        screen:PopulateWorldCatagoryList(true)
        assertEquals(#screen.listData, 2)
        assertEquals(screen.listData[2].text, "Test World")
    end,
}

suite.cases[#suite.cases + 1] = {
    "AddPlayMenuEntry supports custom buttons and List/Remove/Clear manage entries",
    function(state)
        local screen = makeMockPlaysetList()
        local clicked = nil
        state.PlaysetListWin32 = screen

        assertTrue(state.Game.AddPlayMenuWorld("MapA", "Map A", { icon = "MenuIcon_ToyBox" }))
        assertTrue(state.Game.AddPlayMenuEntry({
            id = "CustomAction",
            text = "Open Map Tools",
            filter = "*",
            onSelect = function(self, row)
                clicked = { screen = self, id = row.id }
            end,
        }))

        assertEquals(#state.Game.ListPlayMenuWorlds(), 2)
        assertEquals(#state.Game.ListPlayMenuWorlds("Play"), 2)
        assertEquals(#state.Game.ListPlayMenuWorlds("ToyBox"), 1)

        screen.worldFilter = "Play"
        screen:PopulateWorldCatagoryList(true)
        assertEquals(#screen.listData, 3)
        assertEquals(screen.listData[2].icon, "MenuIcon_ToyBox")

        screen.selectedIndex = 3
        screen:SelectItem()
        assertEquals(clicked.screen, screen)
        assertEquals(clicked.id, "Crabe_PlayMenu_CustomAction")

        assertTrue(state.Game.RemovePlayMenuWorld("MapA"))
        assertFalse(state.Game.RemovePlayMenuWorld("MapA"))
        assertEquals(#state.Game.ListPlayMenuWorlds(), 1)

        state.Game.ClearPlayMenuWorlds()
        assertEquals(#state.Game.ListPlayMenuWorlds(), 0)
    end,
}

suite.cases[#suite.cases + 1] = {
    "PlayMenu wrappers respect cloudLoadStarted, deduplicate, and validate arguments",
    function(state)
        local screen = makeMockPlaysetList()
        state.PlaysetListWin32 = screen

        assertThrows(function() state.Game.AddPlayMenuWorld("") end)
        assertThrows(function() state.Game.AddPlayMenuWorld("MapA", 123) end)
        assertThrows(function() state.Game.AddPlayMenuWorld("MapA", "A", "bad") end)
        assertThrows(function() state.Game.AddPlayMenuEntry({ id = "x", text = "X" }) end)

        assertTrue(state.Game.AddPlayMenuWorld("MapA", "First"))
        assertTrue(state.Game.AddPlayMenuWorld("MapA", "Updated"))
        assertEquals(#state.Game.ListPlayMenuWorlds(), 1)
        assertEquals(state.Game.ListPlayMenuWorlds()[1].label, "Updated")

        screen:PopulateWorldCatagoryList(true)
        screen.selectedIndex = 2
        screen.cloudLoadStarted = true
        screen:SelectItem()
        assertEquals(#screen.launched, 0, "ignores selection while cloudLoadStarted")

        -- Re-installing must stay idempotent and never double-append.
        assertTrue(state.Crabe.PlayMenu._install())
        screen.cloudLoadStarted = false
        screen:PopulateWorldCatagoryList(true)
        assertEquals(#screen.listData, 2, "single custom row after re-install")
    end,
}

suite.cases[#suite.cases + 1] = {
    "AddPlayMenuWorld entries registered by a mod are revoked on reload",
    function(state)
        local screen = makeMockPlaysetList()
        state.PlaysetListWin32 = screen

        state.Crabe.Registry.setCurrentOwner("my_map")
        state.Game.AddPlayMenuWorld("ModMap", "Mod Map")
        state.Crabe.Registry.setCurrentOwner(nil)

        assertEquals(#state.Game.ListPlayMenuWorlds(), 1)
        state.Crabe.Registry.revokeAllMods()
        assertEquals(#state.Game.ListPlayMenuWorlds(), 0)
    end,
}

return suite
