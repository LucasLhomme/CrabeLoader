# Captain Marvel in DI2 Gold

Read-only inspection found `avg_captainmarvel.dnax` in characters/characters.zip with BipedAvatar behavior, Avatar.btx, player gadget, AV_CaptainMarvel type, IN2_AVG_CaptainMarvel progression, and AVG_CaptainMarvel toolset. The regular model/animation archive and pieces archive exist. core.zip contains in2_avg_captainmarvel.lua and in2_avg_captainmarvel_toolset.lua.

Avengers/Guardians ActorList chunks register avg_captainmarvel_teamup, not the regular player route. Their DataMaps include the team-up's dependencies, progression and pulse tools. The experimental mod appends a separate avg_captainmarvel actor and redirects cloned DataMap DNA, BipedAvatar behavior and entity paths. It does not mutate the team-up actor or copy full game files into the mod.

The DNA uses HUD_PlayerIcons_CaptAmerica and the progression contains PRG_IMN labels and Iron Man icons. These are shipped placeholders, not proof of complete UI or abilities. The roster uses a custom SKU and borrows only Captain America's known desktop IAP field; all visible/player routing points to Captain Marvel. In-game validation is pending.

Correction confirmed by ToyBox_Actors.lua and the live v0.23 patch result: the Toy Box already registers `avg_captainmarvel` as Type Avatar, with `DNAFile=characters/AVG_CaptainMarvel.dnax`. The earlier report focused on Avengers/Guardians and missed this valid regular route. Patch v0.1.2 accepts that mixed-case path unchanged. The live DataMap patch returned applied=1; actor applied=0 came from the earlier over-strict string comparison.
