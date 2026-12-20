# CrabeMenu DI2 category expansion - 0.7.0-preview.1

Adds working category controls to the existing DI2 preview without replacing
CrabeLoader.asi. Based on the F: DI2 installation and current local DI2 source.
Original CrabeMenu concept/categories: Lucas Lhomme.

- Spawners: load a Toy Box with a playable character and keep the in-game editor
  closed. Open F5, choose **Spawners**, click **Refresh placeable items**, and
  select an inventory entry. Set a count from 1 to 10, then click **Spawn selected
  item**. For absolute placement, enable **Use world coordinates** and enter X,
  Y and Z. Otherwise the game chooses its normal placement position.
- The placement request uses DI2's own inventory RRO lookup and editor functions.
  Items available for placement depend on the active inventory and world.
  Refresh after changing worlds. **Open Toy Tree menu** opens the game's
  Play Sets, Toy Box, and Toy Box Games categories. Close F5 to interact with
  that menu. Use **Spawn selected item** for direct placement.
- Undo Last Spawn Batch: after placing items with CrabeMenu, click **Undo Last
  Spawn Batch** in **Spawners**. It requests deletion for the last batch's
  tracked objects, skipping handles that no longer resolve to the original
  object. Use it in the same Toy Box session with the same active character.
  It requires the loader build with native spawn tracking and applies only to
  placements made after installing that build. Some placements may be
  untracked if the game does not immediately return a resolvable object.
- Animations: browse/filter 4,630 choreography archive names from DI2; request a
  selected choreography once using PlayAwardCho(hostPlayer, name). Select an
  animation appropriate to the current character. No autoplay or loop.
- World: read current world and five graphics settings, stage checkbox changes,
  apply them explicitly, and request return to hub with a duplicate-click guard.
  Free camera, sky changes and arbitrary world loading remain unmapped.
- Speedrun: a manual practice timer and splits using the native pausable game
  clock. Hidden-overlay updates continue; world changes or clock resets pause it.
  This is not real-time timing, autosplitting, game-speed changes or a bypass.
- Settings: save/reload/reset menu search filters in mods/crabemenu/settings.ini.
  Preferences are parsed as data; cheats/playback/timers never start from them.
  Native loader hotkey remapping remains unavailable.

Player/Hero, Cheats and Mods tabs remain in place. Gameplay changes require
explicit button actions. No DI3 addresses are copied, no archives/saves changed,
and no loader rebuild is required. Unsupported natives report unavailable or a
status error in the current Lua state instead of guessing a memory address.

Installation: copy the four Lua/manifest files and this README into an existing
mods/crabemenu folder with the game closed, then restart. Preserve settings.ini
if present. F5 opens the loader/menu. The deploy record in the research workspace
records the exact installation and original-file backups. To roll back restore
the backed-up main.lua/mod.json; newly added category/catalog files are then inert.

Validation: existing Lua lifecycle, no-auto-action, Sparks/health/stealth tests
pass. New Lua tests check argument counts, missing/invalid bindings, catalogue
membership, explicit video writes, transition cooldown, hidden timer updates,
world/clock resets, and preference round trips/malformed values/write failures.
These are isolated tests, not live in-game acceptance. Playback, native picker,
return-to-hub and graphics behavior still require an in-game test.

Direct placement follows the shipped DI2 catalog.lua PC call sequence. Lua tests
cover default and coordinate placement, repeat counts, world changes, unavailable
bindings, and cleanup after a rejected ghost. Visible placement still needs an
in-game check.
