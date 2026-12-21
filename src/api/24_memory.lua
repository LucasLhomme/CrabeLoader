-- CrabeLoader
-- File description:
-- The low-level tables: Memory for scans and patches, Hooks for chunk patching, Input for keys.
-- Everything here writes to the running process, so a wrong address corrupts the game silently.
-- Resolves no address for you; a pattern that matches nothing returns nil rather than guessing.
--
-- Authors: @LucasLhomme

Crabe = Crabe or {}
Crabe.Memory = Crabe.Memory or {}
Crabe.Hooks = Crabe.Hooks or {}
Crabe.Input = Crabe.Input or {}

local Memory = Crabe.Memory
local Hooks = Crabe.Hooks
local Input = Crabe.Input

-- Scans process memory for an IDA-style byte pattern.
function Memory.patternScan(pattern)
    if type(pattern) ~= "string" or pattern == "" then
        error("Crabe.Memory.patternScan: expected a non-empty string pattern", 2)
    end
    if not Crabe._patternScan then return nil end
    return Crabe._patternScan(pattern)
end

-- Patches arbitrary bytes at a specified memory address.
function Memory.patchBytes(address, hexBytes)
    if type(address) ~= "number" or address == 0 then
        error("Crabe.Memory.patchBytes: expected a valid non-zero address", 2)
    end
    if type(hexBytes) ~= "string" or hexBytes == "" then
        error("Crabe.Memory.patchBytes: expected hex string", 2)
    end
    if not Crabe._patchBytes then return false end
    return Crabe._patchBytes(address, hexBytes)
end

-- Reads a 32-bit floating point number from memory.
function Memory.readFloat(address)
    if type(address) ~= "number" or address == 0 then return nil end
    if not Crabe._readFloat then return nil end
    return Crabe._readFloat(address)
end

-- Writes a 32-bit floating point number to memory.
function Memory.writeFloat(address, value)
    if type(address) ~= "number" or address == 0 then return false end
    if type(value) ~= "number" then return false end
    if not Crabe._writeFloat then return false end
    return Crabe._writeFloat(address, value)
end

-- Reads a 32-bit unsigned integer from memory.
function Memory.readU32(address)
    if type(address) ~= "number" or address == 0 then return nil end
    if not Crabe._readU32 then return nil end
    return Crabe._readU32(address)
end

-- Writes a 32-bit unsigned integer to memory.
function Memory.writeU32(address, value)
    if type(address) ~= "number" or address == 0 then return false end
    if type(value) ~= "number" then return false end
    if not Crabe._writeU32 then return false end
    return Crabe._writeU32(address, value)
end

-- Installs an x86 code cave with auto HDE32 calculation.
function Memory.installCodeCave(address, hexBody, stolenLength)
    if type(address) ~= "number" or address == 0 then return false end
    if type(hexBody) ~= "string" or hexBody == "" then return false end
    if not Crabe._installCodeCave then return false end
    return Crabe._installCodeCave(address, hexBody, stolenLength or 0)
end

-- Returns a zeroed data block shared with code caves.
function Memory.sharedBlock(name, size)
    if type(name) ~= "string" or name == "" then return nil end
    if type(size) ~= "number" or size <= 0 then return nil end
    if not Crabe._sharedBlock then return nil end
    return Crabe._sharedBlock(name, size)
end

-- Registers a Lua patch executing after a matching chunk.
function Hooks.patchChunk(matchSubstring, luaSource)
    if type(matchSubstring) ~= "string" or type(luaSource) ~= "string" then return end
    if Crabe._registerChunkPatch then
        Crabe._registerChunkPatch(matchSubstring, luaSource)
    end
end

-- Registers a Lua patch keyed on exact loadbuffer chunk name.
function Hooks.patchNamedChunk(exactChunkName, luaSource)
    if type(exactChunkName) ~= "string" or type(luaSource) ~= "string" then return end
    if Crabe._registerNamedPatch then
        Crabe._registerNamedPatch(exactChunkName, luaSource)
    end
end

-- Replaces chunk source before compilation.
function Hooks.overrideChunk(matchSubstring, replacementSource)
    if type(matchSubstring) ~= "string" or type(replacementSource) ~= "string" then return end
    if Crabe._registerLoadOverride then
        Crabe._registerLoadOverride(matchSubstring, replacementSource)
    end
end

Hooks._wrappedGlobals = Hooks._wrappedGlobals or {}

local function resolveGlobalParent(path)
    local parts = {}
    for part in string.gmatch(path, "[^%.]+") do
        parts[#parts + 1] = part
    end
    if #parts == 0 then
        return nil, nil
    end
    local parent = _G
    for i = 1, #parts - 1 do
        local nextTable = parent[parts[i]]
        if type(nextTable) ~= "table" then
            return nil, nil
        end
        parent = nextTable
    end
    return parent, parts[#parts]
end

local function rebuildWrappedGlobal(path)
    local state = Hooks._wrappedGlobals[path]
    if not state then
        return
    end
    local current = state.original
    for i = 1, #state.entries do
        local nextWrapper = state.entries[i].wrapper
        local prev = current
        current = function(...)
            return nextWrapper(prev, ...)
        end
    end
    state.parent[state.key] = current
    if #state.entries == 0 then
        Hooks._wrappedGlobals[path] = nil
    end
end

-- Wraps a global Lua function (dotted path supported), refusing to overwrite Crabe or Crabe.*.
-- `wrapper` receives (originalFn, ...). Automatically restored on mod reload or via the returned unwrap().
function Hooks.wrapGlobal(path, wrapper)
    if type(path) ~= "string" or path == "" then
        error("Crabe.Hooks.wrapGlobal: expected non-empty string path", 2)
    end
    if type(wrapper) ~= "function" then
        error("Crabe.Hooks.wrapGlobal: expected wrapper function", 2)
    end
    if path == "Crabe" or string.sub(path, 1, 6) == "Crabe." then
        error("Crabe.Hooks.wrapGlobal: refusing to overwrite protected path '" .. path .. "'", 2)
    end

    local parent, key = resolveGlobalParent(path)
    if not parent or not key then
        error("Crabe.Hooks.wrapGlobal: parent table not found for '" .. path .. "'", 2)
    end

    local state = Hooks._wrappedGlobals[path]
    if not state then
        local original = parent[key]
        if type(original) ~= "function" then
            error("Crabe.Hooks.wrapGlobal: '" .. path .. "' is not a function", 2)
        end
        state = { parent = parent, key = key, original = original, entries = {} }
        Hooks._wrappedGlobals[path] = state
    end

    local entry = { wrapper = wrapper }
    state.entries[#state.entries + 1] = entry
    rebuildWrappedGlobal(path)

    local removed = false
    local function unwrap()
        if removed then
            return false
        end
        removed = true
        local active = Hooks._wrappedGlobals[path]
        if not active then
            return false
        end
        for i = #active.entries, 1, -1 do
            if active.entries[i] == entry then
                table.remove(active.entries, i)
                rebuildWrappedGlobal(path)
                return true
            end
        end
        return false
    end

    if Crabe.Registry and Crabe.Registry.track then
        Crabe.Registry.track(unwrap)
    end
    return unwrap
end

-- Stops the game from seeing given keys, capturing them for mods.
function Input.captureKeys(keys)
    if not Crabe._setCapturedKeys then return end
    if type(keys) ~= "table" then
        Crabe._setCapturedKeys()
        return
    end
    Crabe._setCapturedKeys(unpack(keys))
end

Input.PAD = {
    DPAD_UP = 0x0001, DPAD_DOWN = 0x0002, DPAD_LEFT = 0x0004, DPAD_RIGHT = 0x0008,
    START = 0x0010, BACK = 0x0020, LEFT_THUMB = 0x0040, RIGHT_THUMB = 0x0080,
    LB = 0x0100, RB = 0x0200, A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000,
}

-- Returns controller state from slot (0-3), or nil if disconnected.
function Input.padState(slot)
    if not Crabe._padState then return nil end
    local connected, buttons, lt, rt, lx, ly, rx, ry = Crabe._padState(slot or 0)
    if not connected then return nil end
    return { buttons = buttons, leftTrigger = lt, rightTrigger = rt, leftX = lx, leftY = ly, rightX = rx, rightY = ry }
end

-- Reports whether one button bit is set in buttons bitmask.
function Input.padHas(buttons, mask)
    return math.floor((buttons or 0) / mask) % 2 == 1
end

-- Reports whether a key or mouse button is currently held down.
function Input.isKeyDown(vk)
    if type(vk) ~= "number" or not Crabe._keyDown then return false end
    return Crabe._keyDown(vk) == 1
end

-- Toggles gamepad capture state for mods.
function Input.capturePad(captured)
    if Crabe._setPadCaptured then Crabe._setPadCaptured(captured == true) end
end

-- Toggles DirectInput capture state (keyboard and mouse) for mods.
function Input.captureDirectInput(captured)
    if Crabe._setDirectInputCaptured then Crabe._setDirectInputCaptured(captured == true) end
end

-- Toggles all gameplay input capture (gamepad, keyboard, and mouse).
function Input.captureAll(captured)
    Input.capturePad(captured)
    Input.captureDirectInput(captured)
end

Input.DEVICE = { KEYBOARD = 0, MOUSE = 1, PAD = 2 }

-- Remaps physical keyboard key to another DirectInput scan code.
function Input.remapKey(from, to)
    if type(from) ~= "number" or type(to) ~= "number" then return false end
    if not Crabe._inputRemap then return false end
    return Crabe._inputRemap(Input.DEVICE.KEYBOARD, from, to)
end

-- Remaps physical mouse button to another button index.
function Input.remapMouseButton(from, to)
    if type(from) ~= "number" or type(to) ~= "number" then return false end
    if not Crabe._inputRemap then return false end
    return Crabe._inputRemap(Input.DEVICE.MOUSE, from, to)
end

-- Remaps physical gamepad button to another Input.PAD bit.
function Input.remapPadButton(from, to)
    if type(from) ~= "number" or type(to) ~= "number" then return false end
    if not Crabe._inputRemap then return false end
    return Crabe._inputRemap(Input.DEVICE.PAD, from, to)
end

-- Clears remaps for specified device, or for every device when none is given.
-- The native reads a missing device as the keyboard, so "all" is spelled out one device at a time.
function Input.clearRemap(device)
    if not Crabe._inputRemapClear then return end
    if device ~= nil then
        Crabe._inputRemapClear(device)
        return
    end
    for _, each in pairs(Input.DEVICE) do Crabe._inputRemapClear(each) end
end

-- Returns what is currently taken from the game as { directInputCaptured, remapActive, capturedKeys }.
function Input.status()
    if not Crabe._inputStatus then return nil end
    local directInputCaptured, remapActive, capturedKeys = Crabe._inputStatus()
    return { directInputCaptured = directInputCaptured, remapActive = remapActive, capturedKeys = capturedKeys }
end

-- Returns mouse wheel notches read since the last tick.
function Input.wheel()
    if not Crabe._mouseWheel then return 0 end
    return Crabe._mouseWheel() or 0
end

-- Returns DirectInput scan code for Windows virtual key code.
function Input.scanCode(vk)
    if type(vk) ~= "number" or not Crabe._keyScanCode then return 0 end
    return Crabe._keyScanCode(vk)
end

-- Returns localized key name on player keyboard layout.
function Input.keyName(scanCode)
    if type(scanCode) ~= "number" or not Crabe._keyName then return "" end
    return Crabe._keyName(scanCode)
end

-- Binds a virtual key to a callback function on key down.
function Input.bindKey(vk, callback)
    if type(vk) ~= "number" or type(callback) ~= "function" then return end
    if Crabe.Events and Crabe.Events.on then
        Crabe.Events.on("keyDown", function(key, isRepeat)
            if key == vk and not isRepeat then
                callback()
            end
        end)
    end
end
