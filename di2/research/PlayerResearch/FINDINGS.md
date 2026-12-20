# DI2 character switching and progression call sites

Read-only extraction from `assets/presentation/presentation.zip` in the local 2.0 Gold installation. The ZIP uses ordinary ZIP packaging. The Lua 5.1 bytecode was parsed without execution; annotated instructions are saved in player-call-disassembly.txt.

- virtualreader.lua root/54: PC/common branch prepares `Players_ChangeAvatar(playerNum, row.Gateway, row.IAP, 'IGP_' .. row.Gateway, row.sku_id)` and calls with five arguments. The Win8/Android branches use their respective store SKU instead of IAP. The prototype follows the common branch, preserving the roster's SKU type.
- upsell.lua root/10: the level-up purchase path calls `Players_AvatarLevelUp(playerNum, tonumber(row.sku_id))`. The mod invokes this explicitly without reproducing the purchase or Sparks debit.
- virtualreaderdata.lua root/22: character-level lookup calls `Players_GetAvatarLevel(tonumber(row.sku_id))`.
- virtualreader.lua root/125: `Players_ForceAvatar(playerNum, row.sku_id)` and `Players_SetAvatarProgression(row.ProgressionTree)` are used when preparing a skill-tree screen on mobile paths. The latter is not a numeric-level setter.

Character records are read from `VirtualReaderData.SourceAvatarData` in the live Lua state. No hard-coded or guessed SKU catalog is bundled. Availability of that live table and actual swaps/progression still require user gameplay validation. Native function names alone were not treated as proof of signatures. No 3.0 PC virtual-reader addresses or functions are used.
