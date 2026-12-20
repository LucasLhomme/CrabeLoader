-- Applied after matching ActorList chunks, before returning to the engine.
-- No pairs/ipairs/standard library dependency in early database Lua states.
if not Data then return false,'missing Data in original script environment' end
if Data.DBName~='ActorList' then return false,'Data is not ActorList' end
if not Data.Records then return false,'ActorList has no Records' end
local records=Data.Records
local i=1
while i<=#records do
    if records[i].Name=='avg_captainmarvel' then
        local parms=records[i].Parms
        -- ToyBox_Actors ships the mixed-case form. Preserve that valid record.
        local playerDNA=parms=='DNAFile=characters/AVG_CaptainMarvel.dnax'
            or parms=='DNAFile=characters/avg_captainmarvel.dnax'
            or parms=='DNAFile=characters/AVG_CaptainMarvel.dnax;'
            or parms=='DNAFile=characters/avg_captainmarvel.dnax;'
        if records[i].Type=='Avatar' and playerDNA then return true,'existing player actor accepted' end
        return false,'existing Captain Marvel actor differs; type='..(records[i].Type or '<nil>')..' parms='..(parms or '<nil>')
    end
    i=i+1
end
records[#records+1]={Name='avg_captainmarvel',Type='Avatar',Parms='DNAFile=characters/avg_captainmarvel.dnax'}
return true
