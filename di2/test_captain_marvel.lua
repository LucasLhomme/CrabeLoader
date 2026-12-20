local folder=assert(arg[1])
local actorPatch=assert(loadfile(folder..'/patches/actor.lua'))
local mapPatch=assert(loadfile(folder..'/patches/datamap.lua'))
Data={DBName='ActorList',Records={{Name='avg_captainmarvel_teamup',Type='Avatar',Parms='DNAFile=characters/AVG_CaptainMarvel_TeamUp.dnax'}}}
local pairsSaved,ipairsSaved=pairs,ipairs;pairs=nil;ipairs=nil
assert(actorPatch());assert(#Data.Records==2);assert(actorPatch());assert(#Data.Records==2)
pairs=pairsSaved;ipairs=ipairsSaved
assert(Data.Records[2].Name=='avg_captainmarvel' and Data.Records[2].Type=='Avatar')
assert(Data.Records[1].Name=='avg_captainmarvel_teamup','Team-up actor changed')
local shipped={Name='avg_captainmarvel',Type='Avatar',Parms='DNAFile=characters/AVG_CaptainMarvel.dnax'}
Data={DBName='ActorList',Records={shipped}}
assert(actorPatch(),'Shipped mixed-case Toy Box player route rejected')
assert(#Data.Records==1 and Data.Records[1]==shipped,'Shipped player actor was replaced')
Data={DBName='ActorList',Records={{Name='avg_captainmarvel',Type='MissionGiver',Parms=shipped.Parms}}}
local accepted,reason=actorPatch();assert(not accepted and reason:find('MissionGiver',1,true),'Conflicting actor silently accepted')
DataMap={Actor={avg_captainmarvel_teamup={Files={
    'DNA|characters/avg_captainmarvel_teamup','BehaviorMap|characters/avg_captainmarvel_teamup',
    'Entity|characters/avg_captainmarvel/avg_captainmarvel_teamup','GameDB|gamedb/core/in2_avg_captainmarvel.lua|1|progression',
},Includes={'avg_captainmarvel_teamup.avatar.btx|Include'}}}}
local source=DataMap.Actor.avg_captainmarvel_teamup
assert(mapPatch());local added=DataMap.Actor.avg_captainmarvel
assert(added.Files[1]=='DNA|characters/avg_captainmarvel')
assert(added.Files[2]=='BehaviorMap|characters/bipedavatar')
assert(added.Files[3]=='Entity|characters/avg_captainmarvel/avg_captainmarvel')
assert(added.Files[4]==source.Files[4]);assert(source.Files[1]=='DNA|characters/avg_captainmarvel_teamup')
assert(added.Includes~=source.Includes and DataMap.Costume.avg_captainmarvel_default)
assert(mapPatch());assert(DataMap.Actor.avg_captainmarvel==added,'Repeat application replaced record')
Data={DBName='Other',Records={}};assert(not actorPatch());assert(#Data.Records==0)
DataMap={Actor={avg_captainmarvel={Files={'other provider'}}}};assert(not mapPatch())
-- Exercise the installed registration API against a native roster fixture.
Crabe={write=function() end,Patches={ready=function() return false end}}
VirtualReaderData={SourceAvatarData={{Gateway='AVG_CaptainAmerica',IAP='Disney.DisneyInfinity2.CH_CaptainAmerica',sku_id='1000100',Items={},HexCoins={}}}}
assert(loadfile(arg[2]))();assert(loadfile(arg[3]))()
Crabe.VirtualReader._begin('local.di2.captain-marvel')
assert(loadfile(folder..'/characters/captain_marvel.lua'))();assert(loadfile(folder..'/main.lua'))();assert(Crabe.VirtualReader._commit()==1)
local row=VirtualReaderData.SourceAvatarData[2]
assert(row.Gateway=='AVG_CaptainMarvel' and row.sku_id=='2000201' and row.ProgressionTree=='IN2_AVG_CaptainMarvel')
local calls=0
Players_GetHostPlayerID=function() return 0 end;Players={GetAvatarFromPlayerId=function() return 42 end}
Players_ChangeAvatar=function(player,gateway,iap,igp,sku)
    assert(player==0 and gateway=='AVG_CaptainMarvel' and iap=='Disney.DisneyInfinity2.CH_CaptainAmerica' and igp=='IGP_AVG_CaptainMarvel' and sku=='2000201');calls=calls+1
end
assert(not pcall(Game.SetCharacter,2000201),'Unapplied asset patches allowed character selection');assert(calls==0)
Crabe.Patches.ready=function(owner) return owner=='local.di2.captain-marvel' end
Game.SetCharacter(2000201);assert(calls==1)
print('Captain Marvel PASS: actor/data-map patches, team-up preservation, dependencies, player route, registration and readiness guard')
