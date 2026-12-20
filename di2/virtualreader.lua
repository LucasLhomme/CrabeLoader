-- DI2 roster registration. Runs on the engine script thread; no DI3 routes.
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
