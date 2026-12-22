-- CrabeLoader
-- File description:
-- Worlds and zones: reading where the player is, listing levels, and moving them elsewhere.
-- A level load tears down the Lua-visible world, so anything held across one must be re-resolved.
-- Spawns nothing on arrival -- that is src/api/13_spawn.lua.
--
-- Authors: @LucasLhomme

Game = Game or {}

local Util = Crabe._util
local requireName = Util.requireName
local requireLoaderNative = Util.requireLoaderNative

-- Moves the actor to x, y, z preserving facing, returns true on success.
function Game.PlaceActor(handle, x, y, z)
    local fn = requireLoaderNative("_actorPlace", "Game.PlaceActor", "actor placement")
    if type(handle) ~= "number" or type(x) ~= "number" or type(y) ~= "number" or type(z) ~= "number" then
        error("Game.PlaceActor: expected handle, x, y, z as numbers", 2)
    end
    return fn(handle, x, y, z) == true
end

-- Returns x, y, z coordinates of the kinematic actor, or nil.
function Game.ActorPosition(handle)
    local fn = requireLoaderNative("_actorPosition", "Game.ActorPosition", "actor position")
    if type(handle) ~= "number" then
        error("Game.ActorPosition: expected an actor handle (number)", 2)
    end
    return fn(handle)
end

-- Creates an actor from engine parameter string at x, y, z facing heading.
function Game.CreateActor(parameters, x, y, z, heading)
    local fn = requireLoaderNative("_actorCreate", "Game.CreateActor", "actor creation")
    requireName(parameters, "Game.CreateActor", "parameters")
    if type(x) ~= "number" or type(y) ~= "number" or type(z) ~= "number" then
        error("Game.CreateActor: expected x, y, z as numbers", 2)
    end
    return fn(parameters, x, y, z, heading or 0)
end

-- Kills/removes an actor via the Kill Script VM native.
-- Default damageType=15 bypasses invincibility, health checks, and death drops.
function Game.KillActor(handle, damageType)
    if not Util.isValidHandle(handle) or type(Crabe._callNative) ~= "function" then
        return false
    end
    if type(Crabe._actorPosition) == "function" then
        local okP, ax = pcall(Crabe._actorPosition, handle)
        if not okP or ax == nil then
            return false
        end
    end
    local dt = damageType == nil and 15 or math.floor(tonumber(damageType) or 15)
    if dt < 0 then dt = 0 elseif dt > 15 then dt = 15 end
    local ok, res = pcall(Crabe._callNative, "Kill", handle, dt)
    return ok and res == true
end

local function requireActorStateArgs(field, caller, handle, state)
    local fn = requireLoaderNative(field, caller, "actor state")
    if type(handle) ~= "number" or type(state) ~= "string" then
        error(caller .. ": expected an actor handle and a state name", 3)
    end
    return fn
end

-- Sets or clears a named ActorState bit on an actor.
function Game.SetActorState(handle, state, on)
    return requireActorStateArgs("_actorSetState", "Game.SetActorState", handle, state)(handle, state, on ~= false) == true
end

-- Returns whether an actor carries a named ActorState bit.
function Game.ActorHasState(handle, state)
    return requireActorStateArgs("_actorTestState", "Game.ActorHasState", handle, state)(handle, state)
end

-- Sets an actor's movement speed multiplier; 1.0 is normal speed and 20.0 the ceiling.
-- Unlike the game clock it scales only this actor, so it can speed up the player alone.
function Game.SetActorSpeedScale(handle, factor)
    local fn = requireLoaderNative("_actorSetSpeedScale", "Game.SetActorSpeedScale", "actor speed")
    if type(handle) ~= "number" or type(factor) ~= "number" then
        error("Game.SetActorSpeedScale: expected an actor handle and a factor as numbers", 2)
    end
    return fn(handle, factor) == true
end

-- Returns an actor's movement speed multiplier, or nil when it cannot be read.
function Game.ActorSpeedScale(handle)
    local fn = requireLoaderNative("_actorSpeedScale", "Game.ActorSpeedScale", "actor speed")
    if type(handle) ~= "number" then
        error("Game.ActorSpeedScale: expected an actor handle (number)", 2)
    end
    return fn(handle)
end

-- Creates actors in front of the player camera, spread side by side.
function Game.SpawnActorNearPlayer(parameters, count, distance, playerId)
    count = count or 1
    distance = distance or 4
    local handle = Game.GetAvatarHandle(playerId)
    local px, py, pz = Game.ActorPosition(handle)
    if not px then
        error("Game.SpawnActorNearPlayer: the player's position cannot be read", 2)
    end
    local cx, _, cz = Crabe._cameraEye(Crabe.hostPlayer(playerId))
    if not cx then
        error("Game.SpawnActorNearPlayer: the player's camera cannot be read", 2)
    end

    local dx, dz = px - cx, pz - cz
    local length = math.sqrt(dx * dx + dz * dz)
    if length < 0.001 then dx, dz, length = 0, 1, 1 end
    dx, dz = dx / length, dz / length
    local heading = math.atan2(-dx, -dz)

    local built = 0
    for index = 1, count do
        local side = (index - (count + 1) / 2) * 1.5
        local x = px + dx * distance - dz * side
        local z = pz + dz * distance + dx * side
        if Game.CreateActor(parameters, x, py, z, heading) then built = built + 1 end
    end
    return built
end

-- Returns the current world name.
function Game.CurrentWorld()
    return Crabe.native("UI_CurrentWorldName", "Game.CurrentWorld")()
end

-- Replaces current sky and lighting with the specified realm name.
function Game.LoadSkyDome(realmName)
    requireName(realmName, "Game.LoadSkyDome", "realmName")
    return requireLoaderNative("_loadSkyDome", "Game.LoadSkyDome", "sky")(realmName) == true
end

-- Returns the zone name the player is currently in.
function Game.CurrentZone(playerId)
    return Crabe.native("UI_GetPlayerZoneName", "Game.CurrentZone")(Crabe.hostPlayer(playerId))
end

local function makeZoneReader(nativeName, caller)
    return function(key, zone)
        requireName(key, caller, "key")
        return Crabe.native(nativeName, caller)(zone or "<current>", key)
    end
end

-- Reads string, boolean, or integer metadata for the given zone, defaulting to current zone.
Game.ZoneString = makeZoneReader("UI_GetZoneMgrString", "Game.ZoneString")
Game.ZoneBool = makeZoneReader("UI_GetZoneMgrBool", "Game.ZoneBool")
Game.ZoneInt = makeZoneReader("UI_GetZoneMgrInt", "Game.ZoneInt")

-- Returns table of boolean flags describing the current world shape.
function Game.WorldKind()
    local kind = {}
    local checks = {
        playset = "UI_IsWorldAPlayset",
        userToyBox = "UI_IsWorldAUserToyBox",
        dungeon = "UI_IsCurrentWorldADungeon",
        transition = "UI_IsCurrentWorldATransition",
        tutorial = "UI_IsCurrentWorldATutorial",
        intro = "UI_IsCurrentWorldAnIntro",
        defense = "UI_IsCurrentWorldDefense",
        inSpace = "UI_IsGameInSpace",
    }

    for label, fn in pairs(checks) do
        if type(_G[fn]) == "function" then kind[label] = _G[fn]() end
    end
    return kind
end

-- Returns list of level names and count from engine level select.
function Game.ListLevels(filter, playerId)
    local csv, count = Crabe.native("UI_GetListPlayerIndx", "Game.ListLevels")(
        "Levels", filter or "", Crabe.hostPlayer(playerId))
    return Crabe.splitList(csv), count
end

-- Returns true if the engine permits transition to the level.
function Game.CanLoadLevel(levelName)
    requireName(levelName, "Game.CanLoadLevel", "levelName")
    return Crabe.native("UI_CanTransitionToLevel", "Game.CanLoadLevel")(levelName) == true
end

-- Helper to deactivate free camera before level transitions.
local function releaseFreeCam()
    local Camera = Crabe.Camera
    if Camera and type(Camera.IsFreeCamActive) == "function" and Camera.IsFreeCamActive() then
        Camera.StopFreeCam()
    end
end

-- Lock controller '0' before UI_LaunchLevel when no controller is locked yet.
-- Launching from the title screen skips initial avatar creation without it;
-- System_LockController expects the string '0', never integer 0.
local function ensureControllerLocked()
    local getLockedIndex = rawget(_G, "GetLockedControllerIndex")
    if type(getLockedIndex) == "function" then
        local ok, idx = pcall(getLockedIndex, 0)
        if ok and type(idx) == "number" and idx >= 0 then
            return
        end
    end

    local ok, lockController = pcall(Crabe.native, "System_LockController", "Game.LoadLevel")
    if ok and type(lockController) == "function" then
        pcall(lockController, "0")
    end
end

-- Emits world_unloading safely with the current world name if readable.
local function emitWorldUnloading()
    if not (Crabe.Events and Crabe.Events.emit) then
        return
    end
    local worldName = nil
    local fn = rawget(_G, "UI_CurrentWorldName")
    if type(fn) == "function" then
        local ok, name = pcall(fn)
        if ok and type(name) == "string" and name ~= "" then
            worldName = name
        end
    end
    Crabe.Events.emit("world_unloading", worldName)
end

local function leaveWorld(nativeName, caller, ...)
    emitWorldUnloading()
    releaseFreeCam()
    return Crabe.native(nativeName, caller)(...)
end

-- Launches transition to the specified level name.
function Game.LoadLevel(levelName, force)
    requireName(levelName, "Game.LoadLevel", "levelName")
    if not force and not Game.CanLoadLevel(levelName) then
        error("Game.LoadLevel: the game refuses to transition to '" .. levelName .. "'", 2)
    end

    emitWorldUnloading()
    releaseFreeCam()
    ensureControllerLocked()
    Crabe.native("UI_LaunchLevel", "Game.LoadLevel")(levelName, "world", true, true, false)
    return levelName
end

-- Returns true when the Play Set has a saved game the engine can resume.
function Game.CanContinuePlayset(playset)
    requireName(playset, "Game.CanContinuePlayset", "playset")
    return Crabe.native("UI_CanContinuePlayset", "Game.CanContinuePlayset")(playset) == true
end

-- Resumes the Play Set's saved game at the place it was saved, skipping the character screen.
-- The engine picks that zone itself, whatever zone is given; unlike Game.LoadLevel it keeps the progress.
function Game.ContinuePlayset(playset, zone)
    requireName(playset, "Game.ContinuePlayset", "playset")
    leaveWorld("UI_ContinuePlayset", "Game.ContinuePlayset", playset, zone or "", true)
    return playset
end

-- Launches front-end main menu screens.
function Game.LoadMainMenu()
    emitWorldUnloading()
    Crabe.native("UI_LaunchMainMenu", "Game.LoadMainMenu")()
end

-- Autosaves and exits current game back to main menu.
function Game.QuitToMainMenu() leaveWorld("Pause_ExitGame", "Game.QuitToMainMenu") end

-- Launches default level.
function Game.LoadDefaultLevel() leaveWorld("UI_LaunchDefaultLevel", "Game.LoadDefaultLevel") end

-- Transitions player back to the hub world.
function Game.ReturnToHub(playerId) leaveWorld("UI_ReturnToHub", "Game.ReturnToHub", Crabe.hostPlayer(playerId)) end

-- Resets the current Toy Box or Play Set.
function Game.ResetToyBox() Crabe.native("UI_ResetToyBox", "Game.ResetToyBox")() end
function Game.ResetPlayset() Crabe.native("UI_ResetPlayset", "Game.ResetPlayset")() end

-- Forces game restart and resets saved progression.
function Game.ForceStartOver()
    if type(Storage) ~= "table" or type(Storage.ForceStartOver) ~= "function" then
        error("Game.ForceStartOver: Storage.ForceStartOver is not available in this Lua state", 2)
    end
    Storage.ForceStartOver()
end
