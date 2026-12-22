-- CrabeLoader
-- File description:
-- World lighting controls and smooth sky realm blending.
-- Modifies existing Renderer::Light nodes by name via ZoneManager::FindWorldNodeByName
-- and blends sky realms without reloading the map.
--
-- Authors: @LucasLhomme

Game = Game or {}
Crabe = Crabe or {}
Crabe.Lights = Crabe.Lights or {}

local activeSkyBlend = nil
local skyBlendTickRegistered = false

-- Advances the active Game.BlendToSky transition by one tick.
-- Driven by Crabe.Mod.dispatchUpdate so mod hot-reload cannot stall it.
function Crabe.Lights._updateSkyBlend(stepDtFallback)
    local blend = activeSkyBlend
    if not blend then return end

    local dt = stepDtFallback or blend.stepDt
    if type(os) == "table" and type(os.clock) == "function" then
        local now = os.clock()
        if blend.lastTime then
            local measured = now - blend.lastTime
            if measured > 0 and measured < 1.0 then
                dt = measured
            end
        end
        blend.lastTime = now
    end

    blend.elapsed = blend.elapsed + dt
    local t = blend.duration <= 0 and 1.0 or (blend.elapsed / blend.duration)
    if t > 1.0 then t = 1.0 end

    local weight = blend.from + (blend.target - blend.from) * t
    local ok = true
    if type(Crabe._skySetBlendAmount) == "function" and blend.crc then
        ok = Crabe._skySetBlendAmount(blend.crc, weight, 1.0) == true
    else
        ok = false
    end

    if t >= 1.0 then
        local onComplete = blend.onComplete
        activeSkyBlend = nil
        if ok and blend.swapAtEnd and type(Game.LoadSkyDome) == "function" then
            Game.LoadSkyDome(blend.realmName)
        end
        if type(onComplete) == "function" then
            onComplete(ok, blend.realmName)
        end
    end
end

-- Ensures a fallback tick listener when running standalone without Crabe.Mod.dispatchUpdate.
local function ensureSkyBlendTick()
    if Crabe.Mod and type(Crabe.Mod.dispatchUpdate) == "function" then return end
    if skyBlendTickRegistered then return end
    if type(Game.onTick) ~= "function" then return end
    skyBlendTickRegistered = true

    Game.onTick(function(dt)
        Crabe.Lights._updateSkyBlend(dt)
    end)
end

-- Sets the intensity of a named world light (PointLight, SpotLight, DirectionalLight, etc.).
function Game.SetWorldPointLightIntensity(name, intensity)
    if type(name) ~= "string" or name == "" then
        error("Game.SetWorldPointLightIntensity: name must be a non-empty string", 2)
    end
    if type(intensity) ~= "number" then
        error("Game.SetWorldPointLightIntensity: intensity must be a number", 2)
    end
    if type(Crabe._lightSetIntensity) ~= "function" then
        error("Game.SetWorldPointLightIntensity: this loader has no light control native", 2)
    end
    return Crabe._lightSetIntensity(name, intensity) == true
end

-- Sets the diffuse RGB color of a named world light.
-- Expects sRGB floats in [0..1] by default; pass isLinear=true to bypass sRGB conversion.
function Game.SetWorldLightColor(name, r, g, b, isLinear)
    if type(name) ~= "string" or name == "" then
        error("Game.SetWorldLightColor: name must be a non-empty string", 2)
    end
    if type(r) ~= "number" or type(g) ~= "number" or type(b) ~= "number" then
        error("Game.SetWorldLightColor: r, g, b must be numbers", 2)
    end
    if type(Crabe._lightSetColor) ~= "function" then
        error("Game.SetWorldLightColor: this loader has no light control native", 2)
    end
    return Crabe._lightSetColor(name, r, g, b, isLinear == true) == true
end

-- Sets the falloff radius of a named world light.
function Game.SetWorldLightFalloff(name, radius)
    if type(name) ~= "string" or name == "" then
        error("Game.SetWorldLightFalloff: name must be a non-empty string", 2)
    end
    if type(radius) ~= "number" or radius < 0 then
        error("Game.SetWorldLightFalloff: radius must be a non-negative number", 2)
    end
    if type(Crabe._lightSetFalloffRadius) ~= "function" then
        error("Game.SetWorldLightFalloff: this loader has no light control native", 2)
    end
    return Crabe._lightSetFalloffRadius(name, radius) == true
end

-- Reads current intensity, RGB color, falloff radius, and vtable RVA of a named world light.
function Game.GetWorldLightInfo(name, asLinear)
    if type(name) ~= "string" or name == "" then
        error("Game.GetWorldLightInfo: name must be a non-empty string", 2)
    end
    if type(Crabe._lightGetInfo) ~= "function" then
        error("Game.GetWorldLightInfo: this loader has no light control native", 2)
    end
    local intensity, r, g, b, falloff, vtableRva = Crabe._lightGetInfo(name, asLinear == true)
    if intensity == nil then return nil end
    return {
        intensity = intensity,
        r = r,
        g = g,
        b = b,
        falloff = falloff,
        vtableRva = vtableRva,
    }
end

-- Sets the intensity of every active world light matching pattern (name prefix, optional trailing '*').
-- Returns the number of lights updated.
function Game.SetWorldLightGroupIntensity(pattern, intensity)
    if type(pattern) ~= "string" or pattern == "" then
        error("Game.SetWorldLightGroupIntensity: pattern must be a non-empty string", 2)
    end
    if type(intensity) ~= "number" then
        error("Game.SetWorldLightGroupIntensity: intensity must be a number", 2)
    end
    if type(Crabe._lightSetGroupIntensity) ~= "function" then
        error("Game.SetWorldLightGroupIntensity: this loader has no light control native", 2)
    end
    return Crabe._lightSetGroupIntensity(pattern, intensity) or 0
end

-- Sets the diffuse RGB color of every active world light matching pattern (name prefix, optional trailing '*').
-- Expects sRGB floats in [0..1] by default; pass isLinear=true to bypass sRGB conversion.
-- Returns the number of lights updated.
function Game.SetWorldLightGroupColor(pattern, r, g, b, isLinear)
    if type(pattern) ~= "string" or pattern == "" then
        error("Game.SetWorldLightGroupColor: pattern must be a non-empty string", 2)
    end
    if type(r) ~= "number" or type(g) ~= "number" or type(b) ~= "number" then
        error("Game.SetWorldLightGroupColor: r, g, b must be numbers", 2)
    end
    if type(Crabe._lightSetGroupColor) ~= "function" then
        error("Game.SetWorldLightGroupColor: this loader has no light control native", 2)
    end
    return Crabe._lightSetGroupColor(pattern, r, g, b, isLinear == true) or 0
end

-- Sets the falloff radius of every active world light matching pattern (name prefix, optional trailing '*').
-- Returns the number of lights updated.
function Game.SetWorldLightGroupFalloff(pattern, radius)
    if type(pattern) ~= "string" or pattern == "" then
        error("Game.SetWorldLightGroupFalloff: pattern must be a non-empty string", 2)
    end
    if type(radius) ~= "number" or radius < 0 then
        error("Game.SetWorldLightGroupFalloff: radius must be a non-negative number", 2)
    end
    if type(Crabe._lightSetGroupFalloffRadius) ~= "function" then
        error("Game.SetWorldLightGroupFalloff: this loader has no light control native", 2)
    end
    return Crabe._lightSetGroupFalloffRadius(pattern, radius) or 0
end

-- Writes a constant level (0 = off, 100 = full; clamped) across all samples of a 0-based light behavior.
-- Affects every light referencing that behavior from LightBehaviors.lua.
function Game.SetLightBehaviorLevel(behaviorIndex, level)
    if type(behaviorIndex) ~= "number" or behaviorIndex < 0 or behaviorIndex ~= math.floor(behaviorIndex) then
        error("Game.SetLightBehaviorLevel: behaviorIndex must be a non-negative integer", 2)
    end
    if type(level) ~= "number" then
        error("Game.SetLightBehaviorLevel: level must be a number", 2)
    end
    if type(Crabe._lightSetBehaviorLevel) ~= "function" then
        error("Game.SetLightBehaviorLevel: this loader has no light control native", 2)
    end
    return Crabe._lightSetBehaviorLevel(behaviorIndex, level) == true
end

-- Applies a table of light settings keyed by light node name.
-- Each value may be a number (intensity) or a table { intensity, color={r,g,b}, falloff, linear }.
-- Returns count of applied entries and a list of names that failed.
function Game.ApplyLightPreset(preset)
    if type(preset) ~= "table" then
        error("Game.ApplyLightPreset: preset must be a table", 2)
    end
    local applied = 0
    local failed = {}
    for name, spec in pairs(preset) do
        local ok = false
        if type(spec) == "number" then
            ok = Game.SetWorldPointLightIntensity(name, spec)
        elseif type(spec) == "table" then
            ok = true
            if spec.intensity ~= nil then
                ok = Game.SetWorldPointLightIntensity(name, spec.intensity) and ok
            end
            if type(spec.color) == "table" then
                ok = Game.SetWorldLightColor(
                    name,
                    spec.color[1] or 1,
                    spec.color[2] or 1,
                    spec.color[3] or 1,
                    spec.linear == true
                ) and ok
            end
            if spec.falloff ~= nil then
                ok = Game.SetWorldLightFalloff(name, spec.falloff) and ok
            end
        end
        if ok then
            applied = applied + 1
        else
            failed[#failed + 1] = name
        end
    end
    table.sort(failed)
    return applied, failed
end

-- Sets the blend weight (0.0..1.0) of a sky realm without clearing other realms.
function Game.SetSkyBlend(realmName, weight)
    if type(realmName) ~= "string" or realmName == "" then
        error("Game.SetSkyBlend: realmName must be a non-empty string", 2)
    end
    if type(weight) ~= "number" then
        error("Game.SetSkyBlend: weight must be a number", 2)
    end
    if type(Crabe._skyGetRealmCrc) ~= "function" or type(Crabe._skySetBlendAmount) ~= "function" then
        error("Game.SetSkyBlend: this loader has no sky blend native", 2)
    end
    local crc = Crabe._skyGetRealmCrc(realmName)
    if crc == nil then return false end
    local clamped = weight
    if clamped < 0 then clamped = 0 elseif clamped > 1 then clamped = 1 end
    return Crabe._skySetBlendAmount(crc, clamped, 1.0) == true
end

-- Cancels any active Game.BlendToSky transition.
function Game.CancelSkyBlend()
    activeSkyBlend = nil
end

-- Smoothly blends a sky realm weight toward targetWeight (default 1.0) over duration seconds.
-- Options table may be passed as 3rd argument: { from=0, target=1, swapAtEnd=false, onComplete=fn }.
function Game.BlendToSky(realmName, duration, options)
    if type(realmName) ~= "string" or realmName == "" then
        error("Game.BlendToSky: realmName must be a non-empty string", 2)
    end
    duration = tonumber(duration) or 1.0
    if duration < 0 then duration = 0 end

    local opts = {}
    if type(options) == "function" then
        opts.onComplete = options
    elseif type(options) == "table" then
        opts = options
    end

    if type(Crabe._skyGetRealmCrc) ~= "function" or type(Crabe._skySetBlendAmount) ~= "function" then
        if opts.swapAtEnd and type(Game.LoadSkyDome) == "function" then
            return Game.LoadSkyDome(realmName)
        end
        return false
    end

    local crc = Crabe._skyGetRealmCrc(realmName)
    if crc == nil then return false end

    local fromWeight = tonumber(opts.from) or 0.0
    local targetWeight = opts.target ~= nil and tonumber(opts.target) or 1.0
    if fromWeight < 0 then fromWeight = 0 elseif fromWeight > 1 then fromWeight = 1 end
    if targetWeight < 0 then targetWeight = 0 elseif targetWeight > 1 then targetWeight = 1 end

    if duration == 0 then
        local ok = Crabe._skySetBlendAmount(crc, targetWeight, 1.0) == true
        if ok and opts.swapAtEnd and type(Game.LoadSkyDome) == "function" then
            Game.LoadSkyDome(realmName)
        end
        if type(opts.onComplete) == "function" then
            opts.onComplete(ok, realmName)
        end
        return ok
    end

    ensureSkyBlendTick()
    activeSkyBlend = {
        realmName = realmName,
        crc = crc,
        from = fromWeight,
        target = targetWeight,
        duration = duration,
        elapsed = 0.0,
        stepDt = 1.0 / 60.0,
        lastTime = (type(os) == "table" and type(os.clock) == "function") and os.clock() or nil,
        swapAtEnd = opts.swapAtEnd == true,
        onComplete = opts.onComplete,
    }
    return Crabe._skySetBlendAmount(crc, fromWeight, 1.0) == true
end
