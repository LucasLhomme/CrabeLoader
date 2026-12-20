static const char inventoryScript[] = R"DI2INV(-- Registry-owned continuation; no inventoried function is executed.
if not(type and next and tostring and string and table and table.concat and debug and debug.getregistry and pcall and ipairs and math) then return 'INVENTORY_UNAVAILABLE' end
local registry=debug.getregistry()
local key='__DI2_readonly_inventory_v7'
local s=registry[key]
if not s then
 local root=_G or (getfenv and getfenv(0))
 if type(root)~='table' then return 'INVENTORY_UNAVAILABLE' end
 s={seen={[root]='_G'},queue={{value=root,path='_G'}},cursor=1,tables=1,entries=0,functions=0,batch=0,restarts=0}
 registry[key]=s
end
if s.complete then return 'INVENTORY_COMPLETE' end
s.batch=s.batch+1
local lines={'DI2_LUA_INVENTORY','BATCH\t'..s.batch,'scope=raw reachable tables; aliases expanded once; live non-atomic traversal'}
local work=0
while s.cursor<=#s.queue and work<500 do
 local row=s.queue[s.cursor];row.keys=row.keys or {}
 local ok,k,v=pcall(next,row.value,row.key)
 work=work+1
 if not ok then
  row.key=nil;s.restarts=s.restarts+1
 elseif k==nil then
  for _,child in ipairs(row.children or {}) do s.queue[#s.queue+1]=child end
  row.keys=nil;row.children=nil;s.cursor=s.cursor+1
 else
  row.key=k
  if not row.keys[k] then
   row.keys[k]=true;s.entries=s.entries+1
   local kt,vt=type(k),type(v)
   local path
   if kt=='string' then path=row.path..'['..string.format('%q',k)..']'
   elseif kt=='number' or kt=='boolean' then path=row.path..'['..tostring(k)..']' end
   if path and vt=='function' then
    local origin,source,line='unknown','',''
    if debug.getinfo then
     local success,info=pcall(debug.getinfo,v,'S')
     if success and info then
      origin=info.what=='C' and 'native' or 'lua';source=string.format('%q',info.source or '');line=tostring(info.linedefined or '')
     end
    end
    s.functions=s.functions+1
    lines[#lines+1]='FUNCTION\t'..path..'\t'..origin..'\t'..source..'\t'..line
   elseif path and vt=='table' then
    if s.seen[v] then lines[#lines+1]='TABLE_ALIAS\t'..path..'\t'..s.seen[v]
    else
     s.seen[v]=path;s.tables=s.tables+1;row.children=row.children or {}
     row.children[#row.children+1]={value=v,path=path}
    end
   end
  end
 end
end
local complete=s.cursor>#s.queue
lines[#lines+1]='SUMMARY\tfunctions='..s.functions..'\ttables='..s.tables..'\tentries='..s.entries..'\trestarts='..s.restarts..'\tremaining='..math.max(0,#s.queue-s.cursor+1)
lines[#lines+1]='STATUS\t'..(complete and 'complete' or 'pending')
if complete then registry[key]={complete=true} end
return table.concat(lines,'\n')
)DI2INV";
