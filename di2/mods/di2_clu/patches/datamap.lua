local r=DataMap and DataMap.Actor and DataMap.Actor.trn_clu
if not r or not r.Files or not r.Includes then return false,'Native CLU dependency map unavailable' end
local dna,model,progression,toolset=false,false,false,false
local i=1
while i<=#r.Files do
 local f=r.Files[i]
 if f=='DNA|characters/trn_clu' then dna=true end
 if f=='Entity|characters/trn_clu/trn_clu' then model=true end
 if f=='GameDB|gamedb/core/in2_trn_clu.lua|1|progression' then progression=true end
 if f=='GameDB|gamedb/core/in2_trn_clu_toolset.lua|1|toolset' then toolset=true end
 i=i+1
end
if dna and model and progression and toolset then return true end
return false,'Native CLU dependencies differ from verified route'
