local function loadRegistry() assert(loadfile(arg[1]))() end
local nativeCalls=0
local function vanilla()
    return {{Gateway='AVG_Hulk',IAP='Disney.DisneyInfinity2.CH_Hulk',sku_id='1000101',Name='Hulk',Items={'tool'},HexCoins={},ProgressionTree='IN2_AVG_Hulk'}}
end
Crabe={write=function() end}
VirtualReaderData={SourceAvatarData=vanilla()}
loadRegistry()
local vr=Crabe.VirtualReader
assert(not pcall(vr.exposeCharacter,{}),'Registration outside mod context accepted')
vr._begin('test.a')
vr.exposeCharacter({id='hulk-test',sku_id=2000101,baseCharacter=1000101,DisplayName='Hulk route test',Icon='HUD_PlayerIcons_Hulk'})
assert(#VirtualReaderData.SourceAvatarData==1,'Uncommitted entry visible')
assert(vr._commit()==1)
local row=VirtualReaderData.SourceAvatarData[2]
assert(row.Gateway=='AVG_Hulk' and row.sku_id=='2000101' and row.IAP=='Disney.DisneyInfinity2.CH_Hulk')
assert(row.ProgressionTree=='IN2_AVG_Hulk' and row.DisplayName=='Hulk route test')
row.Items[1]='modified';assert(VirtualReaderData.SourceAvatarData[1].Items[1]=='tool','Template child table shared')
assert(vr._flushPending());assert(#VirtualReaderData.SourceAvatarData==2,'Repeat flush duplicated entries')
local listed=vr.listCharacters();listed[2].Gateway='bad';assert(row.Gateway=='AVG_Hulk','List exposed writable row')
vr._begin('test.b')
vr.exposeCharacter({id='valid',sku_id=2000102,baseCharacter=1000101})
vr.exposeCharacter({id='collision',sku_id=2000101,baseCharacter=1000101})
assert(not pcall(vr._commit),'SKU collision accepted');vr._rollback()
assert(#VirtualReaderData.SourceAvatarData==2,'Failed batch partially inserted')
vr._begin('test.a');vr.exposeCharacter({id='hulk-test',sku_id=2000103,baseCharacter=1000101})
assert(not pcall(vr._commit),'Duplicate id accepted');vr._rollback()
vr._begin('test.invalid')
assert(not pcall(vr.exposeCharacter,{id='bad',sku_id=1000101,baseCharacter=1000101}))
assert(not pcall(vr.exposeCharacter,{id='bad',sku_id=0/0,baseCharacter=1000101}))
assert(not pcall(vr.exposeCharacter,{id='bad',sku_id=2000104,FakeField=true}))
vr.exposeCharacter({id='missing',sku_id=2000104,baseCharacter='absent'})
assert(not pcall(vr._commit),'Missing base accepted');vr._rollback()
Players_GetHostPlayerID=function() return 7 end
Players={GetAvatarFromPlayerId=function() return 42 end}
Players_ChangeAvatar=function(player,gateway,iap,igp,sku)
    assert(player==7 and gateway=='AVG_Hulk' and iap==row.IAP and igp=='IGP_AVG_Hulk' and sku=='2000101');nativeCalls=nativeCalls+1
end
assert(loadfile(arg[2]))()
assert(#Game.ListCharacters()==2)
vr._begin('broken.init')
Crabe.Mod.register({name='Broken initialization',onInit=function()
    vr.exposeCharacter({id='partial',sku_id=2000199,baseCharacter=1000101})
    error('expected init failure')
end})
assert(not pcall(vr._commit),'onInit failure allowed partial character registration');vr._rollback()
assert(#VirtualReaderData.SourceAvatarData==2)
Game.SetCharacter(2000101);assert(nativeCalls==1)
VirtualReaderData.SourceAvatarData=vanilla()
assert(Crabe._di2Update()=='');assert(#VirtualReaderData.SourceAvatarData==2,'Roster replacement lost registration')
-- Late availability: definitions wait for a real base row; no invented IAP.
VirtualReaderData=nil;loadRegistry();vr=Crabe.VirtualReader
vr._begin('late');vr.exposeCharacter({id='hero',sku_id='2000200',baseCharacter='AVG_Hulk'});assert(vr._commit()==1)
assert(not vr._flushPending());assert(not vr.status()[1].applied)
VirtualReaderData={SourceAvatarData=vanilla()};assert(vr._flushPending());assert(vr.status()[1].applied)
assert(#VirtualReaderData.SourceAvatarData==2)
-- Collision introduced by a later game roster is preserved and diagnosed.
VirtualReaderData.SourceAvatarData={{Gateway='other',sku_id='2000200',IAP='other'}}
assert(not vr._flushPending());assert(#VirtualReaderData.SourceAvatarData==1)
print('DI2 characters PASS: transaction rollback, explicit SKU, collisions, template isolation, late roster, replacement, listing and five-argument native swap')
