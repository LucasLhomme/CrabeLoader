local dna = rawget(getfenv(1), "DNA")
local id = type(dna) == "table" and type(dna.AgentGadgets) == "table" and dna.AgentGadgets.Identification
if type(id) ~= "table" or id.ActorTypeMask ~= "AV_Clu" then return false, "not a Clu DNA table" end
id.LoadAudio = "TRN_Clu"
id.DialogID = "CLU"
return true, "Clu-specific audio identity applied; Sam unchanged"
