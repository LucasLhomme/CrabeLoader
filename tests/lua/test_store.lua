-- Toy Box store pages -- src/api/42_store.lua

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local function assertThrows(fn, msg)
    local ok = pcall(fn)
    assertFalse(ok, msg or "expected function to throw")
end

-- Installs fake engine natives: one real root grid, one real lock, a spark wallet.
local function installNatives(state, sparks)
    local engine = { sparks = sparks or 0, passthrough = {} }
    state.UI_GetToyTreeGridData = function(name)
        return {
            GridFileName = name, Count = 1, GridType = "GRID", containsOnlyToysPacks = false,
            GridData = { { Type = "GRID", UpgradeName = "Real", ChildGrid = "Real_Child", Cost = -2, LockName = "" } },
        }
    end
    state.UI_GetItemArgumentsForPlayer = function(kind, pid, op, lock)
        engine.passthrough[#engine.passthrough + 1] = kind .. ":" .. op .. ":" .. tostring(lock)
        return "engine"
    end
    state.UI_GetSparks = function() return engine.sparks end
    state.UI_IncrementSparks = function(n) engine.sparks = engine.sparks + n end
    return engine
end

local suite = { name = "Game Toy Box store pages", cases = {} }

suite.cases[#suite.cases + 1] = {
    "AddStorePage adds a GRID button to the root and serves its own page grid",
    function(state)
        installNatives(state)
        assertTrue(state.Game.AddStorePage({
            id = "Crabe_Shop", title = "Crabe Shop",
            items = { { id = "Hat", name = "Hat", cost = 100 }, { id = "Free", name = "Free" } },
        }))

        local root = state.UI_GetToyTreeGridData("IN3_ToyStore_Top")
        assertEquals(root.Count, 2, "real button + mod page button")
        local button = root.GridData[2]
        assertEquals(button.Type, "GRID")
        assertEquals(button.ChildGrid, "Crabe_Shop")
        assertEquals(button.UpgradeName, "Crabe Shop")
        assertTrue(button.Cost < -1, "engine GRID buttons cost < -1")
        assertEquals(root.GridType, "MIXED")

        local other = state.UI_GetToyTreeGridData("Some_Other_Grid")
        assertEquals(other.Count, 1, "unrelated grids are untouched")

        local page = state.UI_GetToyTreeGridData("Crabe_Shop")
        assertEquals(page.Count, 2)
        assertEquals(page.GridType, "TOY")
        assertEquals(page.GridData[1].Type, "TOY")
        assertEquals(page.GridData[1].Cost, 100)
        assertEquals(page.GridData[2].Cost, 0)
        assertEquals(page.GridData[1].LockName, "Crabe_Store_Crabe_Shop_Hat")
    end,
}

suite.cases[#suite.cases + 1] = {
    "Purchases charge sparks once, call onBuy and flip the lock state",
    function(state)
        local engine = installNatives(state, 50)
        local bought = {}
        state.Game.AddStorePage({
            id = "Shop", title = "Shop",
            items = { { id = "Hat", name = "Hat", cost = 100,
                        onBuy = function(pid, id) bought[#bought + 1] = id end } },
        })
        local args = state.UI_GetItemArgumentsForPlayer
        local lock = "Crabe_Store_Shop_Hat"

        assertEquals(args("LockData", 0, "IsStateAvailable", lock), "false")
        assertEquals(args("LockData", 0, "IsStatePurchasable", lock), "true")
        assertEquals(args("ToyStore", 0, "purchase", lock, "", 100, true), "false", "not enough sparks")
        assertEquals(engine.sparks, 50)
        assertEquals(#bought, 0)

        engine.sparks = 250
        assertEquals(args("ToyStore", 0, "purchase", lock, "", 100, true), "true")
        assertEquals(engine.sparks, 150)
        assertEquals(bought[1], "Hat")
        assertEquals(args("LockData", 0, "IsStatePurchased", lock), "true")
        assertEquals(args("LockData", 0, "IsStatePurchasable", lock), "false")
        assertTrue(state.Game.IsStoreItemOwned("Shop", "Hat"))

        assertEquals(args("ToyStore", 0, "purchase", lock, "", 100, true), "true")
        assertEquals(engine.sparks, 150, "owned items are not charged twice")
        assertEquals(#bought, 1)
        assertEquals(args("LockData", 1, "IsStatePurchased", lock), "false", "session purchases are per player")
        assertFalse(state.Game.IsStoreItemOwned("Shop", "Hat", 1))

        assertEquals(args("LockData", 0, "IsStateLocked", "Real_Lock"), "engine", "foreign locks pass through")
        assertEquals(engine.passthrough[1], "LockData:IsStateLocked:Real_Lock")
    end,
}

suite.cases[#suite.cases + 1] = {
    "owned/locked callbacks, nested pages and RemoveStorePage",
    function(state)
        local engine = installNatives(state, 1000)
        local ownedFlag = true
        state.Game.AddStorePage({
            id = "Main", title = "Main",
            items = {
                { id = "Persisted", name = "P", cost = 10, owned = function() return ownedFlag end },
                { id = "Gated", name = "G", cost = 10, locked = function() return true end },
            },
        })
        state.Game.AddStorePage({ id = "Sub", title = "Sub", parent = "Main", items = {} })
        assertEquals(state.UI_GetToyTreeGridData("Main").Count, 2, "empty pages get no button")
        state.Game.AddStorePage({ id = "Sub", title = "Sub", parent = "Main", items = { { id = "X", name = "X" } } })
        local args = state.UI_GetItemArgumentsForPlayer

        assertEquals(args("LockData", 0, "IsStateAvailable", "Crabe_Store_Main_Persisted"), "true")
        ownedFlag = false
        assertEquals(args("LockData", 0, "IsStateAvailable", "Crabe_Store_Main_Persisted"), "false")
        assertEquals(args("LockData", 0, "IsStateLocked", "Crabe_Store_Main_Gated"), "true")
        assertEquals(args("ToyStore", 0, "purchase", "Crabe_Store_Main_Gated", "", 10, true), "false")
        assertEquals(engine.sparks, 1000, "locked items are never charged")

        local main = state.UI_GetToyTreeGridData("Main")
        assertEquals(main.Count, 3, "two items + Sub page button")
        assertEquals(main.GridData[3].ChildGrid, "Sub")
        assertEquals(main.GridType, "MIXED")

        assertTrue(state.Game.RemoveStorePage("Sub"))
        assertFalse(state.Game.RemoveStorePage("Sub"))
        assertEquals(state.UI_GetToyTreeGridData("Main").Count, 2)
        assertTrue(state.Game.RemoveStorePage("Main"))
        assertEquals(state.UI_GetToyTreeGridData("IN3_ToyStore_Top").Count, 1)
        assertEquals(args("LockData", 0, "IsStateLocked", "Crabe_Store_Main_Gated"), "engine",
            "removed locks go back to the engine")
    end,
}

suite.cases[#suite.cases + 1] = {
    "Re-adding a page replaces it and install is idempotent",
    function(state)
        installNatives(state)
        state.Game.AddStorePage({ id = "Shop", title = "Old", items = { { id = "A", name = "A" } } })
        local wrapped = state.UI_GetToyTreeGridData
        state.Game.AddStorePage({ id = "Shop", title = "New", items = { { id = "B", name = "B" } } })
        assertEquals(state.UI_GetToyTreeGridData, wrapped, "natives wrapped once")

        local root = state.UI_GetToyTreeGridData("IN3_ToyStore_Top")
        assertEquals(root.Count, 2, "one button per page id")
        assertEquals(root.GridData[2].UpgradeName, "New")
        local page = state.UI_GetToyTreeGridData("Shop")
        assertEquals(page.Count, 1)
        assertEquals(page.GridData[1].LockName, "Crabe_Store_Shop_B")
        assertEquals(state.UI_GetItemArgumentsForPlayer("LockData", 0, "IsStateLocked", "Crabe_Store_Shop_A"),
            "engine", "old page locks are dropped")
    end,
}

suite.cases[#suite.cases + 1] = {
    "Bad specs are rejected",
    function(state)
        installNatives(state)
        local G = state.Game
        assertThrows(function() G.AddStorePage(nil) end)
        assertThrows(function() G.AddStorePage({ title = "x" }) end, "id required")
        assertThrows(function() G.AddStorePage({ id = "x" }) end, "title required")
        assertThrows(function() G.AddStorePage({ id = "x", title = "x", parent = "x" }) end, "self parent")
        assertThrows(function() G.AddStorePage({ id = "x", title = "x", items = { { id = "a" } } }) end, "item name")
        assertThrows(function() G.AddStorePage({ id = "x", title = "x", items = { { id = "a", name = "a", cost = -1 } } }) end)
        assertThrows(function() G.AddStorePage({ id = "x", title = "x", items = { { id = "a", name = "a", onBuy = 1 } } }) end)
        assertThrows(function() G.AddStorePage({ id = "x", title = "x",
            items = { { id = "a", name = "a" }, { id = "a", name = "b" } } }) end, "duplicate item id")
        assertThrows(function() G.RemoveStorePage("") end)
        assertTrue(G.AddStorePage({ id = "A_B", title = "x", items = { { id = "C", name = "c" } } }))
        assertThrows(function() G.AddStorePage({ id = "A", title = "y", items = { { id = "B_C", name = "c" } } }) end,
            "lock name clash across pages")
        assertTrue(G.AddStorePage({ id = "A_B", title = "x2", items = { { id = "C", name = "c" } } }),
            "re-adding the same page is not a clash")
    end,
}

return suite
