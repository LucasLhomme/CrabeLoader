Crabe = Crabe or {}
Crabe.Mod = Crabe.Mod or {}
local addons = {}
local initializationErrors={}
Crabe._di2Catalog=Crabe._di2Catalog or {}
function Crabe.Mod.list()
    local copy={}
    for i,mod in ipairs(Crabe._di2Catalog) do copy[i]={id=mod.id,name=mod.name} end
    return copy
end
function Crabe.Mod.register(addon)
    assert(type(addon)=='table' and type(addon.name)=='string','Expected named addon table')
    addons[#addons+1]=addon
    if addon.onInit then
        local ok,err=pcall(addon.onInit)
        if not ok then
            initializationErrors[#initializationErrors+1]=addon.name..': '..tostring(err)
            if Crabe.VirtualReader then Crabe.VirtualReader._fail(err) end
        end
    end
end
-- Called on the script thread even when the overlay is hidden. No rendering here.
function Crabe._di2Update()
    if Crabe.VirtualReader then Crabe.VirtualReader._flushPending() end
    local errors={}
    for _,addon in ipairs(addons) do
        if addon.onUpdate and not addon._di2UpdateFailed then
            local ok,err=pcall(addon.onUpdate)
            if not ok then
                addon._di2UpdateFailed=true
                errors[#errors+1]=addon.name..': '..tostring(err)
            end
        end
    end
    return table.concat(errors,'; ')
end
function Crabe._di2Draw()
    local errors=initializationErrors;initializationErrors={}
    for _,addon in ipairs(addons) do
        if addon.onDraw and not addon._di2DrawFailed then
            local ok,err=pcall(addon.onDraw)
            if not ok then
                addon._di2DrawFailed=true
                errors[#errors+1]=addon.name..': '..tostring(err)
            end
        end
    end
    return table.concat(errors,'; ')
end
Game=Game or {}
Game.Capabilities={getSparks=type(UI_GetSparks)=='function',addSparks=type(UI_IncrementSparks)=='function'}
local function native(name)
    assert(type(_G[name])=='function',name..' is unavailable in this Lua state')
    return _G[name]
end
function Game.GetSparks() return native('UI_GetSparks')() end
function Game.AddSparks(amount)
    assert(type(amount)=='number' and amount>=0 and amount<=10000,'Sparks amount must be 0..10000')
    native('UI_IncrementSparks')(amount)
    return Game.GetSparks()
end
function Game.GetAvatarSku()
    if type(VirtualReader_GetCurrentAvatarSku)=='function' then return VirtualReader_GetCurrentAvatarSku() end
    return native('UI_GetAvatarSKU')(native('Players_GetHostPlayerID')())
end
local function avatarRows()
    if Crabe.VirtualReader then Crabe.VirtualReader._flushPending() end
    local data=VirtualReaderData
    return type(data)=='table' and type(data.SourceAvatarData)=='table' and data.SourceAvatarData or {}
end
function Game.HasActiveAvatar()
    if type(Players)~='table' or type(Players.GetAvatarFromPlayerId)~='function' or type(Players_GetHostPlayerID)~='function' then return false end
    local handle=Players.GetAvatarFromPlayerId(Players_GetHostPlayerID())
    return handle~=nil and handle~=false and handle~=0 and handle~=-1
end
function Game.ListCharacters()
    local list={}
    local seen={}
    for _,row in pairs(avatarRows()) do
        if type(row)=='table' and tonumber(row.sku_id) and type(row.Gateway)=='string' and row.Gateway~='' and not seen[tonumber(row.sku_id)] then
            seen[tonumber(row.sku_id)]=true
            list[#list+1]={sku=tonumber(row.sku_id),name=tostring(row.DisplayName or row.Name or row.Gateway),gateway=row.Gateway,modId=row._CrabeModId,characterId=row._CrabeCharacterId,icon=row.Icon}
        end
    end
    table.sort(list,function(a,b) if a.name==b.name then return a.sku<b.sku end return a.name<b.name end)
    return list
end
function Game.SetCharacter(sku)
    assert(Game.HasActiveAvatar(),'Load a Toy Box with an active player first')
    if Crabe.VirtualReader then Crabe.VirtualReader._flushPending() end
    sku=assert(tonumber(sku),'A roster SKU is required')
    local selected
    for _,row in pairs(avatarRows()) do if type(row)=='table' and tonumber(row.sku_id)==sku then selected=row;break end end
    assert(selected and type(selected.Gateway)=='string' and selected.Gateway~='' and type(selected.IAP)=='string','Character has no validated 2.0 roster route')
    if selected._CrabeModId and Crabe.Patches then assert(Crabe.Patches.ready(selected._CrabeModId),'Character asset patches have not applied; restart and check di2-probe.log') end
    if Crabe.ActorStates then assert(Crabe.ActorStates.clearOwned(),'Could not clear owned actor states') end
    if Crabe.Cheats and Crabe.Cheats.clearTarget then Crabe.Cheats.clearTarget() end
    -- presentation/virtualreader.lua, root/54, PC/common branch: five arguments.
    native('Players_ChangeAvatar')(native('Players_GetHostPlayerID')(),selected.Gateway,selected.IAP,'IGP_'..selected.Gateway,selected.sku_id)
    return 'Requested '..selected.Gateway..' (verify the visible character)'
end
function Game.GetAvatarLevel()
    local sku=assert(tonumber(Game.GetAvatarSku()),'No current avatar SKU')
    return native('Players_GetAvatarLevel')(sku)
end
function Game.LevelUpAvatar()
    assert(Game.HasActiveAvatar(),'Load a Toy Box with an active player first')
    local sku=assert(tonumber(Game.GetAvatarSku()),'No current avatar SKU')
    local level=tonumber(native('Players_GetAvatarLevel')(sku))
    assert(level and level>=0 and level<20,'Avatar is level 20 or its level is unavailable')
    -- presentation/upsell.lua, root/10: player ID, numeric SKU.
    native('Players_AvatarLevelUp')(native('Players_GetHostPlayerID')(),sku)
    return 'Level-up requested for SKU '..sku
end
Game.Capabilities.characterSwitch=type(Players_ChangeAvatar)=='function'
Game.Capabilities.levelUp=type(Players_AvatarLevelUp)=='function' and type(Players_GetAvatarLevel)=='function'

function Game.GetAvatarHandle()
    if not Game.HasActiveAvatar() then return nil end
    return Players.GetAvatarFromPlayerId(Players_GetHostPlayerID())
end
