---@meta
--- CrabeLoader API Type Definitions for VS Code (Lua Language Server / EmmyLua)
--- Place this file in your workspace or mod directory for full IntelliSense autocompletion.

---@class Crabe
---@field public version string The semver version of CrabeLoader (e.g. "1.2.0"); compare against this one.
---@field public versionFull string The build label: "1.2.0" for a release, "1.2.0-dev.20261222.2100+3688cc6" for a development build.
---@field public buildCommit string The short commit the build came from, with "-dirty" when uncommitted changes were built in.
---@field public versionMajor number The major version integer.
---@field public versionMinor number The minor version integer.
---@field public versionPatch number The patch version integer.
Crabe = {}

--- Logs a message to the CrabeLoader console overlay.
---@param line any Message or object to convert to string and write to overlay.
function Crabe.write(line) end

--- Logs a formatted message to both the overlay and loader.log.
---@param message string The message string.
function Crabe.log(message) end

--- Flushes all buffered log lines from the internal queue.
---@return string joinedLines All buffered lines concatenated.
function Crabe.flush() end

--- Sets the display mode of the game window.
---@param mode "windowed"|"borderless"
---@return boolean success
function Crabe.SetWindowMode(mode) end

--- Gets the current display mode of the game window.
---@return "windowed"|"borderless"
function Crabe.GetWindowMode() end

--- Caps the game's frame rate and saves it to crabe.toml. 0 removes the cap.
---@param fps number Frames per second, 0 = unlimited (clamped to 15..1000 otherwise).
---@return number limit The cap now in effect.
function Crabe.SetFrameLimit(fps) end

--- Gets the current frame cap.
---@return number limit Frames per second, 0 when unlimited.
function Crabe.GetFrameLimit() end

--- Gets the frames the game actually presents per second.
---@return number fps 0 until the first measurement.
function Crabe.GetRenderFps() end

--- Returns the host player ID (defaults to 0 if not yet set).
---@param playerId? number Optional player ID fallback.
---@return number hostPlayerId
function Crabe.hostPlayer(playerId) end

--- Splits a comma-separated string into a table of trimmed strings.
---@param csv string Comma-separated values.
---@return string[] items Table of trimmed strings.
function Crabe.splitList(csv) end

--------------------------------------------------------------------------------
-- Crabe.Mod: Mod Lifecycle Management
--------------------------------------------------------------------------------

---@class ModDef
---@field public id string Unique alphanumeric identifier for the mod.
---@field public name string Display name of the mod.
---@field public onInit? fun(): any Called once when the Lua VM and API are ready.
---@field public onUpdate? fun(dt: number): any Called every frame (~60 Hz) on the main script thread.
---@field public onDraw? fun(): any Called during DX11 Present to render Dear ImGui interfaces.
---@field public onShutdown? fun(): any Called when the mod is unloaded or hot-reloaded (F4).

---@class CrabeMod
Crabe.Mod = {}

--- Registers a mod with its lifecycle hooks.
---@param def ModDef Mod definition table.
function Crabe.Mod.register(def) end

--- Retrieves a registered mod by ID.
---@param id string Mod ID.
---@return ModDef? mod Mod definition or nil.
function Crabe.Mod.get(id) end

--- Lists all currently registered mods.
---@return ModDef[] mods Table of registered mod definitions.
function Crabe.Mod.list() end

--------------------------------------------------------------------------------
-- Crabe.Sandbox: Mod Isolation & Cross-Mod Exports
--------------------------------------------------------------------------------

---@class CrabeSandbox
Crabe.Sandbox = {}

--- Creates an isolated environment table for a mod with protected global tables.
---@param modName string Unique name or ID of the mod.
---@param opt? table Optional configuration options.
---@return table env Sandboxed environment table.
function Crabe.Sandbox.create(modName, opt) end

--- Exports a shared service or table to other sandboxed mods.
---@param name string Service identifier.
---@param value any Value, function, or table to expose.
function Crabe.Sandbox.export(name, value) end

--- Imports a shared service exposed by another mod.
---@param name string Service identifier.
---@return any value The exported value or nil.
function Crabe.Sandbox.import(name) end

--------------------------------------------------------------------------------
-- Crabe.Events: Unified Event Bus
--------------------------------------------------------------------------------

---@class CrabeEvents
Crabe.Events = {}

--- Registers an event handler for the given event name.
--- Standard events: "init", "tick", "update", "keyDown", "reload", "playerDeath", "lua_ready", "world_loaded", "world_unloading".
---@param eventName string Event identifier.
---@param handler fun(...: any): any Callback function.
---@return fun(...: any): any handler The registered handler.
function Crabe.Events.on(eventName, handler) end

--- Registers a one-shot event handler that unregisters itself after firing once.
---@param eventName string Event identifier.
---@param handler fun(...: any): any Callback function.
---@return fun(...: any): any wrapper The registered wrapper.
function Crabe.Events.once(eventName, handler) end

--- Unregisters a previously registered event handler.
---@param eventName string Event identifier.
---@param handler fun(...: any): any Handler function to remove.
---@return boolean success True if successfully removed.
function Crabe.Events.off(eventName, handler) end

--- Emits an event with optional arguments to all registered listeners.
---@param eventName string Event identifier.
---@param ... any Arguments forwarded to the handlers.
function Crabe.Events.emit(eventName, ...) end

--- Clears registered listeners.
---@param eventName? string If specified, clears only this event; otherwise clears all.
function Crabe.Events.clear(eventName) end

--------------------------------------------------------------------------------
-- Crabe.Memory: Native Memory & Code Cave Primitives
--------------------------------------------------------------------------------

---@class CrabeMemory
Crabe.Memory = {}

--- Scans process memory for an IDA-style AOB pattern (e.g. "55 8B EC ?? ?? 8B").
---@param pattern string IDA-style hex pattern with optional wildcards (??).
---@return number address Target address, or 0 if not found.
function Crabe.Memory.patternScan(pattern) end

--- Writes executable byte patches to memory with automatic memory protection.
---@param address number Virtual address in memory.
---@param bytes number[] Table of byte values (0-255).
---@return boolean success True if patch succeeded.
---@return string? error Error message if failed.
function Crabe.Memory.patchBytes(address, bytes) end

--- Reads a 32-bit floating point value from memory.
---@param address number Virtual address.
---@return number value Float value.
function Crabe.Memory.readFloat(address) end

--- Writes a 32-bit floating point value to memory.
---@param address number Virtual address.
---@param value number Float value to write.
---@return boolean success
function Crabe.Memory.writeFloat(address, value) end

--- Reads an unsigned 32-bit integer from memory.
---@param address number Virtual address.
---@return number value Integer value.
function Crabe.Memory.readU32(address) end

--- Writes an unsigned 32-bit integer to memory.
---@param address number Virtual address.
---@param value number Integer value to write.
---@return boolean success
function Crabe.Memory.writeU32(address, value) end

--- Installs an x86 code cave using HDE32 dynamic instruction boundary analysis.
---@param address number Hook site virtual address.
---@param shellcodeBytes number[] Assembly payload bytes.
---@param stolenLen? number Optional manual stolen byte count override.
---@return number trampolineAddress Address of allocated trampoline, or 0 on failure.
function Crabe.Memory.installCodeCave(address, shellcodeBytes, stolenLen) end

--------------------------------------------------------------------------------
-- Crabe.Hooks: Engine Chunk & Bytecode Interception
--------------------------------------------------------------------------------

---@class CrabeHooks
Crabe.Hooks = {}

--- Arms a Lua patch to run immediately after a chunk containing matchPattern is executed.
---@param matchPattern string Substring or identifier matching chunk source.
---@param luaCode string Lua code string to execute after chunk completion.
function Crabe.Hooks.patchChunk(matchPattern, luaCode) end

--- Arms a Lua patch to run immediately after a chunk with the exact name executes.
---@param chunkName string Full name of target chunk.
---@param luaCode string Lua code string to execute.
function Crabe.Hooks.patchNamedChunk(chunkName, luaCode) end

--- Completely replaces the source code of a chunk before bytecode compilation.
---@param matchPattern string Substring or identifier matching chunk source.
---@param luaCode string Replacement Lua source code.
function Crabe.Hooks.overrideChunk(matchPattern, luaCode) end

--- Wraps a global Lua function (dotted path supported), refusing to overwrite Crabe or Crabe.*.
--- Automatically restored on mod reload or when the returned unwrap function is called.
---@param path string Global function path (e.g. "UI_LaunchLevel" or "Game.LoadLevel").
---@param wrapper fun(orig: function, ...: any): any Wrapper receiving original function first.
---@return fun(): boolean unwrap Removes this wrapper and restores the previous function.
function Crabe.Hooks.wrapGlobal(path, wrapper) end

--- Installs an x86 code cave (facade over Crabe.Memory.installCodeCave).
---@param address number Hook site virtual address.
---@param shellcodeBytes number[] Assembly payload bytes.
---@param stolenLen? number Optional manual stolen byte count override.
---@return number trampolineAddress Address of allocated trampoline, or 0 on failure.
--------------------------------------------------------------------------------
-- Crabe.Vfs: Virtual File System & Zero-Touch Modding
--------------------------------------------------------------------------------

---@class CrabeVfsStats
---@field totalOverrides number
---@field totalResolutions number
---@field totalHits number

---@class CrabeVfs
Crabe.Vfs = {}

--- Returns the total number of active virtual file overrides.
---@return number count
function Crabe.Vfs.count() end

--- Resolves a virtual asset path to its loose file location on disk.
---@param path string Virtual path (e.g. "characters/sora.p3d").
---@return string? resolved Physical file path or nil if not overridden.
function Crabe.Vfs.resolve(path) end

---@class CrabeVfsEntry
---@field path string Normalized virtual path (lowercase, forward slashes).
---@field mod string Folder name of the mod that provides the file.

--- Lists the active overrides whose virtual path starts with prefix (all when nil).
---@param prefix? string Virtual path prefix, e.g. "characters/".
---@return CrabeVfsEntry[] entries
function Crabe.Vfs.list(prefix) end

--- Returns operational lookup and hit statistics for the VFS.
---@return CrabeVfsStats stats
function Crabe.Vfs.stats() end

--- Returns the virtual path of the most recently redirected file.
---@return string lastPath
function Crabe.Vfs.lastRedirected() end

--------------------------------------------------------------------------------
-- Crabe.Plugins: Native .asi Plugins
--------------------------------------------------------------------------------

---@alias CrabePluginStatus "loaded"|"already_loaded"|"skipped"|"failed"|"crashed"

---@class CrabePlugin
---@field file string Path relative to the game folder, forward slashes (e.g. "scripts/x.asi").
---@field source string Where it was found: "game folder", "scripts", "plugins" or "mod <id>".
---@field status CrabePluginStatus What happened when the loader tried it.
---@field detail string Why it was skipped or failed, or its load address.

---@class CrabePlugins
Crabe.Plugins = {}

--- Lists every .asi plugin found before the game started, in load order.
---@return CrabePlugin[] plugins
function Crabe.Plugins.list() end

--- Returns a value a native plugin (setValue) or a mod (set) shared under key.
---@param key string Shared key; prefix it with your plugin or mod name.
---@return string? value nil when the key is not set.
function Crabe.Plugins.get(key) end

--- Shares a value with every native plugin (getValue) and mod; nil erases the key.
---@param key string Shared key; prefix it with your plugin or mod name.
---@param value string|number|boolean|nil Stored as a string (tostring); nil erases.
---@return boolean ok false for a missing key or a loader without the bridge.
function Crabe.Plugins.set(key, value) end

--- Atomically reads and erases a shared value under the same lock as get/set.
---@param key string Shared key.
---@return string? value nil when the key is not set or the loader lacks the bridge.
function Crabe.Plugins.take(key) end

--- Watches shared keys starting with prefix ("" matches all keys). Automatically revoked on reload.
---@param prefix string Key prefix filter.
---@param handler fun(key: string, value: string|nil) Callback fired when a matching key changes or is erased.
---@return fun(key: string, value: string|nil) handler The registered handler.
function Crabe.Plugins.watch(prefix, handler) end

--- Unregisters a watcher previously added with Crabe.Plugins.watch.
---@param handler fun(key: string, value: string|nil) Handler function to remove.
---@return boolean removed True if found and removed.
function Crabe.Plugins.unwatch(handler) end

--- Whether a plugin of that file name (any folder, any case) is loaded.
---@param name string File name, e.g. "example.asi".
---@return boolean loaded
function Crabe.Plugins.isLoaded(name) end

--------------------------------------------------------------------------------
-- Crabe.Input: Keybinding Management
--------------------------------------------------------------------------------

---@class CrabeInput
Crabe.Input = {}

--- Binds a virtual key to a callback handler.
---@param vk number Virtual Key code (e.g. 0x74 for VK_F5).
---@param callback fun(): any Function called on key press.
function Crabe.Input.bindKey(vk, callback) end

--- Unbinds a previously registered virtual key callback.
---@param vk number Virtual Key code.
function Crabe.Input.unbindKey(vk) end

--- XINPUT_GAMEPAD_* button bits (DPAD_UP, A, B, LB, RB, START, ...).
Crabe.Input.PAD = {}

--- Returns what the game last read from a controller slot, or nil when it is not connected.
---@param slot? number Controller slot 0-3, 0 by default.
---@return table|nil state { buttons, leftTrigger, rightTrigger, leftX, leftY, rightX, rightY }
function Crabe.Input.padState(slot) end

--- Reports whether one Crabe.Input.PAD bit is held in a padState().buttons value.
---@param buttons number @param mask number
---@return boolean
function Crabe.Input.padHas(buttons, mask) end

--- Reports whether a key or mouse button is held right now, read from Windows rather than from the game.
---@param vk number Windows virtual key code.
---@return boolean
function Crabe.Input.isKeyDown(vk) end

--- While true the game reads an idle gamepad; padState keeps reading the real one.
---@param captured boolean
function Crabe.Input.capturePad(captured) end

--- Clears the input remaps of one device, or of every device when none is given.
---@param device number? Crabe.Input.DEVICE.KEYBOARD, MOUSE or PAD.
function Crabe.Input.clearRemap(device) end

--- Reports what is currently taken from the game: DirectInput capture, active remaps and captured virtual keys.
---@return {directInputCaptured: boolean, remapActive: boolean, capturedKeys: number}? status
function Crabe.Input.status() end

--------------------------------------------------------------------------------
-- Crabe.ImGui: Dear ImGui Rendering Primitives
--------------------------------------------------------------------------------

---@class CrabeImGui
Crabe.ImGui = {}

--- Begins an ImGui window. Must be called inside onDraw.
---@param title string Window title.
---@param open? boolean Window open state.
---@return boolean isVisible True if window is open and uncollapsed.
function Crabe.ImGui.begin(title, open) end

--- Ends the current ImGui window.
function Crabe.ImGui.endWindow() end

--- Renders text in the current window.
---@param text string Text to display.
function Crabe.ImGui.text(text) end

--- Renders a clickable button.
---@param label string Button label.
---@return boolean clicked True if clicked this frame.
function Crabe.ImGui.button(label) end

--- Renders a checkbox toggle.
---@param label string Checkbox label.
---@param checked boolean Current checked state.
---@return boolean changed True if clicked this frame.
---@return boolean newState New boolean value.
function Crabe.ImGui.checkbox(label, checked) end

--- Renders a floating point slider.
---@param label string Slider label.
---@param value number Current value.
---@param min number Minimum value.
---@param max number Maximum value.
---@return boolean changed True if dragged this frame.
---@return number newValue New float value.
function Crabe.ImGui.sliderFloat(label, value, min, max) end

--- Renders an integer slider.
---@param label string Slider label.
---@param value number Current value.
---@param min number Minimum value.
---@param max number Maximum value.
---@return boolean changed True if dragged this frame.
---@return number newValue New integer value.
function Crabe.ImGui.sliderInt(label, value, min, max) end

--- Draws a visual separator line.
function Crabe.ImGui.separator() end

--- Places the next widget on the same line as the previous widget.
function Crabe.ImGui.sameLine() end

-- Screen-space drawing. Shapes go to the background draw list (behind every
-- ImGui window) in pixels. Colours are packed 0xAABBGGRR integers, which is
-- (((a * 256 + b) * 256 + g) * 256 + r) in Lua 5.1.

--- Draws a filled rectangle, or its outline when thickness is above zero.
---@param x number @param y number @param w number @param h number
---@param color number Packed colour.
---@param rounding? number Corner radius in pixels.
---@param thickness? number Outline width; 0 fills.
function Crabe.ImGui.DrawRect(x, y, w, h, color, rounding, thickness) end

--- Draws a rectangle fading from colorA (top, or left when horizontal) to colorB.
---@param horizontal? boolean
function Crabe.ImGui.DrawGradient(x, y, w, h, colorA, colorB, horizontal) end

--- Draws an image file (PNG, JPEG, BMP...) stretched over the box. The path is relative
--- to the game folder and may not contain "..". The tint is a packed colour multiplied
--- into every pixel; white, the default, leaves the image as it is.
---@param tint? number
function Crabe.ImGui.DrawImage(path, x, y, w, h, tint) end

--- Draws a line segment.
function Crabe.ImGui.DrawLine(x1, y1, x2, y2, color, thickness) end

--- Draws a filled circle, or its outline when thickness is above zero.
function Crabe.ImGui.DrawCircle(x, y, radius, color, thickness) end

--- Draws text whose top-left is (x, y), or aligned inside a box `width` wide;
--- text wider than the box ends with "...".
---@param size? number Pixel height; the font's own size when 0 or absent.
---@param font? number 0 default (ProggyClean), 1 body (Segoe UI Semibold), 2 display (Segoe UI Black).
---@param align? number 0 left, 1 centre, 2 right (inside width).
---@param width? number Box width in pixels; 0 draws unclipped.
---@param shadow? number Packed colour of a one-pixel drop shadow; 0 for none.
function Crabe.ImGui.DrawText(x, y, text, color, size, font, align, width, shadow) end

--- Returns the display size the render thread saw last frame (0, 0 before it ran).
---@return number width
---@return number height
function Crabe.ImGui.GetDisplaySize() end

-- World-space 3D drawing. Primitives are recorded on the script thread and projected
-- against the live camera ViewProj matrix during IDXGISwapChain::Present for zero lag.

--- Draws a near-plane clipped 3D world-space line segment.
---@param x1 number
---@param y1 number
---@param z1 number
---@param x2 number
---@param y2 number
---@param z2 number
---@param color number Packed 0xAABBGGRR colour.
---@param thickness? number Line thickness in pixels (default 1.5).
---@param playerId? number Camera player index (default 0).
function Crabe.ImGui.DrawLine3D(x1, y1, z1, x2, y2, z2, color, thickness, playerId) end

--- Draws a 3D world-space marker with a screen-space text label.
---@param x number
---@param y number
---@param z number
---@param label string Marker text label.
---@param color number Packed 0xAABBGGRR colour.
---@param size? number Font pixel size (default 16).
---@param font? number Font slot 0..2 (default 1).
---@param shadow? number Packed shadow colour (default 0xEE000000).
---@param playerId? number Camera player index (default 0).
function Crabe.ImGui.DrawMarker3D(x, y, z, label, color, size, font, shadow, playerId) end

--- Draws a 3-axis 3D wireframe sphere at (cx, cy, cz) with an optional centre label.
---@param cx number
---@param cy number
---@param cz number
---@param radius number Sphere radius in world units.
---@param color number Packed 0xAABBGGRR colour.
---@param segments? number Circle tessellation segments (default 16).
---@param label? string Optional text label anchored at the sphere centre.
---@param thickness? number Line thickness in pixels (default 1.2).
---@param playerId? number Camera player index (default 0).
function Crabe.ImGui.DrawSphere3D(cx, cy, cz, radius, color, segments, label, thickness, playerId) end

--- Draws an axis-aligned 3D wireframe box centred at (cx, cy, cz) with half-extents (hx, hy, hz).
---@param cx number
---@param cy number
---@param cz number
---@param hx number Half-extent along X.
---@param hy number Half-extent along Y.
---@param hz number Half-extent along Z.
---@param color number Packed 0xAABBGGRR colour.
---@param label? string Optional text label anchored at the top of the box.
---@param thickness? number Line thickness in pixels (default 1.2).
---@param playerId? number Camera player index (default 0).
function Crabe.ImGui.DrawBox3D(cx, cy, cz, hx, hy, hz, color, label, thickness, playerId) end

--- Gives keyboard focus to the next widget (or `offset` widgets further on).
---@param offset? number
function Crabe.ImGui.SetKeyboardFocusHere(offset) end

--------------------------------------------------------------------------------
-- Crabe.Menu: In-Game ImGui Mod Menu (F5)
--------------------------------------------------------------------------------

---@class CrabeMenuItem
---@field public label string Button or display label.
---@field public action fun(): any Callback function when clicked.

---@class CrabeMenu
Crabe.Menu = {}

--- Registers a new category tab in the F5 mod menu.
---@param categoryName string Category title.
function Crabe.Menu.registerCategory(categoryName) end

--- Adds an actionable item/button to a registered category.
---@param categoryName string Category title.
---@param item CrabeMenuItem Item definition.
function Crabe.Menu.addItem(categoryName, item) end

--- Adds a toggle switch to a category.
---@param categoryName string Category title.
---@param label string Toggle label.
---@param getFn fun(): boolean Getter returning current bool state.
---@param setFn fun(state: boolean): any Setter called on toggle.
function Crabe.Menu.addToggle(categoryName, label, getFn, setFn) end

--- Adds a numerical slider to a category.
---@param categoryName string Category title.
---@param label string Slider label.
---@param getFn fun(): number Getter returning current number.
---@param setFn fun(value: number): any Setter called on change.
---@param min number Minimum value.
---@param max number Maximum value.
---@param step? number Increment step (default: 1.0).
function Crabe.Menu.addSlider(categoryName, label, getFn, setFn, min, max, step) end

--- Sets the status message displayed at the bottom of the F5 menu.
---@param message string Status text.
function Crabe.Menu.setStatus(message) end

--------------------------------------------------------------------------------
-- Crabe.Settings: Adding Options to the Game's Own Settings Screens
--------------------------------------------------------------------------------

---@class SettingsOption
---@field public id string Unique identifier for the row; also what stops it being added twice.
---@field public text string Label, or a "@Scn_..." localisation key.
---@field public widgetType "Toggle"|"Slider"|"LR_Toggle" Widget the game renders.
---@field public get? fun(): any Current value. Required by Toggle and Slider.
---@field public set? fun(value?: any): any Called when the player changes it.
---@field public tickMarks? number Slider steps, for widgetType "Slider".

---@class CrabeSettings
Crabe.Settings = {}

--- Adds an option to one of the game's settings screens, e.g. "SettingsVideo".
--- Safe to call at any time and from any Lua state: the screen table does not
--- exist when mods load, so the option is remembered and installed when that
--- screen's chunk runs. Revoked on hot reload with the rest of the mod's
--- registrations. Returns false, having logged why, instead of raising.
---@param screenName string Global name of the screen table (a Lua identifier).
---@param entry SettingsOption
---@return boolean accepted
function Crabe.Settings.addOption(screenName, entry) end

--- Options currently registered for a screen, in load order.
---@param screenName string
---@return SettingsOption[]
function Crabe.Settings.listOptions(screenName) end

--- Removes a registered option from a screen; shown on the screen's next BuildList.
---@param screenName string
---@param id string
---@return boolean removed
function Crabe.Settings.removeOption(screenName, id) end

--------------------------------------------------------------------------------
-- Crabe.VirtualReader: Character & Figurine Roster Injection
--------------------------------------------------------------------------------

---@class CharacterEntry
---@field public Name string Character identifier (e.g. "AVG_Thor", "TCW_MaceWindu").
---@field public baseCharacter? string Existing catalog name to inherit from.
---@field public sku_id? string Numeric SKU identifier.
---@field public Icon? string Path to character icon asset.
---@field public ProgressionTree? string Stem of the progression tree file.

---@class CrabeVirtualReader
Crabe.VirtualReader = {}

--- Exposes a character shipped with the game assets but hidden from the catalog.
---@param entry CharacterEntry
---@return table row Catalog row
function Crabe.VirtualReader.exposeCharacter(entry) end

--- Reskins an existing character under a new catalog entry.
---@param entry CharacterEntry
---@return table row Catalog row
function Crabe.VirtualReader.addCharacter(entry) end

--- Lists all currently registered characters.
---@return table[] characters
function Crabe.VirtualReader.listCharacters() end

--- Looks up an already-registered SKU id for name (case-insensitive) without allocating one.
---@param name string Character identifier.
---@return string? sku_id Registered SKU identifier, or nil if absent.
function Crabe.VirtualReader.findSkuForName(name) end

--- Returns the SKU id for name, allocating and registering one in the modding range if absent.
--- Use findSkuForName(name) when you only want to query already-registered names.
---@param name string Character identifier.
---@return string? sku_id Registered or newly allocated SKU identifier, or nil for empty/invalid input.
function Crabe.VirtualReader.skuForName(name) end

--------------------------------------------------------------------------------
-- Game: Guarded Engine Facade
--------------------------------------------------------------------------------

--------------------------------------------------------------------------------
-- Crabe.Gateway: The Engine's Own Figure Registry
--------------------------------------------------------------------------------
-- Event: "gatewayTagWrite" (uid, field, value) for tags added with watch = true.
-- field: "experience" | "level" | "lastPlayed" | "action" | "owner" (number) or "progression" (number[]).
-- Every call runs on the game thread: the engine announces a tag change before it returns.

---@class GatewayTagOptions
---@field experience number?
---@field level number?
---@field lastPlayed number?
---@field actionFlags number?
---@field owner number?
---@field skillBits number[]? When given, the progression is set too (IGP needs it to load a record).
---@field watch boolean? Report the game's writes to this tag as "gatewayTagWrite".

---@class Crabe.Gateway
Crabe.Gateway = {}

--- True when this build carries the bridge to the engine's registry.
---@return boolean
function Crabe.Gateway.isAvailable() end

--- UID (hex) of the virtual reader's tag for a character id: the virtual reader uses the id as UID.
---@param id number
---@return string uid
function Crabe.Gateway.uidForId(id) end

--- Character id of the virtual reader's current avatar tag.
---@return number? id Nil when none or unavailable.
function Crabe.Gateway.virtualAvatar() end

--- Adds a tag as a reader would; the game keeps a separate profile record per UID.
--- A tag added earlier on the same antenna is removed first: the engine holds one tag per antenna.
---@param uid string Tag UID in hex (up to 16 digits).
---@param characterId number Character or playset piece SKU.
---@param antenna number 0 = Player 1, 1 = Player 2, 2 = playset piece.
---@param options GatewayTagOptions?
---@return boolean added
function Crabe.Gateway.addTag(uid, characterId, antenna, options) end

--- Removes a tag by UID, whether added here or by the virtual reader.
---@param uid string
---@return boolean removed
function Crabe.Gateway.removeTag(uid) end

---@class Game
Game = {}

--- Registers a per-frame callback running at ~60 Hz on the script thread.
---@param fn fun(dt: number): any
function Game.onTick(fn) end

--- Registers a death watcher callback firing on character death.
---@param playerId number Player ID to watch.
---@param fn fun(playerId: number): any Callback.
function Game.onDeath(playerId, fn) end

--- Queries whether a character is currently dead.
---@param playerId number
---@return boolean isDead
function Game.IsCharacterDead(playerId) end

--- Returns the local player entity pointer or index if available.
---@return number? player
function Game.GetLocalPlayer() end

--- Sets the health value of a player entity.
---@param player number
---@param health number
function Game.SetPlayerHealth(player, health) end

--- Sets an actor's movement speed multiplier; 1.0 is normal and 20.0 the ceiling. Scales only that actor, not the game clock.
---@param handle number Actor handle, e.g. from Game.GetAvatarHandle().
---@param factor number
---@return boolean applied
function Game.SetActorSpeedScale(handle, factor) end

--- Returns an actor's movement speed multiplier, or nil when it cannot be read.
---@param handle number
---@return number? factor
function Game.ActorSpeedScale(handle) end

--- Sets the current avatar to an absolute level from 0 to 20, down as well as up. Experience is untouched.
---@param level number
---@param playerId number? Defaults to the host player.
---@return number? level The level the game reports afterwards.
function Game.SetAvatarLevel(level, playerId) end

--- Returns the unspent skill points of the avatar, or nil when the skill tree data is unavailable.
---@param playerId number?
---@return number? points
function Game.GetSkillPoints(playerId) end

--- Refunds every skill the avatar bought, free. The game allows two refunds per figure.
---@param playerId number?
---@return boolean ok
function Game.RespecAvatar(playerId) end

--- Returns true when the Play Set has a saved game the engine can resume.
---@param playset string Play Set name, e.g. "InsideOut" or "Empire".
---@return boolean
function Game.CanContinuePlayset(playset) end

--- Resumes the Play Set's saved game where it was saved, skipping the character screen. The engine picks the zone itself.
---@param playset string
---@param zone string? Ignored by the engine; kept for the call's shape.
---@return string playset
function Game.ContinuePlayset(playset, zone) end

--- Returns the actor handle of the player's avatar.
---@param playerId number? Defaults to the host player.
---@return number handle
function Game.GetAvatarHandle(playerId) end

--- Returns the world position of an actor, or nil when it cannot be read.
---@param handle number
---@return number? x
---@return number? y
---@return number? z
function Game.ActorPosition(handle) end

--- Moves an actor to x, y, z, keeping its facing.
---@param handle number
---@param x number
---@param y number
---@param z number
---@return boolean placed
function Game.PlaceActor(handle, x, y, z) end

--- Creates an actor from an engine parameter string (e.g. "ActorName=..." or "DNAFile=...") at x, y, z.
---@param parameters string
---@param x number
---@param y number
---@param z number
---@param heading? number Facing angle in radians (default 0).
---@return number? handle
function Game.CreateActor(parameters, x, y, z, heading) end

--- Kills and removes an actor via the engine Kill Script VM native.
---@param handle number Actor handle.
---@param damageType? number Damage type 0..15 (default 15 bypasses invincibility and drops).
---@return boolean killed
function Game.KillActor(handle, damageType) end

--- Sets or clears a named ActorState bit on an actor, such as "Unkillable" or "NotEnemyPerceivable".
---@param handle number
---@param state string
---@param on boolean
---@return boolean applied
function Game.SetActorState(handle, state, on) end

--- Reports whether an actor carries a named ActorState bit.
---@param handle number
---@param state string
---@return boolean? has nil when it cannot be read.
function Game.ActorHasState(handle, state) end

--- Returns true if the player's avatar is currently alive.
---@param playerId number?
---@return boolean
function Game.IsAvatarAlive(playerId) end

--- Returns true if the avatar figure is marked dead in game state.
---@param playerId number?
---@param sku number? Defaults to the current avatar.
---@return boolean
function Game.IsAvatarDead(playerId, sku) end

--- Clears the stored death record of a figure.
---@param playerId number?
---@param sku number?
---@return number sku
function Game.ClearDeathInfo(playerId, sku) end

--- Respawns the avatar at the last checkpoint.
---@param playerId number?
---@param sku number?
---@return number sku
function Game.CheckpointRespawn(playerId, sku) end

--- Clears the death record and reloads the character model.
---@param playerId number?
---@param sku number?
---@return number sku
function Game.ReviveAvatar(playerId, sku) end

--- Returns the Sparks balance of the host player.
---@return number
function Game.GetSparks() end

--- Adds an item to the inventory; "Items.money" adds Sparks.
---@param id string
---@param amount number? Defaults to 1.
---@return number amount
function Game.AddToInventory(id, amount) end

--- Removes currency from the inventory. The game ignores a removal larger than the balance.
---@param id string Only currency such as "Items.money".
---@param amount number? Defaults to 1.
---@return number amount
function Game.RemoveFromInventory(id, amount) end

--- Returns the level of the avatar, 0 to 20.
---@param sku number? Defaults to the current avatar.
---@param playerId number?
---@return number level
function Game.GetAvatarLevel(sku, playerId) end

--- Raises the avatar by one level.
---@param playerId number?
---@param sku number?
---@param route string? "players" (default) or "skilltree".
---@return number sku
function Game.LevelUpAvatar(playerId, sku, route) end

--- Loads a world by zone name. Called inside a loaded world it keeps Play Set progress; from the front end it starts the zone without a save.
---@param levelName string
---@param force boolean? Skip the game's own check that it allows the transition.
---@return string levelName
function Game.LoadLevel(levelName, force) end

--- Returns the name of the current world (the master zone).
---@return string
function Game.CurrentWorld() end

--- Returns the name of the zone the player is in.
---@param playerId number?
---@return string
function Game.CurrentZone(playerId) end

--- Reads string metadata of a zone, such as "PlaysetProperties" or "SaveZoneOverride".
---@param key string
---@param zone string? Defaults to the current zone.
---@return string?
function Game.ZoneString(key, zone) end

--- Changes the active player avatar to the specified SKU ID.
---@param skuId number
function Avatar_ChangeAvatar(skuId) end

--------------------------------------------------------------------------------
-- World Lights & Sky Blending (src/api/33_lights.lua)
--------------------------------------------------------------------------------

---@class LightInfo
---@field public intensity number Current light intensity.
---@field public r number Diffuse red channel (sRGB by default, linear if requested).
---@field public g number Diffuse green channel (sRGB by default, linear if requested).
---@field public b number Diffuse blue channel (sRGB by default, linear if requested).
---@field public falloff number Light falloff radius.
---@field public vtableRva number Verified Renderer::Light vtable RVA.

---@class LightPresetEntry
---@field public intensity? number
---@field public color? number[] RGB array { r, g, b }
---@field public falloff? number
---@field public linear? boolean When true, color values are already in linear space.

---@class SkyBlendOptions
---@field public from? number Starting blend weight (0..1, default 0).
---@field public target? number Target blend weight (0..1, default 1).
---@field public swapAtEnd? boolean Call Game.LoadSkyDome at completion.
---@field public onComplete? fun(ok: boolean, realmName: string) Completion callback.

--- Sets the intensity of a named world light without reloading the map.
---@param name string World node name of the light.
---@param intensity number New intensity value.
---@return boolean ok
function Game.SetWorldPointLightIntensity(name, intensity) end

--- Sets the diffuse RGB color of a named world light.
---@param name string World node name of the light.
---@param r number Red (0..1 sRGB by default).
---@param g number Green (0..1 sRGB by default).
---@param b number Blue (0..1 sRGB by default).
---@param isLinear? boolean When true, bypasses sRGB-to-linear conversion.
---@return boolean ok
function Game.SetWorldLightColor(name, r, g, b, isLinear) end

--- Sets the falloff radius of a named world light.
---@param name string World node name of the light.
---@param radius number Non-negative falloff radius.
---@return boolean ok
function Game.SetWorldLightFalloff(name, radius) end

--- Reads intensity, RGB color, falloff radius, and vtable RVA of a named world light.
---@param name string World node name of the light.
---@param asLinear? boolean When true, returns color channels in linear space.
---@return LightInfo? info
function Game.GetWorldLightInfo(name, asLinear) end

--- Applies a batch preset of light settings keyed by node name.
---@param preset table<string, number|LightPresetEntry>
---@return number applied Count of successfully updated lights.
---@return string[] failed Sorted list of light names that could not be updated.
function Game.ApplyLightPreset(preset) end

--- Sets the intensity of every active world light matching pattern (name prefix, optional trailing '*').
---@param pattern string Name prefix, optionally ending with '*' (e.g. "StreetLamp_*").
---@param intensity number New intensity value.
---@return number changed Number of lights updated.
function Game.SetWorldLightGroupIntensity(pattern, intensity) end

--- Sets the diffuse RGB color of every active world light matching pattern.
---@param pattern string Name prefix, optionally ending with '*' (e.g. "StreetLamp_*").
---@param r number Red (0..1 sRGB by default).
---@param g number Green (0..1 sRGB by default).
---@param b number Blue (0..1 sRGB by default).
---@param isLinear? boolean When true, bypasses sRGB-to-linear conversion.
---@return number changed Number of lights updated.
function Game.SetWorldLightGroupColor(pattern, r, g, b, isLinear) end

--- Sets the falloff radius of every active world light matching pattern.
---@param pattern string Name prefix, optionally ending with '*' (e.g. "StreetLamp_*").
---@param radius number Non-negative falloff radius.
---@return number changed Number of lights updated.
function Game.SetWorldLightGroupFalloff(pattern, radius) end

--- Sets a constant level across every sample of a 0-based LightBehaviors.lua behavior.
--- Affects every light in the world that references that behavior.
---@param behaviorIndex integer 0-based behavior index in LightingMgr::m_behaviorOffsets.
---@param level number Brightness level (0 = off, 100 = full; clamped to [0..100]).
---@return boolean ok
function Game.SetLightBehaviorLevel(behaviorIndex, level) end

--------------------------------------------------------------------------------
-- Play Menu Worlds (src/api/40_playmenu.lua)
--------------------------------------------------------------------------------

---@class PlayMenuWorldOptions
---@field public filter? string worldFilter bucket to inject into (default "Play"; "*" for all).
---@field public icon? string Optional icon asset name (e.g. "MenuIcon_ToyBox").
---@field public playsetFilter? string Filter passed to SaveLoad_SetPlaysetFilter (default "ToyBox").
---@field public onSelect? fun(screen: table, row: table) Optional custom selection handler.

---@class PlayMenuEntrySpec
---@field public id string Unique entry identifier.
---@field public text string Display label shown in the menu.
---@field public icon? string Optional icon asset name.
---@field public filter? string worldFilter bucket to inject into (default "Play"; "*" for all).
---@field public onSelect fun(screen: table, row: table) Selection callback.

---@class PlayMenuWorldInfo
---@field public id string Internal row identifier.
---@field public world? string Level name passed to HandleWorldSelect (nil for custom buttons).
---@field public label string Display label.
---@field public filter string Target worldFilter bucket.
---@field public icon? string Icon asset name.
---@field public playsetFilter? string Playset filter passed on selection.

--- Adds a custom world row to PlaysetListWin32 (Play menu by default).
---@param worldName string Level name to pass to HandleWorldSelect.
---@param displayName? string Display label (defaults to worldName; raw text, no "@" prefix needed).
---@param options? PlayMenuWorldOptions
---@return boolean ok
function Game.AddPlayMenuWorld(worldName, displayName, options) end

--- Adds a custom action button to PlaysetListWin32.
---@param spec PlayMenuEntrySpec
---@return boolean ok
function Game.AddPlayMenuEntry(spec) end

--- Removes a previously added Play menu world or entry by name/id.
---@param worldName string World name or entry id.
---@param filter? string Optional worldFilter scope; when omitted, removes across all filters.
---@return boolean removed
function Game.RemovePlayMenuWorld(worldName, filter) end

--- Removes all custom Play menu worlds and entries.
function Game.ClearPlayMenuWorlds() end

--- Lists registered Play menu worlds and entries, optionally filtered by worldFilter.
---@param filter? string Optional worldFilter to match.
---@return PlayMenuWorldInfo[] entries
function Game.ListPlayMenuWorlds(filter) end

--------------------------------------------------------------------------------
-- Game Menu Buttons & Submenus (src/api/41_menus.lua)
--------------------------------------------------------------------------------

---@class MenuButtonSpec
---@field public id string Unique row id (prefix it with your mod name).
---@field public text string Raw label, or a "@Scn_..." localisation key.
---@field public icon? string Icon asset name, e.g. "MenuIcon_Options".
---@field public after? string Id of the game row to insert after (default: end of list).
---@field public onSelect? fun(screen: table, row: table) Button handler. The screen is the game menu (e.g. screen:CleanupOnCancel() closes the pause menu).
---@field public items? MenuButtonSpec[]|fun(screen: table): MenuButtonSpec[] Makes the row a submenu; a function is called each time it opens.
---@field public choices? string[] Makes the row an LR_Toggle; needs get and set.
---@field public get? fun(screen: table, id: string): integer Current 1-based choice index.
---@field public set? fun(screen: table, id: string, index: integer) Called when LEFT/RIGHT moves the choice.

--- Adds a button, a choice row or a submenu to any game list menu with a BuildList
--- (e.g. "PauseMenu", "InGameSettingsMenu", "SettingsVideo"). A submenu replaces the
--- list in place and gets a Back row; cancel goes back one level. Revoked on hot reload.
---@param screenName string Global name of the screen class.
---@param spec MenuButtonSpec
---@return boolean accepted
function Game.AddMenuButton(screenName, spec) end

--- Game.AddMenuButton("PauseMenu", spec), placed after Options unless spec.after says otherwise.
---@param spec MenuButtonSpec
---@return boolean accepted
function Game.AddPauseMenuButton(spec) end

--- Game.AddMenuButton("InGameSettingsMenu", spec): the Options menu in game and on the title screen.
---@param spec MenuButtonSpec
---@return boolean accepted
function Game.AddSettingsMenuButton(spec) end

--- Removes a row added with Game.AddMenuButton; the menu shows it on its next build.
---@param screenName string
---@param id string
---@return boolean removed
function Game.RemoveMenuButton(screenName, id) end

---@class StoreItemSpec
---@field public id string Item id, unique within its page.
---@field public name string Label shown on the store button (raw text).
---@field public cost? number Spark cost, >= 0 (default 0 = free).
---@field public icon? string Game icon name resolved as "ui/icons/<name>" (default "TS_Crate_Decoration").
---@field public description? string Text shown in the details panel.
---@field public onBuy? fun(playerId: integer, itemId: string) Called once after a successful purchase.
---@field public owned? fun(playerId: integer): boolean Ownership source; without it purchases only last for the session.
---@field public locked? fun(playerId: integer): boolean Shows the item as locked (cannot be bought).

---@class StorePageSpec
---@field public id string Page id (prefix it with your mod name).
---@field public title string Label of the page button.
---@field public icon? string Game icon name of the page button.
---@field public description? string Text shown for the page button.
---@field public parent? string "IN3_ToyStore_Top" (default, store root) or another store page id.
---@field public items? StoreItemSpec[]

--- Adds (or replaces) a page in the Toy Box store (Game.OpenToyTree). Buying charges
--- sparks, marks the item owned and calls onBuy. Revoked on hot reload.
---@param spec StorePageSpec
---@return boolean accepted
function Game.AddStorePage(spec) end

--- Removes a store page added with Game.AddStorePage.
---@param id string
---@return boolean removed
function Game.RemoveStorePage(id) end

--- True when this player bought the item this session, or when its owned() callback says so.
---@param pageId string
---@param itemId string
---@param playerId? integer
---@return boolean
function Game.IsStoreItemOwned(pageId, itemId, playerId) end

--- Sets the blend weight (0..1) of a sky realm without clearing other realms.
---@param realmName string Realm name under realms/.
---@param weight number Blend weight clamped to [0..1].
---@return boolean ok
function Game.SetSkyBlend(realmName, weight) end

--- Cancels any active Game.BlendToSky transition.
function Game.CancelSkyBlend() end

--- Smoothly blends a sky realm weight over duration seconds.
---@param realmName string Realm name under realms/.
---@param duration number Duration in seconds.
---@param options? SkyBlendOptions|fun(ok: boolean, realmName: string)
---@return boolean ok
function Game.BlendToSky(realmName, duration, options) end

--------------------------------------------------------------------------------
-- WorldToScreen & Map Debug Overlay (src/api/26_camera.lua, src/api/37_debug.lua)
--------------------------------------------------------------------------------

--- Projects a 3D world point to normalized screen coordinates (u, v in [0..1]).
---@param x number
---@param y number
---@param z number
---@param playerId? number
---@return number? u
---@return number? v
---@return boolean? visible
---@return number? depth
function Crabe.Camera.WorldToScreenNormalized(x, y, z, playerId) end

--- Projects a 3D world point to screen pixel coordinates using Crabe.ImGui.GetDisplaySize().
---@param x number
---@param y number
---@param z number
---@param playerId? number
---@return number? sx
---@return number? sy
---@return boolean? visible
---@return number? depth
function Crabe.Camera.WorldToScreen(x, y, z, playerId) end

---@class DebugWaypoint
---@field public name string
---@field public x number
---@field public y number
---@field public z number
---@field public world string
---@field public zone string

---@class DebugInspectorProvider
---@field public title? string
---@field public drawPanel? fun()
---@field public drawOverlay? fun()

---@class CrabeDebug
Crabe.Debug = {}

---@param enabled boolean
---@return boolean
function Crabe.Debug.SetOverlayEnabled(enabled) end

---@return boolean
function Crabe.Debug.IsOverlayEnabled() end

---@param open boolean
---@return boolean
function Crabe.Debug.SetPanelOpen(open) end

---@return boolean
function Crabe.Debug.IsPanelOpen() end

---@param name string
---@param x? number
---@param y? number
---@param z? number
---@return boolean ok
---@return DebugWaypoint|string result
function Crabe.Debug.SaveWaypoint(name, x, y, z) end

---@param name string
---@return boolean removed
function Crabe.Debug.RemoveWaypoint(name) end

---@return DebugWaypoint[]
function Crabe.Debug.ListWaypoints() end

---@param name string
---@param playerId? number
---@return boolean ok
---@return string? err
function Crabe.Debug.TeleportToWaypoint(name, playerId) end

---@param name string
---@param intensity? number
---@param falloff? number
---@return table
function Crabe.Debug.AddLightWatch(name, intensity, falloff) end

---@param name string
---@return boolean
function Crabe.Debug.RemoveLightWatch(name) end

---@return table[]
function Crabe.Debug.ListLightWatches() end

---@param id string
---@param provider DebugInspectorProvider
---@return DebugInspectorProvider
function Crabe.Debug.RegisterInspector(id, provider) end

---@param x number
---@param y number
---@param z number
---@param label? string
---@param color? number
---@return boolean
function Crabe.Debug.DrawMarker(x, y, z, label, color) end

---@param cx number
---@param cy number
---@param cz number
---@param radius number
---@param color? number
---@param segments? number
---@param label? string
---@return number linesDrawn
function Crabe.Debug.DrawSphereWireframe(cx, cy, cz, radius, color, segments, label) end

---@param cx number
---@param cy number
---@param cz number
---@param hx number
---@param hy number
---@param hz number
---@param color? number
---@param label? string
---@return number linesDrawn
function Crabe.Debug.DrawBoxWireframe(cx, cy, cz, hx, hy, hz, color, label) end

function Crabe.Debug.Draw() end

---@return boolean
function Crabe.Debug.InstallMenu() end

--------------------------------------------------------------------------------
-- Zone Triggers & Transitions (src/api/34_zones.lua)
--------------------------------------------------------------------------------

---@class ZoneActionDef
---@field public fade? number|{ duration?: number, color?: number }
---@field public teleport? number[]|{ x: number, y: number, z: number }
---@field public sky? string|{ realm: string, blend?: number }
---@field public lights? table<string, number|LightPresetEntry>
---@field public level? string Target level name for cross-scene Game.LoadLevel transition.
---@field public message? string Optional Game.ShowMessage text.
---@field public callback? fun(trigger: table, x: number, y: number, z: number)

---@class ZoneTriggerDef
---@field public name string Unique trigger name.
---@field public pos number[]|{ x: number, y: number, z: number }
---@field public radius? number Sphere trigger radius (default 3.0).
---@field public box? { hx?: number, hy?: number, hz?: number, x?: number, y?: number, z?: number }|number[]
---@field public once? boolean Fire only once.
---@field public cooldown? number Minimum seconds between activations.
---@field public enabled? boolean Default true.
---@field public color? number Packed 0xAABBGGRR wireframe color.
---@field public onEnter? ZoneActionDef|fun(trigger: table, x: number, y: number, z: number)
---@field public onExit? ZoneActionDef|fun(trigger: table, x: number, y: number, z: number)

---@param def ZoneTriggerDef
---@return table trigger
function Game.AddZoneTrigger(def) end

---@param name string
---@return boolean removed
function Game.RemoveZoneTrigger(name) end

---@param name string
---@param enabled boolean
---@return boolean ok
function Game.SetZoneTriggerEnabled(name, enabled) end

function Game.ClearZoneTriggers() end

---@return table[]
function Game.ListZoneTriggers() end

---@param targetPos number[]|{ x: number, y: number, z: number }
---@param options? ZoneActionDef
---@return boolean ok
function Game.TeleportWithFade(targetPos, options) end

--------------------------------------------------------------------------------
-- Navigation, NavMesh & Patrols (src/api/35_navigation.lua)
--------------------------------------------------------------------------------

---@class MoveActorOptions
---@field public speed? number Optional movement speed.
---@field public useNavMesh? boolean Prefer NavMesh when available (default true).
---@field public radius? number NavMesh agent radius.
---@field public goalRange? number NavMesh goal range.
---@field public mode? "locomotion"|"path"|"waypoint" Preferred fallback mode.

---@class PatrolOptions
---@field public loop? boolean Loop back to waypoint 1 (default true).
---@field public speed? number Movement speed.
---@field public arrivalRadius? number Arrival tolerance (default 2.0).
---@field public wait? number Seconds to pause at each waypoint.
---@field public useNavMesh? boolean Prefer NavMesh when available.
---@field public mode? "locomotion"|"path"|"waypoint"
---@field public onReach? fun(handle: number, index: number, waypoint: { x: number, y: number, z: number })
---@field public onComplete? fun(handle: number)

---@param handle number
---@return boolean
function Game.NavMeshActivate(handle) end

---@param handle number
---@return boolean
function Game.NavMeshDeactivate(handle) end

---@param handle number
---@return boolean
function Game.HasNavMesh(handle) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@return number? rx, number? ry, number? rz
function Game.NavMeshFindNearestSafePos(handle, x, y, z) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@return boolean onMesh
function Game.NavMeshGetPointOnMesh(handle, x, y, z) end

--- Projects (x, y, z) onto the NavMesh and returns the snapped world coordinates, or nil.
---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@return number? rx, number? ry, number? rz
function Game.NavMeshGetPointOnMeshY(handle, x, y, z) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@return boolean
function Game.NavMeshTestPointOnMesh(handle, x, y, z) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@return boolean
function Game.NavMeshSetDestination(handle, x, y, z) end

---@param handle number
---@return boolean
function Game.NavMeshClearDestination(handle) end

---@param handle number
---@return boolean
function Game.NavMeshClearPath(handle) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@param radius? number
---@return boolean
function Game.NavMeshCreateObstruction(handle, x, y, z, radius) end

---@param handle number
---@param radius number
---@return boolean
function Game.NavMeshSetRadius(handle, radius) end

---@param handle number
---@param range number
---@return boolean
function Game.NavMeshSetGoalRange(handle, range) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@param speed? number
---@return boolean
function Game.MoveToPoint(handle, x, y, z, speed) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@param speed? number
---@return boolean
function Game.LocomotionMoveToPoint(handle, x, y, z, speed) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@return boolean
function Game.PathFollowingStartMoveTo(handle, x, y, z) end

---@param handle number
---@return boolean
function Game.PathFollowingStopMoveTo(handle) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@return boolean
function Game.MovementSetWaypoint(handle, x, y, z) end

---@param handle number
---@param speed number
---@return boolean
function Game.MovementSetWaypointSpeed(handle, speed) end

---@param handle number
---@param x number|table
---@param y? number
---@param z? number
---@param opts? MoveActorOptions
---@return boolean ok, string mode
function Game.MoveActorTo(handle, x, y, z, opts) end

---@param handle number
---@param waypoints table[]
---@param opts? PatrolOptions
---@return table patrol
function Game.StartPatrol(handle, waypoints, opts) end

---@param handle number
---@return boolean removed
function Game.StopPatrol(handle) end

---@return table[]
function Game.ListPatrols() end

--------------------------------------------------------------------------------
-- Particles/VFX, Combat/EnvInfo/Splines & Event Director (src/api/36_events_director.lua)
--------------------------------------------------------------------------------

---@class WorldEventContext
---@field public event table
---@field public spawn fun(parameters: string, x?: number, y?: number, z?: number, heading?: number): any
---@field public spawnParticle fun(effectName: string, x?: number, y?: number, z?: number): boolean, any
---@field public complete fun(): boolean
---@field public cleanup fun(): boolean

---@class WorldEventDef
---@field public name string Unique event name.
---@field public pos number[]|{ x: number, y: number, z: number }
---@field public triggerRadius? number Activation radius (default 20).
---@field public cleanupDistance? number Auto-cleanup distance when leaving area (default 3x triggerRadius).
---@field public cooldown? number Cooldown seconds after completion (default 60).
---@field public enabled? boolean Default true.
---@field public onStart? fun(ctx: WorldEventContext)
---@field public onUpdate? fun(ctx: WorldEventContext, px: number, py: number, pz: number)
---@field public onComplete? fun(ctx: WorldEventContext)
---@field public onCleanup? fun(ctx: WorldEventContext, reason: string)

---@param effectName string
---@param x number|table
---@param y? number
---@param z? number
---@return boolean ok, any handle
function Game.SpawnParticle(effectName, x, y, z) end

--- Spawns a persistent particle emitter via ParticleEmitter_Create and returns its handle for Game.DestroyParticle.
---@param effectName string
---@param x number|table
---@param y? number
---@param z? number
---@return boolean ok, number? emitterHandle
function Game.SpawnParticleEmitter(effectName, x, y, z) end

---@param effectName string
---@param handle number
---@return boolean ok, any handle
function Game.SpawnParticleOnActor(effectName, handle) end

---@param emitterHandle number
---@return boolean
function Game.DestroyParticle(emitterHandle) end

---@param effectName string
---@param ... any
---@return boolean
function Game.TriggerUIParticle(effectName, ...) end

---@param handle number
---@return boolean
function Game.AddGlobalEnemy(handle) end

---@param handle number
---@return boolean
function Game.RemoveGlobalEnemy(handle) end

---@param teamId any
---@param message string
---@param ... any
---@return boolean
function Game.SendMessageToTeam(teamId, message, ...) end

---@param handle number
---@param groupName string
---@return boolean
function Game.AddActorToGroup(handle, groupName) end

---@param originHandle number
---@param groupName string
---@param maxDist? number
---@return any
function Game.FindClosestMatchingActor(originHandle, groupName, maxDist) end

---@param groupName string
---@return any
function Game.FindRandomActorInGroup(groupName) end

---@param splineHandle number
---@param distance number
---@return number? x, number? y, number? z
function Game.GetSplinePoint(splineHandle, distance) end

---@param splineHandle number
---@return string? name
function Game.GetSplineName(splineHandle) end

---@param def WorldEventDef
---@return table event
function Game.RegisterWorldEvent(def) end

---@param name string
---@return boolean removed
function Game.UnregisterWorldEvent(name) end

function Game.ClearWorldEvents() end

---@return table[]
function Game.ListWorldEvents() end

---@param name string
---@return boolean
function Game.StartWorldEvent(name) end

---@param name string
---@return boolean
function Game.CompleteWorldEvent(name) end

---@param name string
---@return boolean
function Game.ResetWorldEvent(name) end

--------------------------------------------------------------------------------
-- Crowd & Pedestrian Streaming (src/api/38_crowd.lua)
--------------------------------------------------------------------------------

---@class CrowdGroupDef
---@field public name string Unique crowd group name.
---@field public model? string Single engine actor parameter string (e.g. "DNAFile=...").
---@field public models? string[] List of actor parameter strings cycled across agents.
---@field public routes? table[][] List of waypoint routes ({ {x, y, z}, ... }).
---@field public waypoints? table[] Single route shorthand.
---@field public count? number Virtual pedestrian count (defaults to #routes).
---@field public maxActive? number Per-group active handle cap.
---@field public spawnRadius? number Streaming activation radius (default 65).
---@field public despawnRadius? number Streaming recycle radius (default 85).
---@field public speed? number Walking speed in world units/s (default 2.8).
---@field public arrivalRadius? number Waypoint arrival tolerance (default 1.8).
---@field public wait? number Pause seconds at each waypoint (default 0).
---@field public loop? boolean Loop routes (default true).
---@field public useNavMesh? boolean Prefer NavMesh movement when available (default false).
---@field public mode? "locomotion"|"path"|"waypoint" Movement backend (default "locomotion").
---@field public updatesPerTick? number Time-sliced virtual agent budget per tick (default 8).
---@field public enabled? boolean Default true.

---@class CrowdStats
---@field public groups number Number of registered crowd groups.
---@field public virtual number Total virtual pedestrian count.
---@field public active number Currently spawned active pedestrian handles.
---@field public spawned number Cumulative handles created via Game.CreateActor.
---@field public recycled number Cumulative handle reuses from free pools.
---@field public maxGlobalActive number Global active actor cap across all crowd groups.

--- Registers a distance-streamed pedestrian crowd group with handle pooling and time-sliced updates.
---@param def CrowdGroupDef
---@return table group
function Game.RegisterCrowdGroup(def) end

--- Despawns all active and pooled actors for a crowd group and removes it.
---@param name string
---@return boolean removed
function Game.RemoveCrowdGroup(name) end

--- Removes all registered crowd groups.
function Game.ClearCrowdGroups() end

--- Returns all registered crowd groups in registration order.
---@return table[] groups
function Game.ListCrowdGroups() end

--- Sets the global maximum number of simultaneously active crowd actors (default 30).
---@param limit number
---@return number appliedLimit
function Game.SetCrowdMaxActive(limit) end

--- Returns aggregate virtual, active, spawned, and recycled counters across all crowd groups.
---@return CrowdStats stats
function Game.GetCrowdStats() end

--------------------------------------------------------------------------------
-- Vehicle & City Traffic Lanes (src/api/39_traffic.lua)
--------------------------------------------------------------------------------

---@class TrafficLaneDef
---@field public name string Unique traffic lane group name.
---@field public model? string Single vehicle actor parameter string (e.g. "ActorName=...").
---@field public models? string[] List of vehicle actor parameter strings cycled across slots.
---@field public lanes? table[][] List of lane polylines ({ {x, y, z}, ... }).
---@field public waypoints? table[] Single lane polyline shorthand.
---@field public count? number Virtual vehicle count (defaults to #lanes).
---@field public maxActive? number Per-lane active vehicle cap.
---@field public spawnRadius? number Streaming activation radius (default 90).
---@field public despawnRadius? number Streaming recycle radius (default 115).
---@field public speed? number Cruising speed in world units/s (default 8.0).
---@field public arrivalRadius? number Waypoint tolerance when smoothTurns is disabled (default 3.0).
---@field public loop? boolean Closed road loop (default true).
---@field public driveMode? "kinematic"|"velocity" Placement mode (default "kinematic").
---@field public yawOffset? number Model heading offset in radians (default 0).
---@field public smoothTurns? boolean Enable C1 quadratic Bezier corner fillets (default true).
---@field public cornerRadius? number Max Bezier fillet radius at road bends (default 4.5).
---@field public cornerSegments? number Tessellation segments per corner fillet (default 6).
---@field public cornerSlowdown? number Fractional speed reduction in tight corners (default 0.35).
---@field public turnRate? number Max yaw steering rate in rad/s (default pi).
---@field public updatesPerTick? number Time-sliced virtual vehicle budget per tick (default 8).
---@field public enabled? boolean Default true.

---@class TrafficStats
---@field public lanes number Number of registered traffic lanes.
---@field public virtual number Total virtual vehicles across all lanes.
---@field public active number Currently spawned active vehicle handles.
---@field public spawned number Cumulative vehicle handles created.
---@field public recycled number Cumulative vehicle handle reuses from free pools.
---@field public maxGlobalActive number Global active vehicle cap across all lanes.

--- Registers a distance-streamed vehicle traffic lane with smooth Bezier cornering and pooling.
---@param def TrafficLaneDef
---@return table lane
function Game.RegisterTrafficLane(def) end

--- Despawns/recycles all active and pooled vehicles for a lane and removes it.
---@param name string
---@return boolean removed
function Game.RemoveTrafficLane(name) end

--- Pauses or resumes a registered traffic lane.
---@param name string
---@param enabled boolean
---@return boolean ok
function Game.SetTrafficLaneEnabled(name, enabled) end

--- Releases all currently active lane vehicles back into their lane pools.
---@return number recycledCount
function Game.RecycleAllTraffic() end

--- Removes all registered traffic lanes.
function Game.ClearTrafficLanes() end

--- Returns all registered traffic lanes in registration order.
---@return table[] lanes
function Game.ListTrafficLanes() end

--- Sets the global maximum number of simultaneously active traffic vehicles (default 16).
---@param limit number
---@return number appliedLimit
function Game.SetTrafficMaxActive(limit) end

--- Returns aggregate virtual, active, spawned, and recycled counters across all traffic lanes.
---@return TrafficStats stats
function Game.GetTrafficStats() end

--- Recycles a native TrafficQuarterback actor via TrafficActor_Recycle.
---@param handle number
---@return boolean ok
function Game.TrafficRecycleActor(handle) end

--- Returns the vehicle actor handle currently driven by driverHandle, or nil.
---@param driverHandle number
---@return number? vehicleHandle
function Game.GetVehicleFromDriver(driverHandle) end

--- Returns the current driver actor handle of vehicleHandle, or nil.
---@param vehicleHandle number
---@return number? driverHandle
function Game.GetVehicleDriver(vehicleHandle) end

--- Enables or disables a BulletVehicle actor.
---@param vehicleHandle number
---@param enabled boolean
---@return boolean ok
function Game.SetVehicleEnabled(vehicleHandle, enabled) end

--- Applies a BulletVehicle_ForcePull impulse/factor to a vehicle actor.
---@param vehicleHandle number
---@param force? number Default 1.0.
---@return boolean ok
function Game.VehicleForcePull(vehicleHandle, force) end

--- Returns the forward unit vector of a vehicle actor, or nil.
---@param vehicleHandle number
---@return number? x, number? y, number? z
function Game.GetVehicleFwdDirection(vehicleHandle) end

--- Returns the up unit vector of a vehicle actor, or nil.
---@param vehicleHandle number
---@return number? x, number? y, number? z
function Game.GetVehicleUpDirection(vehicleHandle) end

--- Returns the current passenger count of a vehicle actor (0 when empty or invalid).
---@param vehicleHandle number
---@return number passengers
function Game.GetVehicleNumPassengers(vehicleHandle) end

--- Reports whether a vehicle actor is currently drifting.
---@param vehicleHandle number
---@return boolean drifting
function Game.IsVehicleDrifting(vehicleHandle) end

--- Starts vehicle radio/music playback for a vehicle actor.
---@param vehicleHandle number
---@return boolean ok
function Game.PlayVehicleMusic(vehicleHandle) end

--- Stops vehicle radio/music playback for a vehicle actor.
---@param vehicleHandle number
---@return boolean ok
function Game.StopVehicleMusic(vehicleHandle) end

--- Sends a named Script VM message to an actor via SendMessageToActor.
---@param msgName string Message identifier.
---@param toHandle number Target actor handle.
---@param data? number Optional integer payload (default 0).
---@return boolean ok
function Game.SendMessageToActor(msgName, toHandle, data) end

--- Sends a named Script VM message to an actor with a sender handle via SendMessageToActorFromActor.
---@param msgName string Message identifier.
---@param toHandle number Target actor handle.
---@param fromHandle number Sender actor handle.
---@param data? number Optional integer payload (default 0).
---@return boolean ok
function Game.SendMessageToActorFromActor(msgName, toHandle, fromHandle, data) end

--- Mounts an actor carrying AiAvatarDriver (playable avatars) into a vehicle's driver seat.
---@param vehicleHandle number
---@param driverHandle number
---@return boolean ok
function Game.MountDriverToVehicle(vehicleHandle, driverHandle) end

--- Force-dismounts driverHandle (or the current driver of vehicleHandle when omitted) via AiAvatarDriver ForceDismountHash (0x5D6).
---@param vehicleHandle? number
---@param driverHandle? number
---@return boolean ok
function Game.DismountDriverFromVehicle(vehicleHandle, driverHandle) end
