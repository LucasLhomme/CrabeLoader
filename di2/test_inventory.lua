local script=assert(loadfile(arg[1]))
local registry=debug.getregistry()
registry.__DI2_readonly_inventory_v7=nil
__inventory_test_fixture={}
for i=1,2501 do __inventory_test_fixture[i]={f=function() return i end} end
__inventory_test_fixture.loop=__inventory_test_fixture
local parts,complete={},false
for i=1,10000 do
    local part=script();parts[#parts+1]=part
    if part:find('STATUS\tcomplete',1,true) then complete=true;break end
end
assert(complete,'Resumable traversal did not complete')
assert(#parts>1,'Expected multiple batches')
local result=table.concat(parts,'\n')
assert(result:find('DI2_LUA_INVENTORY',1,true))
assert(result:find('FUNCTION\t_G["assert"]\tnative',1,true))
assert(result:find('TABLE_ALIAS\t_G["_G"]\t_G',1,true))
assert(result:find('[2501]["f"]',1,true),'Lost functions beyond old 2000-table limit')
assert(registry.__DI2_readonly_inventory_v7.complete)
assert(not registry.__DI2_readonly_inventory_v7.queue,'Traversal references were not released')
registry.__DI2_readonly_inventory_v7=nil
__inventory_test_fixture=nil
print('Inventory checks passed: '..#parts..' batches, 2501 child tables, cycles, native classification and completion cleanup')
