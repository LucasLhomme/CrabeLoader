-- CrabeLoader
-- File description:
-- Lets a mod add its own option to one of the game's settings screens, from any Lua state.
-- Installs when the screen's chunk loads, because the screen table does not exist before that.
-- Renders nothing itself; the game's own BuildList owns the list this appends to.
--
-- Authors: @LucasLhomme

Crabe = Crabe or {}
Crabe.Settings = Crabe.Settings or {}

Crabe.Settings._pending = Crabe.Settings._pending or {}
Crabe.Settings._armed = Crabe.Settings._armed or {}
Crabe.Settings._retrying = Crabe.Settings._retrying or {}

local kValidScreen = "^[A-Za-z_][A-Za-z0-9_]*$"
local kGlobals = (getfenv and getfenv(1)) or _G
local kListField = "listData"
local kPollTicks = 30

local scheduleRetry
local refreshChoice

local function warn(line)
    if Crabe.write then
        Crabe.write("! [Crabe.Settings] " .. tostring(line))
    end
end

-- Helper returning clamped choice index for an LR_Toggle choice record.
local function choiceIndex(self, record)
    local count = #record.choice.choices
    local index = tonumber(record.choice.get(self, record.entry.id)) or 1
    index = math.floor(index)
    if index < 1 then index = 1 end
    if index > count then index = count end
    return index
end

-- Updates choice entry enumValue to current choice label.
function refreshChoice(self, record)
    record.entry.enumValue = record.choice.choices[choiceIndex(self, record)]
end

-- Finds registered choice record by id for the given screen name.
local function findChoice(screenName, id)
    local entries = Crabe.Settings._pending[screenName]
    if not entries or id == nil then return nil end
    for _, record in ipairs(entries) do
        if record.choice and record.entry.id == id then
            return record
        end
    end
    return nil
end

-- Originals keyed by class table: ClassFactory classes inherit fields through __index,
-- so a marker stored on InGameSettingsMenu would read back from SettingsMenu.
Crabe.Settings._originals = Crabe.Settings._originals or setmetatable({}, { __mode = "k" })

local kBackId = "Crabe_Menu_Back"

-- True when t is the list cancel or unpause key (KeyMap is a module, not always a global).
local function isCancelKey(t)
    if type(t) ~= "table" or t.action == nil then return false end
    local keyMap = rawget(kGlobals, "KeyMap")
    if type(keyMap) ~= "table" and type(rawget(kGlobals, "require")) == "function" then
        local ok, loaded = pcall(require, "KeyMap")
        if ok then keyMap = loaded end
    end
    return type(keyMap) == "table"
        and (t.action == keyMap.GN_LST_CANCEL or t.action == keyMap.GN_LST_UNPAUSE)
end

-- Replaces the screen list in place with a submenu page; the previous list goes on a stack.
local function openPage(self, row)
    local rows = row.__crabeItems
    if type(rows) == "function" then
        local ok, result = pcall(rows, self)
        if not ok or type(result) ~= "table" then
            warn("submenu '" .. tostring(row.id) .. "': " .. tostring(result))
            return
        end
        rows = result
    end

    local page = {}
    for i, child in ipairs(rows) do
        page[i] = child
        if child.__crabeChoice then
            refreshChoice(self, { entry = child, choice = child.__crabeChoice })
        end
    end
    page[#page + 1] = {
        id = kBackId, text = "@SharedText_Back", widgetType = "Button", buttonState = "",
        __crabe = true, __crabeBack = true,
    }

    local stack = self.__crabeMenuStack or {}
    stack[#stack + 1] = { listData = self.listData, selectedId = self.selectedId }
    self.__crabeMenuStack = stack
    self.listData = page
    if type(self.Rebuild) == "function" then self:Rebuild() end
end

-- Restores the list under the current submenu page; false when no page is open.
local function closePage(self)
    local stack = self.__crabeMenuStack
    if type(stack) ~= "table" or #stack == 0 then return false end
    local saved = table.remove(stack)
    self.listData = saved.listData
    local sfx = rawget(kGlobals, "Sfx_Play2D")
    if type(sfx) == "function" then pcall(sfx, "GenericList_Cancel") end
    if type(self.Rebuild) == "function" then
        -- MenuBase:Rebuild selects startId; point it at the submenu row for this one rebuild.
        local startId = self.startId
        self.startId = saved.selectedId or startId
        self:Rebuild()
        self.startId = startId
    end
    return true
end

-- Runs a row added by a mod; choice rows only move with LEFT/RIGHT, so selecting one does nothing.
local function selectModRow(self, row)
    if row.__crabeBack then
        closePage(self)
    elseif row.__crabeItems ~= nil then
        openPage(self, row)
    elseif type(row.__crabeOnSelect) == "function" then
        local ok, err = pcall(row.__crabeOnSelect, self, row)
        if not ok then
            warn("onSelect '" .. tostring(row.id) .. "': " .. tostring(err))
        end
    end
end

-- Appends registered settings entries to the screen listData.
local function appendEntries(screenName, self)
    local list = self[kListField]
    if type(list) ~= "table" then
        warn(screenName .. ": BuildList returned with self." .. kListField .. " = "
            .. type(list) .. "; no option was added")
        return
    end

    local entries = Crabe.Settings._pending[screenName]
    if not entries then return end

    local lastByAnchor = {}
    for _, record in ipairs(entries) do
        if record.choice then
            refreshChoice(self, record)
        end
        local present = false
        for _, existing in ipairs(list) do
            if type(existing) == "table" and existing.id == record.entry.id then
                present = true
                break
            end
        end
        if not present then
            local pos = #list + 1
            if record.after then
                -- Rows sharing an anchor follow each other in registration order.
                local target = lastByAnchor[record.after] or record.after
                for index, existing in ipairs(list) do
                    if type(existing) == "table" and existing.id == target then
                        pos = index + 1
                        lastByAnchor[record.after] = record.entry.id
                        break
                    end
                end
            end
            table.insert(list, pos, record.entry)
        end
    end
end

-- Wraps the screen BuildList and NextEnumValue methods.
function Crabe.Settings._install(screenName)
    local screen = rawget(kGlobals, screenName)
    if type(screen) ~= "table" or type(screen.BuildList) ~= "function" then
        return false
    end

    local originals = Crabe.Settings._originals[screen]
    if not originals then
        originals = {
            BuildList = screen.BuildList,
            NextEnumValue = screen.NextEnumValue,
            SelectItem = screen.SelectItem,
            onKeyDown = screen.onKeyDown,
        }
        Crabe.Settings._originals[screen] = originals
    end
    local original = originals.BuildList

    screen.BuildList = function(self, ...)
        self.__crabeMenuStack = nil
        local result = original(self, ...)
        local ok, err = pcall(appendEntries, screenName, self)
        if not ok then
            warn(screenName .. ": " .. tostring(err))
        end

        local hooks = Crabe.Settings._buildHooks and Crabe.Settings._buildHooks[screenName]
        if hooks then
            for _, record in ipairs(hooks) do
                local okHook, errHook = pcall(record.fn, self)
                if not okHook then
                    warn(screenName .. " hook: " .. tostring(errHook))
                end
            end
        end
        return result
    end

    screen.__crabeSettingsWrapper = screen.BuildList

    local originalNextEnum = type(originals.NextEnumValue) == "function" and originals.NextEnumValue or nil
    screen.NextEnumValue = function(self, id, newDirection, ...)
        local data = id ~= nil and self.listData and self.listData[tonumber(id)]
        local record = data and (findChoice(screenName, data.id)
            or (data.__crabeChoice and { entry = data, choice = data.__crabeChoice }))
        if not record then
            if originalNextEnum then
                return originalNextEnum(self, id, newDirection, ...)
            end
            return nil
        end

        local index = choiceIndex(self, record)
        if newDirection == "LEFT" or tonumber(newDirection) == 0 then
            index = math.max(1, index - 1)
        elseif newDirection == "RIGHT" or tonumber(newDirection) == 1 then
            index = math.min(#record.choice.choices, index + 1)
        end
        local ok, err = pcall(record.choice.set, self, record.entry.id, index)
        if not ok then
            warn(screenName .. ": " .. record.entry.id .. ".set: " .. tostring(err))
        end
        refreshChoice(self, record)
        return record.entry.enumValue
    end

    -- Screens read the row from the argument (MenuBase) or from selectedIndex (PauseMenu).
    local originalSelect = originals.SelectItem
    screen.SelectItem = function(self, opt, ...)
        local index = tonumber(opt) or tonumber(self.selectedIndex)
        local row = index and type(self.listData) == "table" and self.listData[index]
        if type(row) == "table" and row.__crabe then
            selectModRow(self, row)
            return
        end
        if originalSelect then
            return originalSelect(self, opt, ...)
        end
    end

    local originalKey = originals.onKeyDown
    screen.onKeyDown = function(self, t, ...)
        if self.__crabeMenuStack and #self.__crabeMenuStack > 0 and isCancelKey(t) then
            closePage(self)
            return
        end
        if originalKey then
            return originalKey(self, t, ...)
        end
    end

    if not Crabe.Settings._armed[screenName] then
        Crabe.Settings._armed[screenName] = "installed"
        if Crabe.write then
            Crabe.write("[Crabe.Settings] installed on " .. screenName .. ".BuildList")
        end
    end
    return true
end

-- Arms chunk patch for the settings screen under its normalized path.
local function armPatch(screenName)
    if not Crabe.Settings._armed[screenName .. ":patch"] then
        Crabe.Settings._armed[screenName .. ":patch"] = true
        local installer = "if Crabe and Crabe.Settings and "
            .. "not Crabe.Settings._install('" .. screenName .. "') then "
            .. "Crabe.Settings._retry('" .. screenName .. "') end"

        if Crabe.Hooks and Crabe.Hooks.patchNamedChunk then
            Crabe.Hooks.patchNamedChunk("presentation/" .. string.lower(screenName) .. ".lua", installer)
        end

        if Crabe.Hooks and Crabe.Hooks.patchChunk then
            Crabe.Hooks.patchChunk(screenName, installer)
        end
    end
end

-- Retries settings screen installation via scheduler.
function Crabe.Settings._retry(screenName)
    if type(screenName) ~= "string" then return end
    scheduleRetry(screenName)
end

-- Registers a mod option on a game settings screen.
function Crabe.Settings.addOption(screenName, entry)
    if type(screenName) ~= "string" or not string.find(screenName, kValidScreen) then
        warn("addOption: screen name must be a Lua identifier, got " .. tostring(screenName))
        return false
    end
    if type(entry) ~= "table" or type(entry.id) ~= "string" or entry.id == "" then
        warn("addOption: entry must be a table with a non-empty string id")
        return false
    end

    local after = entry.after
    local choice = entry.__crabeChoice
    if entry.choices ~= nil then
        if entry.widgetType ~= "LR_Toggle" or type(entry.choices) ~= "table" or #entry.choices == 0
            or type(entry.get) ~= "function" or type(entry.set) ~= "function" then
            warn("addOption: " .. entry.id .. ": a choice row needs widgetType = \"LR_Toggle\", "
                .. "a non-empty choices list, get and set")
            return false
        end
        choice = { choices = entry.choices, get = entry.get, set = entry.set }
        entry = { id = entry.id, text = entry.text, widgetType = "LR_Toggle", enumValue = entry.choices[1] }
    end

    local owner = (Crabe.Registry and Crabe.Registry._current) or "core"
    local entries = Crabe.Settings._pending[screenName]
    if not entries then
        entries = {}
        Crabe.Settings._pending[screenName] = entries
    end

    for index, record in ipairs(entries) do
        if record.entry.id == entry.id then
            entries[index] = { owner = owner, entry = entry, choice = choice, after = after }
            return true
        end
    end

    entries[#entries + 1] = { owner = owner, entry = entry, choice = choice, after = after }

    if Crabe.Registry and Crabe.Registry.track then
        Crabe.Registry.track(function()
            for index = #entries, 1, -1 do
                if entries[index].entry.id == entry.id and entries[index].owner == owner then
                    table.remove(entries, index)
                    break
                end
            end
        end)
    end

    Crabe.Settings._install(screenName)
    scheduleRetry(screenName)

    armPatch(screenName)
    return true
end

-- Registers a callback invoked after the settings screen BuildList runs.
-- Allows mods to inspect or extend screen populated data.
function Crabe.Settings.onBuild(screenName, fn)
    if type(screenName) ~= "string" or not string.find(screenName, kValidScreen) then
        warn("onBuild: screen name must be a Lua identifier, got " .. tostring(screenName))
        return false
    end
    if type(fn) ~= "function" then
        warn("onBuild: callback must be a function")
        return false
    end

    local owner = (Crabe.Registry and Crabe.Registry._current) or "core"
    Crabe.Settings._buildHooks = Crabe.Settings._buildHooks or {}
    local hooks = Crabe.Settings._buildHooks[screenName]
    if not hooks then
        hooks = {}
        Crabe.Settings._buildHooks[screenName] = hooks
    end

    local record = { owner = owner, fn = fn }
    hooks[#hooks + 1] = record

    if Crabe.Registry and Crabe.Registry.track then
        Crabe.Registry.track(function()
            for index = #hooks, 1, -1 do
                if hooks[index] == record then
                    table.remove(hooks, index)
                    break
                end
            end
        end)
    end

    Crabe.Settings._install(screenName)
    scheduleRetry(screenName)

    armPatch(screenName)
    return true
end

-- Returns true if the screen BuildList is already wrapped.
local function isWrapped(screenName)
    local screen = rawget(kGlobals, screenName)
    return type(screen) == "table"
        and screen.__crabeSettingsWrapper ~= nil
        and screen.BuildList == screen.__crabeSettingsWrapper
end

-- Schedules periodic retries to install settings wrapper on screen.
function scheduleRetry(screenName)
    if Crabe.Settings._retrying[screenName] then return end
    if not (Game and Game.onTick) then return end

    Crabe.Settings._retrying[screenName] = true
    local ticks = 0

    local registry = Crabe.Registry
    local previous = registry and registry._current
    if registry then registry._current = nil end
    Game.onTick(function()
        ticks = ticks + 1
        if ticks % kPollTicks ~= 0 then return end
        if not isWrapped(screenName) then
            Crabe.Settings._install(screenName)
        end
    end)
    if registry then registry._current = previous end
end

-- Returns list of registered options for the specified screen.
function Crabe.Settings.listOptions(screenName)
    local entries = Crabe.Settings._pending[screenName]
    local out = {}
    if entries then
        for index, record in ipairs(entries) do
            out[index] = record.entry
        end
    end
    return out
end

-- Removes a registered option from a screen; the game shows the change on its next BuildList.
function Crabe.Settings.removeOption(screenName, id)
    local entries = Crabe.Settings._pending[screenName]
    if not entries then return false end
    for index = #entries, 1, -1 do
        if entries[index].entry.id == id then
            table.remove(entries, index)
            return true
        end
    end
    return false
end

-- Injects native video resolutions into SettingsVideo.
local function installVideoResolutions(screen)
    if not (Crabe._patchGetResolutionCount and Crabe._patchGetResolution) then return end
    local count, activeIdx = Crabe._patchGetResolutionCount()
    local widths, heights, texts = {}, {}, {}
    for i = 1, count do
        local w, h, label = Crabe._patchGetResolution(i)
        widths[i] = w
        heights[i] = h
        texts[i] = label
    end
    screen.resolutionWidths = widths
    screen.resolutionHeights = heights
    screen.resolutionText = texts
    screen.resolutionIndex = activeIdx
    screen.oldResolutionIndex = activeIdx
end

-- Registers built-in video settings options for SettingsVideo.
local function initVideoSettings()
    if Crabe._patchGetResolutionCount then
        Crabe.Settings.onBuild("SettingsVideo", installVideoResolutions)
    end

    if Crabe._patchGetFrameLimit and Crabe._patchSetFrameLimit and Crabe._patchGetFrameLimitChoicesCount then
        local count = Crabe._patchGetFrameLimitChoicesCount()
        local choices = {}
        for i = 1, count do
            choices[i] = Crabe._patchGetFrameLimitChoice(i)
        end
        Crabe.Settings.addOption("SettingsVideo", {
            id = "crabeFrameLimit",
            text = "Frame Rate Limit",
            widgetType = "LR_Toggle",
            choices = choices,
            get = Crabe._patchGetFrameLimit,
            set = Crabe._patchSetFrameLimit,
        })
    end

    if Crabe._patchGetBorderless and Crabe._patchSetBorderless then
        Crabe.Settings.addOption("SettingsVideo", {
            id = "crabeWindowMode",
            text = "Window Mode",
            widgetType = "LR_Toggle",
            choices = { "Windowed", "Borderless" },
            get = Crabe._patchGetBorderless,
            set = Crabe._patchSetBorderless,
        })
    end
end

local currentExtrasScreen = nil
local currentExtrasPage = "keyboard"
local capturingRow = nil

-- Builds the list of action rows for SettingsExtras from native keybind data.
local function populateExtras(screen, page)
    local count = Crabe._patchKeybindGetActionCount(page) or 0
    local list = {}
    for i = 1, count do
        local id, label, display = Crabe._patchKeybindGetAction(page, i)
        list[i] = {
            id = id,
            text = label,
            widgetType = "Button",
            buttonState = "",
            enumValue = display,
        }
    end
    local resetLabel = (page == "keyboard") and "Reset keyboard and mouse" or "Reset controller"
    list[#list + 1] = {
        id = "crabe_bind_reset",
        text = resetLabel,
        widgetType = "Button",
        buttonState = "",
    }
    screen.listData = list
    return list
end

-- Opens the SettingsExtras screen configured for keyboard or controller rebinding.
local function openKeybindsExtras(menu, page)
    if not (require and _G) then return end
    pcall(require, "SettingsExtras")
    local cls = rawget(_G, "SettingsExtras")
    if cls and not cls.__crabeKeybindsHooked then
        cls.__crabeKeybindsHooked = true
        cls.GetHeaderLabel = function(self)
            return (currentExtrasPage == "keyboard") and "Keyboard and mouse bindings" or "Controller bindings"
        end
        cls.BuildList = function(self)
            currentExtrasScreen = self
            return populateExtras(self, currentExtrasPage)
        end
        cls.SelectItem = function(self, opt, ...)
            local idx = tonumber(opt)
            if not idx or not self.listData then return end
            if idx == #self.listData then
                Crabe._patchKeybindResetPage(currentExtrasPage)
                populateExtras(self, currentExtrasPage)
                if self.CallFlashFunction then
                    self:CallFlashFunction("_root.SetListData", self.listData)
                end
                return
            end
            local prompt = Crabe._patchKeybindSelectAction(currentExtrasPage, idx)
            if prompt then
                capturingRow = idx
                self.listData[idx].enumValue = prompt
                if self.CallFlashFunction then
                    self:CallFlashFunction("_root.SetItemData", idx - 1, self.listData[idx])
                end
            end
        end
        cls.MovieLoaded = function(self, ...)
            self:SetButtonLegend("Btn_Legend_Select,Btn_Legend_Back")
        end
        cls.onExit = function(self, ...)
            if Crabe._patchKeybindCancelCapture then
                Crabe._patchKeybindCancelCapture()
            end
            capturingRow = nil
            currentExtrasScreen = nil
        end
    end

    currentExtrasPage = page
    if menu and menu.AddScreen then
        menu:AddScreen({
            screenName = "SettingsExtras",
            playerNum = menu.InstanceData and menu.InstanceData.playerNum,
        })
        menu:SetFocus(false)
    end
end

local keybindsAttached = false

-- Returns the class name the game's class factory stores on a screen, or nil.
local function screenClassName(menu)
    local name = menu.className or menu.ClassName
    if type(name) == "string" then return name end
    return nil
end

-- Injects keyboard and controller bindings options into SettingsMenu.
local function installKeybindsMenu(menu)
    if screenClassName(menu) == "InGameSettingsMenu" then return end
    if not menu.listData then return end
    for _, item in ipairs(menu.listData) do
        if item.id == "Crabe_KeyboardBindings" then
            keybindsAttached = true
            return
        end
    end
    local pos = #menu.listData + 1
    for i, item in ipairs(menu.listData) do
        if item.id == "Scn_Controls_Options" then pos = i + 1 break end
    end
    table.insert(menu.listData, pos, {
        id = "Crabe_KeyboardBindings",
        text = "Keyboard and mouse bindings",
        widgetType = "Button",
        buttonState = "",
        icon = "MenuIcon_Controls",
    })
    table.insert(menu.listData, pos + 1, {
        id = "Crabe_PadBindings",
        text = "Controller bindings",
        widgetType = "Button",
        buttonState = "",
        icon = "MenuIcon_Controls",
    })
    if not rawget(menu, "__crabeKeybindHooked") then
        rawset(menu, "__crabeKeybindHooked", true)
        local orig = menu.SelectItem
        menu.SelectItem = function(self, opt, ...)
            local data = self.listData and self.listData[self.selectedIndex]
            if data and data.id == "Crabe_KeyboardBindings" then
                openKeybindsExtras(self, "keyboard")
                return
            elseif data and data.id == "Crabe_PadBindings" then
                openKeybindsExtras(self, "pad")
                return
            end
            if orig then return orig(self, opt, ...) end
        end
    end
    keybindsAttached = true
end

-- Adds the bindings rows to the persistent SettingsMenu when it was built before the hooks attached.
-- Rebuilds it once, then stops: no screen lookup runs after any list carries the rows.
local function repairPersistentSettingsMenu()
    if keybindsAttached then return end
    local ui = rawget(kGlobals, "UI")
    if type(ui) ~= "table" or type(ui.GetHandleFromName) ~= "function"
            or type(ui.GetScreenFromScreenHandle) ~= "function" then
        return
    end
    local handle = ui.GetHandleFromName("SettingsMenu", 0)
    if handle == nil or handle == (ui.INVALID_UI_HANDLE or -1) then return end
    local menu = ui.GetScreenFromScreenHandle(handle)
    if type(menu) ~= "table" or type(menu.listData) ~= "table" or #menu.listData == 0 then return end
    local count = #menu.listData
    installKeybindsMenu(menu)
    if #menu.listData ~= count and type(menu.Rebuild) == "function" then
        menu:Rebuild()
    end
end

-- Initializes built-in native key and controller bindings menu hooks.
local function initKeybindSettings()
    if not Crabe._patchKeybindGetActionCount then return end
    Crabe.Settings.onBuild("SettingsMenu", installKeybindsMenu)

    if Game and Game.onTick then
        local menuPollTicks = 0
        Game.onTick(function()
            menuPollTicks = menuPollTicks + 1
            if menuPollTicks % kPollTicks == 0 then repairPersistentSettingsMenu() end
            if not capturingRow or not currentExtrasScreen then return end
            local finished, idx, display = Crabe._patchKeybindPoll()
            if finished ~= nil then
                if currentExtrasScreen.listData and currentExtrasScreen.listData[idx] then
                    currentExtrasScreen.listData[idx].enumValue = display
                    if currentExtrasScreen.CallFlashFunction then
                        currentExtrasScreen:CallFlashFunction("_root.SetItemData", idx - 1, currentExtrasScreen.listData[idx])
                    end
                end
                capturingRow = nil
            end
        end)
    end
end

-- Registers the built-in video and bindings settings once the loader has registered the native callbacks.
-- Returns false while they are missing; idempotent, called by the loader.
local builtinsInitialized = false
function Crabe.Settings._initBuiltins()
    if builtinsInitialized then return true end
    if not (Crabe._patchGetResolutionCount and Crabe._patchGetBorderless
            and Crabe._patchKeybindGetActionCount) then
        return false
    end
    initVideoSettings()
    initKeybindSettings()
    builtinsInitialized = true
    return true
end
