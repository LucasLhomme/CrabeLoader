-- Crabe.VirtualReader -- src/api/12_virtualreader.lua
-- Also covers Game.SetCharacter fallback (src/api/11_avatar.lua) and
-- Crabe.Portal.placeVirtualFigure lookup (src/api/25_portal.lua).

local harness = ...

local assertEquals = harness.assertEquals
local assertTrue = harness.assertTrue
local assertFalse = harness.assertFalse

local suite = { name = "Crabe.VirtualReader", cases = {} }

local function countKeys(t)
    if not t then return 0 end
    local n = 0
    for _ in pairs(t) do
        n = n + 1
    end
    return n
end

suite.cases[#suite.cases + 1] = {
    "findSkuForName returns nil for unknown or invalid names without allocating",
    function(state)
        local vr = state.Crabe.VirtualReader
        assertEquals(vr.findSkuForName("SOR_Sora"), nil, "unknown name with empty registry")
        assertEquals(vr._skus, nil, "must not create _skus table")

        vr._skus = { EMP_Luke = "1000400" }
        assertEquals(vr.findSkuForName("SOR_Sora"), nil, "unknown name with populated registry")
        assertEquals(vr.findSkuForName(""), nil, "empty name")
        assertEquals(vr.findSkuForName(nil), nil, "nil name")
        assertEquals(vr.findSkuForName(12345), nil, "numeric input")
        assertEquals(countKeys(vr._skus), 1, "must not grow _skus")
    end,
}

suite.cases[#suite.cases + 1] = {
    "findSkuForName returns registered SKUs with exact and case-insensitive match",
    function(state)
        local vr = state.Crabe.VirtualReader
        vr._skus = { SOR_Sora = "1000412" }

        assertEquals(vr.findSkuForName("SOR_Sora"), "1000412", "exact match")
        assertEquals(vr.findSkuForName("sor_sora"), "1000412", "lowercase match")
        assertEquals(vr.findSkuForName("Sor_SORA"), "1000412", "mixed-case match")
        assertEquals(countKeys(vr._skus), 1, "lookup must not duplicate entries")
    end,
}

suite.cases[#suite.cases + 1] = {
    "skuForName allocates deterministically, registers the name, and reuses it",
    function(state)
        local vr = state.Crabe.VirtualReader

        local sku = vr.skuForName("SOR_Sora")
        local numeric = tonumber(sku)
        assertTrue(type(sku) == "string", "allocated sku is a string")
        assertTrue(numeric ~= nil and numeric >= 1000340 and numeric <= 1000999,
                   "allocated sku is in modding range 1000340..1000999")
        assertEquals(vr.findSkuForName("SOR_Sora"), sku, "findSkuForName now sees the registered sku")
        assertEquals(vr.skuForName("sor_sora"), sku, "case-insensitive reuse")
        assertEquals(countKeys(vr._skus), 1, "reuse must not duplicate entries")
        assertEquals(vr.skuForName(""), nil, "empty name returns nil")
        assertEquals(vr.skuForName(nil), nil, "nil name returns nil")
    end,
}

suite.cases[#suite.cases + 1] = {
    "Game.SetCharacter falls through to Game.CHARACTER_ROSTER without minting a fake SKU",
    function(state)
        local setSku = nil
        local activated = false
        state.VirtualReaderPC_SetCurrentCharacter = function(sku) setSku = sku end
        state.VirtualReaderPC_ActivateChanges = function() activated = true end

        local method = state.Game.SetCharacter("darth vader")
        assertEquals(method, "loadout", "uses default loadout method")
        assertEquals(setSku, 1000210, "resolves Darth Vader from CHARACTER_ROSTER")
        assertTrue(activated, "activates loadout changes")
        assertEquals(state.Crabe.VirtualReader._skus, nil, "must not allocate a fake SKU in _skus")
    end,
}

suite.cases[#suite.cases + 1] = {
    "Game.SetCharacter prefers a registered VirtualReader SKU over CHARACTER_ROSTER",
    function(state)
        local setSku = nil
        state.VirtualReaderPC_SetCurrentCharacter = function(sku) setSku = sku end
        state.VirtualReaderPC_ActivateChanges = function() end
        state.Crabe.VirtualReader._skus = { SOR_Sora = "1000555" }

        state.Game.SetCharacter("sor_sora")
        assertEquals(setSku, "1000555", "resolves registered VirtualReader SKU")
    end,
}

suite.cases[#suite.cases + 1] = {
    "Crabe.Portal.placeVirtualFigure rejects unmapped names without allocating",
    function(state)
        local placedSlot, placedSku = nil, nil
        state.Crabe._portalEmulatePlace = function(slot, sku)
            placedSlot, placedSku = slot, sku
            return true
        end

        assertFalse(state.Crabe.Portal.placeVirtualFigure(1, "Unmapped_Hero"), "unknown name returns false")
        assertEquals(placedSku, nil, "native must not be called for unknown name")
        assertEquals(state.Crabe.VirtualReader._skus, nil, "must not allocate a fake SKU in _skus")

        state.Crabe.VirtualReader._skus = { SOR_Sora = "1000555" }
        assertTrue(state.Crabe.Portal.placeVirtualFigure(2, "sor_sora"), "registered name succeeds")
        assertEquals(placedSlot, 2, "slot forwarded")
        assertEquals(placedSku, 1000555, "registered SKU forwarded as number")
    end,
}

return suite
