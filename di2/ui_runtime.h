static const char uiRuntime[] = R"DI2UI(-- DI2 roster registration. Runs on the engine script thread; no DI3 routes.
Crabe=Crabe or {}
Crabe.VirtualReader={}
local api=Crabe.VirtualReader
local definitions={}
local transaction
local applied=setmetatable({},{__mode='k'})
local fields={Gateway=true,IAP=true,Icon=true,Description=true,ProgressionTree=true,
    Category=true,DisplayName=true,Name=true,PCSKU=true,WIN8SKU=true,ANDROIDSKU=true,
    TrailerURL=true,CostumeCoin=true}
local function copy(t)
    local result={}
    for k,v in pairs(t) do
        if type(v)=='table' then local child={};for a,b in pairs(v) do child[a]=b end;result[k]=child
        else result[k]=v end
    end
    return result
end
local function roster()
    return type(VirtualReaderData)=='table' and type(VirtualReaderData.SourceAvatarData)=='table'
        and VirtualReaderData.SourceAvatarData or nil
end
local function sku(value)
    local n=tonumber(value)
    assert(n and n==math.floor(n) and n>=2000000 and n<=2147483647,'Mod SKU must be an explicit integer in 2000000..2147483647')
    return string.format('%.0f',n)
end
local function resolve(def,rows)
    local row={Items={},HexCoins={},available=true,Version=2,Category='@Disney',Description='',ProgressionTree=''}
    if def.baseCharacter then
        local found
        for _,candidate in pairs(rows) do
            if type(candidate)=='table' and ((tonumber(def.baseCharacter)~=nil and tonumber(candidate.sku_id)==tonumber(def.baseCharacter))
                or candidate.Gateway==def.baseCharacter) then
                assert(not found,'Ambiguous base character');found=candidate
            end
        end
        assert(found,'Base character is not in the 2.0 roster: '..tostring(def.baseCharacter))
        row=copy(found)
    end
    for k in pairs(fields) do if def[k]~=nil then row[k]=def[k] end end
    assert(type(row.Gateway)=='string' and row.Gateway~='','Gateway is required')
    assert(type(row.IAP)=='string' and row.IAP~='','IAP is required; copy a known 2.0 route or provide a researched route')
    row.sku_id=def.sku_id
    row.DisplayName=def.DisplayName or def.Name or row.DisplayName or row.Name or row.Gateway
    row._CrabeCharacterId=def.fullId
    row._CrabeModId=def.owner
    return row
end
local function validateBatch(batch,rows,existing)
    local ids,skus={},{}
    for _,def in ipairs(existing) do ids[def.fullId]=true;skus[def.sku_id]=true end
    for _,row in pairs(rows or {}) do if type(row)=='table' and tonumber(row.sku_id) then skus[string.format('%.0f',tonumber(row.sku_id))]=true end end
    local resolved={}
    for _,def in ipairs(batch) do
        assert(not ids[def.fullId],'Duplicate character id: '..def.fullId)
        assert(not skus[def.sku_id],'Character SKU collision: '..def.sku_id)
        ids[def.fullId]=true;skus[def.sku_id]=true
        if rows then resolved[#resolved+1]=resolve(def,rows) end
    end
    return resolved
end
function api._begin(owner)
    assert(not transaction,'Character registration transaction already active')
    assert(type(owner)=='string' and owner~='','Mod identity required')
    transaction={owner=owner,entries={}}
end
function api.exposeCharacter(entry)
    assert(transaction,'Declare characters from a mod character file, main.lua or onInit')
    assert(type(entry)=='table','Character definition must be a table')
    for k,v in pairs(entry) do
        assert(fields[k] or k=='id' or k=='sku_id' or k=='baseCharacter','Unknown DI2 character field: '..tostring(k))
        if fields[k] then assert(type(v)=='string' and #v<=512,'Character text fields must be strings of at most 512 bytes') end
    end
    assert(type(entry.id)=='string' and entry.id:match('^[%w_.%-]+$') and #entry.id<=80,'Stable character id required')
    assert(entry.baseCharacter==nil or type(entry.baseCharacter)=='string' or type(entry.baseCharacter)=='number','Invalid baseCharacter')
    local def=copy(entry);def.owner=transaction.owner;def.fullId=def.owner..':'..def.id;def.sku_id=sku(def.sku_id)
    assert(#transaction.entries<128,'At most 128 characters per mod')
    transaction.entries[#transaction.entries+1]=def
    return def.fullId
end
api.addCharacter=api.exposeCharacter
function api._rollback() transaction=nil end
function api._fail(errorText) if transaction then transaction.error=tostring(errorText) end end
function api._commit()
    assert(transaction,'No registration transaction')
    assert(not transaction.error,'Mod initialization failed: '..tostring(transaction.error))
    local batch=transaction.entries;local rows=roster()
    local resolved=validateBatch(batch,rows,definitions)
    for _,def in ipairs(batch) do definitions[#definitions+1]=def end
    if rows then
        for _,row in ipairs(resolved) do rows[#rows+1]=row end
        local done=applied[rows] or {};applied[rows]=done
        for _,def in ipairs(batch) do done[def.fullId]=true end
    end
    transaction=nil
    return #batch
end
function api._flushPending()
    local rows=roster();if not rows then return false end
    local done=applied[rows] or {};applied[rows]=done
    local groups,order={},{}
    for _,def in ipairs(definitions) do
        if not done[def.fullId] then
            if not groups[def.owner] then groups[def.owner]={};order[#order+1]=def.owner end
            groups[def.owner][#groups[def.owner]+1]=def
        end
    end
    local success=true
    for _,owner in ipairs(order) do
        local batch=groups[owner]
        local ok,result=pcall(validateBatch,batch,rows,{})
        if not ok then
            success=false
            if done['error:'..owner]~=result and Crabe.write then Crabe.write('Character registration pending ('..owner..'): '..tostring(result)) end
            done['error:'..owner]=result
        else
            for _,row in ipairs(result) do rows[#rows+1]=row end
            for _,def in ipairs(batch) do done[def.fullId]=true end
            done['error:'..owner]=nil
        end
    end
    return success
end
function api.listCharacters()
    api._flushPending()
    local result={}
    for _,row in pairs(roster() or {}) do if type(row)=='table' then result[#result+1]=copy(row) end end
    return result
end
function api.status()
    local rows=roster();local done=rows and applied[rows] or {};local result={}
    for _,def in ipairs(definitions) do result[#result+1]={id=def.fullId,sku_id=def.sku_id,applied=done[def.fullId]==true} end
    return result
end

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
)DI2UI";
