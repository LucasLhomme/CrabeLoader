-- Keep the shipped team-up route intact. Clone its dependency list and redirect
-- only the player DNA, behavior map and model, using 2.0's existing archives.
local actors=DataMap and DataMap.Actor
local source=actors and actors.avg_captainmarvel_teamup
if not DataMap then return false,'missing DataMap in original script environment' end
if not source then return false,'DataMap has no Captain Marvel team-up dependency source' end
if not (source.Files and source.Includes) then return false,'team-up dependency source lacks Files/Includes' end
if actors.avg_captainmarvel then
    -- Accept an already compatible provider without replacing its record.
    local existing=actors.avg_captainmarvel.Files
    local dna,behavior,model=false,false,false
    local j=1
    while existing and j<=#existing do
        if existing[j]=='DNA|characters/avg_captainmarvel' then dna=true end
        if existing[j]=='BehaviorMap|characters/bipedavatar' then behavior=true end
        if existing[j]=='Entity|characters/avg_captainmarvel/avg_captainmarvel' then model=true end
        j=j+1
    end
    if dna and behavior and model then return true end
    return false,'existing Captain Marvel dependency entry is incompatible; preserved'
end
local files,includes={},{}
local i=1
while i<=#source.Files do
    local value=source.Files[i]
    if value=='DNA|characters/avg_captainmarvel_teamup' then value='DNA|characters/avg_captainmarvel'
    elseif value=='BehaviorMap|characters/avg_captainmarvel_teamup' then value='BehaviorMap|characters/bipedavatar'
    elseif value=='Entity|characters/avg_captainmarvel/avg_captainmarvel_teamup' then value='Entity|characters/avg_captainmarvel/avg_captainmarvel' end
    files[i]=value;i=i+1
end
files[#files+1]='FlashImg|ui/icons/hud_playericons_captamerica'
files[#files+1]='Cho|avatarspawn_deathfall'
i=1
while i<=#source.Includes do includes[i]=source.Includes[i];i=i+1 end
actors.avg_captainmarvel={Files=files,Includes=includes}
DataMap.Costume=DataMap.Costume or {}
if not DataMap.Costume.avg_captainmarvel_default then
    DataMap.Costume.avg_captainmarvel_default={Files={
        'Entity|characters/avg_captainmarvel/avg_captainmarvel',
        'Entity|characters/avg_captainmarvel/avg_captainmarvel_pieces',
    }}
end
return true
