local changed,leveled=0,0
local active,currentLevel=true,3
Players_GetHostPlayerID=function() return 7 end
Players={GetAvatarFromPlayerId=function(player) assert(player==7);return active and 123 or 0 end}
VirtualReader_GetCurrentAvatarSku=function() return '1000101' end
VirtualReaderData={SourceAvatarData={{Name='Test Hero',Gateway='test_hero',IAP='hero_iap',sku_id='1000101'},{Gateway='Other',IAP='other',sku_id='1000102'}}}
Players_GetAvatarLevel=function(sku) assert(sku==1000101);return currentLevel end
Players_ChangeAvatar=function(...) local args={...};assert(select('#',...)==5);assert(args[1]==7 and args[2]=='test_hero' and args[3]=='hero_iap' and args[4]=='IGP_test_hero' and args[5]=='1000101');changed=changed+1 end
Players_AvatarLevelUp=function(player,sku) assert(player==7 and sku==1000101);leveled=leveled+1 end
assert(loadfile(arg[1]))()
assert(changed==0 and leveled==0,'Unexpected automatic gameplay change')
assert(#Game.ListCharacters()==2)
assert(Game.GetAvatarLevel()==3)
Game.SetCharacter(1000101);assert(changed==1)
assert(not pcall(Game.SetCharacter,999),'Unknown SKU accepted')
Game.LevelUpAvatar();assert(leveled==1)
currentLevel=20;assert(not pcall(Game.LevelUpAvatar),'Cap not enforced')
active=false;assert(not pcall(Game.SetCharacter,1000101));assert(not pcall(Game.LevelUpAvatar))
print('Player API PASS: shipped five-argument swap route, numeric progression SKU, roster validation, level cap, active-player guards and no automatic changes')
