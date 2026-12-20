-- CrabeLoader
-- File description:
-- Skill-tree and ability overrides, declared by a mod for the loader to apply.
-- Progression data loads as anonymous bytecode before mods run, so overrides are authored in files.
-- Owns availability policies and Lua UI guards; native progression formats stay with the game.
--
-- Authors: @LucasLhomme, @Weresthebeef

Crabe.SkillTree = Crabe.SkillTree or {}

-- Registers a live chunk load override matched by bytecode string hint.
function Crabe.SkillTree.override(matchHint, luaSource)
    if type(matchHint) ~= "string" or matchHint == "" then
        error("Crabe.SkillTree.override: matchHint must be a non-empty string", 2)
    end
    if type(luaSource) ~= "string" or luaSource == "" then
        error("Crabe.SkillTree.override: luaSource must be a non-empty Lua source string", 2)
    end
    Crabe._registerLoadOverride(matchHint, luaSource)
end

-- Clears all registered chunk load overrides.
function Crabe.SkillTree.clearOverrides()
    Crabe._clearLoadOverrides()
end

Crabe.SkillTree.supportsAvailabilityPolicies = true
local policies = {}
local armed = false
local globals = (getfenv and getfenv(1)) or _G

-- Returns a copy of the effective policy; callers cannot mutate registered state.
function Crabe.SkillTree.getPolicy(name)
    local stack = type(name) == "string" and policies[string.lower(name)]
    local record = stack and stack[#stack]
    if not record then return nil end
    return {enabled = record.enabled, message = record.message}
end

-- Registers a mod-owned policy and restores the previous provider when its owner unloads.
function Crabe.SkillTree.setPolicy(name, policy)
    if type(name) ~= "string" or name == "" or type(policy) ~= "table"
            or type(policy.enabled) ~= "boolean"
            or (policy.message ~= nil and type(policy.message) ~= "string") then
        error("Crabe.SkillTree.setPolicy: expected character Name and {enabled=boolean, message=string?}", 2)
    end
    local key = string.lower(name)
    local stack = policies[key] or {}
    policies[key] = stack
    local record = {enabled = policy.enabled, message = policy.message}
    stack[#stack + 1] = record
    if Crabe.Registry and Crabe.Registry.track then
        Crabe.Registry.track(function()
            for i = #stack, 1, -1 do
                if stack[i] == record then table.remove(stack, i); break end
            end
        end)
    end
    Crabe.SkillTree._armAvailability()
    return Crabe.SkillTree.getPolicy(name)
end

-- Subscribes to blocked requests; set context.handled=true to replace the default popup.
function Crabe.SkillTree.onUnavailable(handler)
    return Crabe.Events.on("skillTreeUnavailable", handler)
end

-- Resolves the explicitly selected character before consulting the requesting player's avatar.
local function unavailable(screen, selected, player)
    if player == nil then player = screen.InstanceData and screen.InstanceData.playerNum end
    if player == nil and type(Players_GetHostPlayerID) == "function" then player = Players_GetHostPlayerID() end
    local row = selected
    if row == nil and player ~= nil and type(VirtualReaderPC_GetCurrentCharacter) == "function" then
        local ok, value = pcall(VirtualReaderPC_GetCurrentCharacter, player)
        if ok then row = value end
    end
    if type(row) ~= "table" then return nil end
    local policy = Crabe.SkillTree.getPolicy(row.Name)
    if not policy or policy.enabled then return nil end
    return {character = row, playerId = player, screen = screen,
        message = policy.message or "Skill tree not implemented yet.", handled = false}
end

-- Uses the native popup contract without constructing or querying any progression data.
local function popup(context)
    local screen = context.screen
    local handle = screen:AddScreen({screenName = "Popup", playerNum = context.playerId})
    screen:CallScreen(handle, "SetUsingTable", {
        title = "Skill tree unavailable", body = context.message,
        list = "SharedText_OK", modal = true, allowCancel = true,
        buttonPrompts = "Btn_Legend_Select,Btn_Legend_Back", hideArrow = true,
        onSelect = function() if screen.SetFocus then screen:SetFocus(true) end end,
    }, true)
    screen:CallScreen(handle, "SetTranslateTitle", false)
    screen:CallScreen(handle, "SetTranslateBody", false)
    if screen.SetFocus then screen:SetFocus(false) end
    return handle
end

-- Blocks a request and emits its event before choosing the default or custom response.
function Crabe.SkillTree.requestUnavailable(screen, selected, player)
    local context = unavailable(screen, selected, player)
    if not context then return false end
    Crabe.Events.emit("skillTreeUnavailable", context)
    if context.handled then return true end
    local ok, handle = pcall(popup, context)
    if not ok and Crabe.write then Crabe.write("! [Crabe.SkillTree] Popup failed: " .. tostring(handle)) end
    return true, ok and handle or nil
end

-- Recognizes the shipped Lua skill-tree transition names without affecting other screens.
local function skill(name)
    return name == "Scn_SkillTree" or name == "SkillTree_IN3"
        or name == "SkillTreeGrid_IN3" or name == "SkillTreeGrid"
end

-- Wraps existing methods once and wraps fresh methods again after class reloads.
local function wrap(class, method, intercept)
    if type(class) ~= "table" or type(class[method]) ~= "function" then return end
    local marker = "__crabeSkillTree_" .. method
    if class[method] == rawget(class, marker) then return end
    local original = class[method]
    local wrapper = function(self, ...)
        local blocked, result = intercept(self, ...)
        if blocked then return result end
        return original(self, ...)
    end
    class[method], class[marker] = wrapper, wrapper
end

-- Installs availability checks on the known pause, inspection and shared screen routes.
function Crabe.SkillTree._installAvailability()
    wrap(globals.Screen, "AddScreen", function(self, args)
        if type(args) == "table" and skill(args.screenName) then
            return Crabe.SkillTree.requestUnavailable(self, nil, args.playerNum)
        end
    end)
    wrap(globals.Screen, "CallScreen", function(self, target)
        if skill(target) then return Crabe.SkillTree.requestUnavailable(self) end
    end)
    wrap(globals.PauseMenu, "SelectItem", function(self)
        local row = self.listData and self.listData[self.selectedIndex]
        if row and skill(row.id) then return Crabe.SkillTree.requestUnavailable(self) end
    end)
    wrap(globals.VirtualReaderPC_CharacterInspect, "GoToSkillTree", function(self)
        return Crabe.SkillTree.requestUnavailable(self, self.characterInfo)
    end)
end

-- Arms targeted class-load hooks and a retry for UI classes already present in this state.
function Crabe.SkillTree._armAvailability()
    Crabe.SkillTree._installAvailability()
    if armed then return end
    if not (Crabe.Hooks and Crabe.Hooks.patchNamedChunk) then return end
    armed = true
    local registry = Crabe.Registry
    local owner = registry and registry._current
    if registry then registry._current = nil end
    local installer = "if Crabe and Crabe.SkillTree then Crabe.SkillTree._installAvailability() end"
    for _, name in ipairs({"Screen", "PauseMenu", "VirtualReaderPC_CharacterInspect"}) do
        Crabe.Hooks.patchNamedChunk("presentation/" .. string.lower(name) .. ".lua", installer)
        Crabe.Hooks.patchNamedChunk("Presentation/" .. name .. ".lua", installer)
        if name ~= "Screen" and Crabe.Hooks.patchChunk then
            Crabe.Hooks.patchChunk(name, installer)
        end
    end
    if Game and Game.onTick then
        local ticks = 0
        Game.onTick(function()
            ticks = ticks + 1
            if ticks % 30 == 0 then Crabe.SkillTree._installAvailability() end
        end)
    end
    if registry then registry._current = owner end
end
