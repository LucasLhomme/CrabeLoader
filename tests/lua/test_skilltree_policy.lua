local harness = ...
return {name="Crabe.SkillTree availability", cases={
    {"guards Cars routes without changing native characters", function(state)
        local run = assert(loadstring([==[
local patch = function() Crabe.SkillTree._installAvailability() end
for _, name in ipairs({"av_luigi", "av_chickhicks", "av_finn", "av_fillmore", "av_cars_flo", "av_ramone"}) do
    Crabe.SkillTree.setPolicy(name, {enabled=false})
end
local current, nativeCalls, popups, focus = {}, 0, {}, nil
local function native() nativeCalls = nativeCalls + 1; return "native", 42 end
Screen = {
    AddScreen = function(self, args)
        if args.screenName ~= "Popup" then return native() end
        popups[#popups + 1] = args
        return #popups
    end,
    CallScreen = function(self, target, method, data)
        if target == "Scn_SkillTree" then return native() end
        if method == "SetUsingTable" then popups[target].data = data end
    end,
}
PauseMenu = {SelectItem = native}
VirtualReaderPC_CharacterInspect = {GoToSkillTree = native}
VirtualReaderPC_GetCurrentCharacter = function(player) return current[player] end
Players_GetHostPlayerID = function() return 0 end
patch()
local first = Screen.AddScreen
patch()
assert(first == Screen.AddScreen, "patch must not stack")
local function instance(class, player)
    return setmetatable({InstanceData = {playerNum = player}, listData = {{id = "Scn_SkillTree"}},
        selectedIndex = 1, SetFocus = function(self, value) focus = value end},
        {__index = function(_, key) return class[key] or Screen[key] end})
end
local carNames = {"av_luigi", "av_chickhicks", "av_finn", "av_fillmore", "av_cars_flo", "av_ramone"}
for _, name in ipairs(carNames) do
    current[0] = {Name = name}
    local menu = instance(PauseMenu, 0)
    local before = nativeCalls
    menu:SelectItem()
    menu:CallScreen("Scn_SkillTree")
    menu:AddScreen({screenName = "SkillTreeGrid_IN3", playerNum = 0})
    local inspect = instance(VirtualReaderPC_CharacterInspect, 0)
    inspect.characterInfo = {Name = name}
    inspect:GoToSkillTree()
    assert(nativeCalls == before, "unsupported car reached native tree")
    assert(popups[#popups].data.title == "Skill tree unavailable")
    assert(focus == false)
    popups[#popups].data.onSelect()
    assert(focus == true)
end
current[0] = {Name = "av_mcqueen"}
current[1] = {Name = "av_luigi"}
local menu = instance(PauseMenu, 0)
local before = nativeCalls
local result, second = menu:SelectItem()
assert(nativeCalls == before + 1 and result == "native" and second == 42)
before = nativeCalls
menu:AddScreen({screenName = "SkillTreeGrid_IN3", playerNum = 1})
assert(nativeCalls == before, "must use explicit target player")
local inspect = instance(VirtualReaderPC_CharacterInspect, 1)
inspect.characterInfo = {Name = "av_mcqueen"}
before = nativeCalls
inspect:GoToSkillTree()
assert(nativeCalls == before + 1, "selected native character must override active car")
menu.listData[1].id = "Scn_Pause_Options"
current[0] = {Name = "av_luigi"}
before = nativeCalls
menu:SelectItem()
assert(nativeCalls == before + 1, "unrelated menu changed")
print("PASS: 24 blocked Cars routes; native pass-through, return values, target player, selected character, popup dismissal and repeat installation")

]==]))
        setfenv(run, state)
        run()
    end},
    {"mod revocation restores the previous policy", function(state)
        local api=state.Crabe
        api.SkillTree.setPolicy("shared",{enabled=false,message="Core policy"})
        api.Registry.setCurrentOwner("example-mod")
        api.SkillTree.setPolicy("shared",{enabled=true})
        harness.assertTrue(api.SkillTree.getPolicy("shared").enabled)
        api.Registry.setCurrentOwner(nil)
        api.Registry.revokeAllMods()
        harness.assertFalse(api.SkillTree.getPolicy("shared").enabled)
        harness.assertEquals(api.SkillTree.getPolicy("shared").message,"Core policy")
    end},
    {"declaration, edit, validation and custom unavailable event", function(state)
        local api = state.Crabe
        api.VirtualReader.exposeCharacter({Name="test_hidden", SkillTree={enabled=false,message="Coming soon"}})
        harness.assertEquals(api.SkillTree.getPolicy("TEST_HIDDEN").message, "Coming soon")
        local copy=api.SkillTree.getPolicy("test_hidden")
        copy.enabled=true
        harness.assertFalse(api.SkillTree.getPolicy("test_hidden").enabled)
        local seen
        api.SkillTree.onUnavailable(function(context) seen=context;context.handled=true end)
        harness.assertTrue(api.SkillTree.requestUnavailable({}, {Name="test_hidden"}, 2))
        harness.assertEquals(seen.playerId, 2)
        harness.assertEquals(seen.message, "Coming soon")
        harness.assertFalse(api.SkillTree.requestUnavailable({}, {Name="unconfigured"}, 0))
        local ok=pcall(api.SkillTree.setPolicy,"bad",{enabled="false"})
        harness.assertFalse(ok)
        api.SkillTree.setPolicy("test_hidden",{enabled=true})
        harness.assertFalse(api.SkillTree.requestUnavailable({}, {Name="test_hidden"}, 2))
    end},
}}
