local sparks,calls=500,0
UI_GetSparks=function() return sparks end
UI_IncrementSparks=function(amount) calls=calls+1;sparks=sparks+amount end
VirtualReader_GetCurrentAvatarSku=function() return 999 end
Crabe={write=function() end}
assert(loadfile(arg[1]))()
local clicked
ImGui={Begin=function() return true end,End=function() end,BeginTabBar=function() return true end,
EndTabBar=function() end,BeginTabItem=function() return true end,EndTabItem=function() end,
Text=function() end,TextDisabled=function() end,SameLine=function() end,Separator=function() end,
Button=function(label) return label==clicked end}
ImGui.BeginChild=function() return true end;ImGui.EndChild=function() end
ImGui.InputText=function(label,value) return value end;ImGui.Selectable=function() return false end
local tracking,godCalls,godState=0,0,false
local oneShotCalls,oneShotState=0,false
local toggle
ImGui.Checkbox=function(label,value) if toggle==nil then return value end return toggle end
Crabe.Cheats={track=function() tracking=tracking+1;return true end,status=function() return 'mock HUD health' end,
isGodMode=function() return godState end,setGodMode=function(value) godCalls=godCalls+1;godState=value;return value end,
refillHealth=function() return false end,clearTarget=function() godState=false end}
Crabe.Cheats.isOneShot=function() return oneShotState end
Crabe.Cheats.setOneShot=function(value) oneShotCalls=oneShotCalls+1;oneShotState=value;return value end
Crabe._di2Catalog={{id='local.crabemenu.di2',name='CrabeMenu'}}
assert(loadfile(arg[2]))()
assert(calls==0,'Mod changed gameplay on load')
assert(tracking==0 and godCalls==0,'Cheats activated on load')
assert(oneShotCalls==0,'One-shot activated on load')
assert(Crabe._di2Draw()=='');assert(calls==0,'Mod changed gameplay without a click')
clicked='Refresh player info';assert(Crabe._di2Draw()=='');assert(calls==0)
clicked='Add 100 Sparks';assert(Crabe._di2Draw()=='');assert(calls==1 and sparks==600)
clicked='Track player health';assert(Crabe._di2Draw()=='');assert(tracking==1 and godCalls==0)
clicked='Enable God Mode';assert(Crabe._di2Draw()=='');assert(godCalls==1 and godState)
clicked=nil
for i=1,10 do assert(Crabe._di2Draw()=='') end
assert(godCalls==1 and godState,'God Mode changed without an explicit button action')
clicked='Disable God Mode';assert(Crabe._di2Draw()=='');assert(godCalls==2 and not godState)
clicked='Enable one-shot kills';assert(Crabe._di2Draw()=='');assert(oneShotCalls==1 and oneShotState)
clicked=nil;for i=1,10 do assert(Crabe._di2Draw()=='') end
assert(oneShotCalls==1 and oneShotState)
clicked='Disable one-shot kills';assert(Crabe._di2Draw()=='');assert(oneShotCalls==2 and not oneShotState)
assert(Crabe.Mod.list()[1].id=='local.crabemenu.di2')
UI_IncrementSparks=nil
local ok=pcall(Game.AddSparks,100);assert(not ok,'Missing binding not guarded')
print('CrabeMenu preview PASS: lifecycle, no automatic gameplay changes, read-only refresh, explicit Sparks action, missing-native guard and mod list')

local actor=42
Players_GetHostPlayerID=function() return 0 end
Players={GetAvatarFromPlayerId=function() return actor end}
local flags,owned={},{}
local mutations=0
Crabe.ActorStates={supported=function(n) return n=='IgnoredByEnemies' end,
set=function(a,n,on)
    mutations=mutations+1
    if on then if not flags[a] then flags[a]=true;owned[a]=true end
    elseif owned[a] then flags[a]=nil;owned[a]=nil end
    return true
end}
clicked=nil;assert(Crabe._di2Update()=='');assert(mutations==0)
clicked='Enable stealth';assert(Crabe._di2Draw()=='');assert(flags[42])
clicked=nil;actor=43
assert(Crabe._di2Update()=='');assert(not flags[42] and flags[43],'Hidden-overlay actor transition failed')
clicked='Disable stealth';assert(Crabe._di2Draw()=='');assert(not flags[43])
flags[43]=true
clicked='Enable stealth';assert(Crabe._di2Draw()=='')
clicked='Disable stealth';assert(Crabe._di2Draw()=='');assert(flags[43],'Pre-existing state cleared')
local count=0
Crabe.Mod.register({name='Broken update',onUpdate=function() count=count+1;error('expected') end})
assert(Crabe._di2Update():find('expected',1,true));assert(Crabe._di2Update()=='');assert(count==1)
print('Stealth PASS: opt-in, hidden-overlay updates, actor transitions, disable and pre-existing state preservation')
