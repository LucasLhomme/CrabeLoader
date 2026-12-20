if not Data or Data.DBName~='ActorList' or not Data.Records then return false,'ActorList unavailable' end
local i=1
while i<=#Data.Records do
 local r=Data.Records[i]
 if r.Name=='trn_clu' then
  if r.Type=='Avatar' and (r.Parms=='DNAFile=characters/TRN_Clu.dnax' or r.Parms=='DNAFile=characters/trn_clu.dnax') then return true end
  return false,'CLU player actor differs from verified native route'
 end
 i=i+1
end
return false,'Native CLU player actor missing'
