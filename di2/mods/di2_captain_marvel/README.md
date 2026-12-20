# Captain Marvel — Disney Infinity 2.0 experimental unlock

Requires the DI2 CrabeLoader v0.23 prototype. Copy this whole folder into `mods` and restart. The mod declares a roster row and supplies small Lua patches; no game archives or extracted assets are bundled or replaced. It uses the installed player DNA `characters/avg_captainmarvel.dnax`, the regular Captain Marvel model, BipedAvatar behavior map and shipped IN2_AVG_CaptainMarvel progression/toolset. The existing team-up actor remains available.

Load a Toy Box, F5 > Player & Heroes > Refresh character roster, filter Captain Marvel, select `Captain Marvel (experimental)` and switch. SKU is 2000201. The loader refuses this selection until both mod patch files have successfully applied at least once; that status is a startup diagnostic, not proof every world database was patched. If blocked, restart and inspect `di2-probe.log` for `MOD PATCH` and this mod ID.

The desktop roster route retains Captain America's known IAP string, while Gateway, IGP and player DNA point to Captain Marvel. Its own shipped DNA already uses Captain America's HUD icon; its progression has Iron Man labels/icons. These placeholders are retained. UI art, sound, skill-tree UI, progression saves, special attacks and every ability are unverified. First test switching, walking, jumping, melee/ranged attacks, flight, taking damage, respawning and switching back. No automatic spawn, level-up or save changes are performed by the mod.

Disable `enabled` in mod.json or remove this folder while the game is closed and restart to uninstall. This does not delete any saves created while testing. It is not compatible with the 3.0 loader.

Version 0.1.1 retains each matched game closure until patch completion and executes patches in that closure's own Lua environment. This addresses successful patch calls that could not see Data/DataMap. False results now include diagnostic details in di2-probe.log.

Version 0.1.2 accepts the shipped Toy Box player actor with `DNAFile=characters/AVG_CaptainMarvel.dnax`, preserving it instead of rejecting its capitalization. Other actor types/DNA routes remain blocked with diagnostics. No loader DLL update is required from v0.23.
