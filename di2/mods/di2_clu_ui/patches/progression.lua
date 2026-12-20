if not ProgressionTable or ProgressionTable.Name~='IN2_TRN_Clu' or not ProgressionTable.Upgrades then return false,'CLU progression unavailable' end
local u=ProgressionTable.Upgrades
if not u.CLU_CHARGE_DISC_UNLOCK or (u.CLU_CHARGE_DISC_UNLOCK.SkillScreen~='PRG_CLU_DiscCharge_Screen' and u.CLU_CHARGE_DISC_UNLOCK.SkillScreen~='PRG_RangedChargeUp_Screen') then return false,'Conflicting CLU_CHARGE_DISC_UNLOCK screenshot' end
if not u.CLU_DISC_UPGRADE1 or (u.CLU_DISC_UPGRADE1.SkillScreen~='PRG_CLU_DiscUpgrade_Screen' and u.CLU_DISC_UPGRADE1.SkillScreen~='PRG_RangedUpgrade1_Screen') then return false,'Conflicting CLU_DISC_UPGRADE1 screenshot' end
if not u.CLU_GROUNDCOMBO5 or (u.CLU_GROUNDCOMBO5.SkillScreen~='PRG_CLU_GroundCombo5_Screen' and u.CLU_GROUNDCOMBO5.SkillScreen~='PRG_MeleeDamage_A_Screen') then return false,'Conflicting CLU_GROUNDCOMBO5 screenshot' end
u.CLU_CHARGE_DISC_UNLOCK.SkillScreen='PRG_RangedChargeUp_Screen'
u.CLU_DISC_UPGRADE1.SkillScreen='PRG_RangedUpgrade1_Screen'
u.CLU_GROUNDCOMBO5.SkillScreen='PRG_MeleeDamage_A_Screen'
return true
