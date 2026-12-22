# Manual test checklist

Some behaviour can only be observed with Disney Infinity 3.0 running. This file
is where that behaviour is written down, so it is checked deliberately instead
of assumed.

An item belongs here when it cannot be observed without the game: it needs the
engine's Lua state, a real DirectX device, real frame timing, or a real mod
folder on disk. Anything that can be observed without the game belongs in the
automated suite instead (`tests/`, run with `ctest --test-dir build -C Release`)
— a unit test that mocks the engine and then asserts the mock behaved is not a
test of anything.

## How to use this file

1. Build `CrabeLoader.asi` and its `dinput8.dll` bootstrap and drop both into
   the game folder next to `DisneyInfinity3.exe`.
2. Work through every unchecked item under the work orders your change touches.
3. Record the date and the game build you checked against.

Items stay in the file after they pass: a later change can break them again.
Nothing is ever deleted, only re-run.

## Running the automated suite first

```
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -DCRABELOADER_AS_SHARED=ON -DCRABELOADER_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

There is no point checking anything below until that passes.

---

## T5 — mod loading no longer builds Lua by string interpolation

Covered automatically: the chunk text itself, including hostile mod names, in
`tests/lua/test_injection.lua`. What that suite cannot reach is
`LuaCall::runChunkWithArgs`, which needs the game's own `luaL_loadbuffer` and
`lua_pcall` to be hooked before it does anything at all.

- [ ] **A normal mod still initialises.** With a mod in `mods/<name>/`, launch
      the game and confirm the overlay console reports it loading and its
      `onInit` running. Nothing in the log about the module search path.
- [ ] **A mod folder named `Bob's mod` loads.** Rename a working mod's folder to
      `Bob's mod`, launch, and confirm it loads exactly as it did before the
      rename — no Lua syntax error, no "could not extend the Lua module search
      path" line, no silent skip.

## T6 — hot reload revokes mod subscriptions

Covered automatically: the revocation bookkeeping across 50 reload cycles, in
`tests/lua/test_reload.lua`. What that suite cannot reach is frame cost: the
regression it guards showed up as the game getting slower, and only the game
can show that.

- [ ] **Ten reloads do not degrade frame time.** Load a mod that registers a
      `Game.onTick` handler, note the frame time, press F4 ten times, and
      confirm the frame time is where it started. Before the fix each reload
      left the previous generation's handler running, so the tenth frame ran the
      handler ten times.
- [ ] **A reloaded mod's `onTick` still fires.** After those ten reloads,
      confirm the handler is still doing its job — revoking too much looks
      exactly like revoking correctly until something stops working.
- [ ] **`Game.onDeath` still fires after a reload.** With a mod that registers an
      `onDeath` watcher, reload, then die once, and confirm the watcher fires
      once — not zero times (the core death pump was revoked) and not twice (the
      previous generation's watcher survived).

---

## T8/T9 — manifests and load order

- [ ] **Existing mods still load.** `mod.json` is now parsed as real JSON rather
      than scanned for quoted substrings. Launch and confirm every mod in `mods/`
      still appears in the load report with `loaded`.
- [ ] **The new load order is sensible.** Order is now resolved and deterministic,
      sorted by mod id where nothing constrains it, instead of following the
      filesystem. `crabemenu` in particular moves earlier than it used to. Confirm
      nothing depends on the old accidental order.

## T10 — game profile and binary validation

- [x] **PE constants recorded for `di3-gold-steam-1.0`.** `src/domain/game_profile.cpp` carries `timeDateStamp = 0x5851C5D1`, `sizeOfImage = 0x0209B000`, and `checkSum = 0x00000000`.
- [ ] **When a build does not match a known profile, the loader runs degraded** and
      engine-versioned fixes are skipped. Lua mods should still load. Confirm
      that is what you see, and that the log says so in as many words.
- [ ] **On a matching build, the profile matches.** Launch and confirm the log
      names `di3-gold-steam-1.0`, engine-versioned fixes are no longer skipped,
      and Lua hooks still install.

## T11 — configuration and quarantine

- [ ] **F4 and Insert still work with no `crabe.toml` present.** The defaults are
      the values that used to be hardcoded, so a first launch must behave exactly
      as before.
- [ ] **Rebinding takes effect.** Set `[keybinds] hotReload` to another key in
      `Crabe/crabe.toml`, relaunch, and confirm the new key reloads and the old
      one does not.
- [ ] **The window-mode toggle still persists.** Toggle it, restart, and confirm
      the mode survives — it now lives in `crabe.toml`, not
      `crabe_window_mode.cfg`, which is migrated once and then left alone.
- [ ] **A profile disables a mod.** Put a mod's id in a `[profiles.<name>]`
      `enabled` list, set `[general] profile`, and confirm the others do not load.
- [ ] **Quarantine fires on a deliberately broken mod.** A mod whose `onTick`
      always errors should have that callback disabled after ten ticks, and the
      log should say `repeated N times` rather than one line per frame.

## T12 — crash reporter

- [ ] **A broken mod produces a crash report naming it.** Write a mod that
      dereferences nil or otherwise faults, and confirm
      `Crabe/crash-<stamp>.txt` appears next to `DisneyInfinity3.exe` with a
      `.dmp` beside it.
- [ ] **Read the mod attribution carefully — there is a known limit.** A mod that
      faults while *loading* is named in `Active mod`. A mod that faults inside its
      `draw` callback is **not**: Lua picks the mod there, so C++ never learns
      which, and the report shows `Active hook : Loader::dispatchDraw` with
      `Active mod : (none)`. Confirm which case you are looking at before
      concluding the report is wrong.
- [ ] **Thread role is correct for a render-thread fault.** A fault inside
      `Present` should read `Thread role : Render`, not `Script`.
- [ ] **The reporter does not fire on exceptions the game handles itself.** Play
      for a few minutes and confirm no crash report appears and frame time is
      unaffected. The filter is unit-tested, but which codes this game raises per
      frame is something only a play session can measure.

## T13 — hook registry with ownership

Covered automatically: the whole ownership policy, in `tests/cpp/
test_hook_registry.cpp` against `FakeHookBackend` — collision refusal, reverse
order removal, `findCovering` at every boundary, and 100 install/remove cycles
returning the table to its exact prior state. The crash report's attribution is
proved end to end by `ctest -R crabe_crash_report`, which faults for real and
checks the report names the hook covering the faulting address.

What none of that can reach: whether the loader's own hooks still *work*. Every
one of them now goes through the registry, so a mistake there does not fail a
test — it silently stops hooking, and the only symptom is a feature not
happening. Check all four.

- [ ] **The overlay still opens and draws.** Press Insert for the console and F5
      for the mod menu. If `RenderHook::IDXGISwapChain::Present` failed to
      install, the game runs normally and nothing appears at all — no error
      dialog, no visible fault. `loader.log` is where to look: a refusal now
      logs as `HookRegistry: '<name>' ... refused` or `... failed`, with the
      reason spelled out.
- [ ] **Alt-Tab and a resolution change do not crash.** That exercises
      `ResizeBuffers`, whose hook is installed the same way. A black or stretched
      overlay after resizing means the hook went in but the render target was not
      recreated; nothing appearing at all means the hook did not go in.
- [ ] **A controller is still detected.** Plug in a pad and confirm the game
      responds to it, then check `InputHook::XInputGetState` is in the log's hook
      list. The pad working proves nothing on its own — the hook is an observer
      and the game works without it — so this one has to be read from the log.
- [ ] **Mods still load and F4 still reloads them.** Mod loading runs through the
      three `LuaCall::*` hooks; if they failed, no mod runs at all. Press F4 and
      confirm the log says `ModManager: reloading all mods...` followed by the
      mods loading again.
- [ ] **The log lists every hook exactly once, with no collision.** Search
      `loader.log` for `HookRegistry:`. Expect one `installed at 0x...` line
      per hook and **no** `refused` line. A refusal at startup means two of the
      loader's own hooks now overlap — a real defect this registry has just made
      visible for the first time, not a false alarm to be silenced.
- [ ] **A crash report names the hook it died in.** Using the same deliberately
      broken mod as the T12 items, confirm `Crabe/crash-<stamp>.txt` carries an
      `--- Installed hooks ---` section listing each hook with its owner. If the
      fault happened inside the few bytes a hook patched, an `In hook` line
      names it; if it happened in the detour body instead, that line is absent
      and `Active hook` is what identifies it. Both are correct — see the known
      limitation in `CHANGELOG.md` before reporting the absent line as a bug.

---
## Hot-reload ownership — the onInit leak

- [ ] **A mod that subscribes from `onInit` survives repeated reloads without
      doubling.** Write a mod whose `onInit` calls `Game.onTick(...)` and logs a
      line from that tick callback. Press F4 ten times, then read the log: the
      line must still appear once per frame, not eleven times. Before the fix it
      gained one copy per reload.
- [ ] **`onInit` runs once per reload, not twice.** Log a line from `onInit`
      itself and press F4. Exactly one line per press. Any side effect a mod puts
      in `onInit` — a spawn, a memory patch, a file write — was previously
      applied twice on every reload, so check anything of yours that does.
- [ ] **A tick callback registered in `onInit` that keeps throwing disables its
      own mod, not the API.** Make that callback error every frame. After ten
      frames the quarantine message must name your mod. If it names `core`, the
      ownership bracket is not taking effect in the shipped DLL.

## Update check and installer

Covered automatically: the version comparison, every outcome of the check against
fake network, prompt and browser ports, and the `[updates]` config key in
`tests/cpp/test_update_checker.cpp`; every install, update and refusal against a
real temporary folder (including a locked file) in `tests/cpp/test_installer.cpp`.
What those cannot reach is what a person sees: the dialogs, and the box above a
running game.

- [ ] **The update box appears above the game and "No" is the default.** With
      the game running in borderless mode, then again in windowed mode, run
      `update_probe.exe --current 0.1.0 --fake-latest v9.9.9 --no-open`. The
      box must be visible and in front of the game, and Enter must answer No.
      A failure is a box hidden behind the game or one that minimises it.
- [ ] **Yes opens only the releases page.** Same command without `--no-open`,
      answer Yes. The browser must open `.../CrabeLoader/releases/latest` and
      nothing else.
- [ ] **No network means no box.** Disable the network adapter and launch the
      game. `loader.log` must hold one `UpdateChecker: could not reach the
      release server` line and the game must start normally.
- [ ] **The game never waits for the check.** Block `api.github.com` in the
      hosts file, launch, and compare the time to the main menu with
      `[updates] check = false`. A difference of more than a second means the
      check is on the wrong thread.
- [ ] **`check = false` makes no request at all.** With it set, `loader.log`
      must say the check is disabled and a packet capture must show no traffic
      to `api.github.com`.
- [ ] **The installer finds the game and asks before touching it.** Run
      `CrabeInstaller.exe` with Steam installed. The detected folder must be
      the right one, and Cancel must leave every file untouched.
- [ ] **A wrong folder is explained, not installed into.** Choose a folder
      without `DisneyInfinity3.exe`. The message must name the missing file and
      the dialog must open again.
- [ ] **Both languages read correctly.** Run the installer on a French and on
      an English Windows UI language. No `?` or mojibake in either, and the
      readme in `mods/` must show its accents in Notepad.
- [ ] **A running game blocks an update cleanly.** With the game open, run the
      installer to update. It must ask you to close the game (detail: "Disney
      Infinity 3.0 is running") before touching anything, and `dinput8.dll`,
      `CrabeLoader.asi`, the game's `bink2w32.dll` and the game must be
      exactly as before, with no `.crabe-new` or `.crabe-old` file left over.

## 1.1 — CrabeLoader installs as CrabeLoader.asi and a dinput8.dll bootstrap

Covered automatically: every install plan (fresh install, update, the upgrade
from a 1.1 development single-file `dinput8.dll`, a foreign `dinput8.dll`, a
foreign `CrabeLoader.asi`, migration from 1.0, an old CrabeLoader whose backup
is gone), swapped or bad payloads, the roll-back when either file is locked
part-way, and the name ranking that decides which of two loaded copies runs the
loader, in `tests/cpp/test_installer.cpp`; how the bootstrap starts
`CrabeLoader.asi` (started, missing, refused, crashed, broken file) and the two
version-resource markers, in `tests/cpp/test_bootstrap.cpp`. What those suites
cannot reach is the game itself loading the bootstrap, the bootstrap's patch on
the game's entry point, DirectInput going through it, another ASI loader
starting CrabeLoader, and Steam's file check.

- [ ] **A fresh install works on a vanilla folder.** Start from a folder Steam
      has just verified, run the installer, and confirm `dinput8.dll`,
      `CrabeLoader.asi` and `mods/` appear and no game file changed
      (`bink2w32.dll` keeps its size and date, no `bink2w32_orig.dll` appears).
      A failure is any renamed game file.
- [ ] **The game starts with only the bootstrap and the loader.** In a folder
      holding just the game, `dinput8.dll` and `CrabeLoader.asi`, launch. The
      overlay must open with Insert and mods must load. A game that starts
      without CrabeLoader, or a `Bootstrap:` line in `loader.log`, means the
      bootstrap did not start the loader.
- [ ] **Without CrabeLoader.asi, the game starts without CrabeLoader.** Delete
      (or rename) `CrabeLoader.asi` and launch. The game must reach its main
      menu normally, with no overlay, and `loader.log` must end with a
      `[WARNING] Bootstrap:` line saying `CrabeLoader.asi` is not next to the
      game. A crash or a missing warning is a failure.
- [ ] **A 1.0 install migrates.** Start from a 1.0 install (CrabeLoader in
      `bink2w32.dll`, the game's own in `bink2w32_orig.dll`) and run the
      installer. Afterwards `bink2w32_orig.dll` must be gone, `bink2w32.dll`
      must be the game's own again (no CrabeLoader description in its file
      properties), and `dinput8.dll` and `CrabeLoader.asi` must be there. The
      game must still play its Bink videos.
- [ ] **A 1.1 single-file install upgrades.** Start from a folder where
      `dinput8.dll` is a 1.1 development single-file CrabeLoader and run the
      installer. Afterwards `dinput8.dll` must be the bootstrap (file
      description `CrabeLoader Bootstrap for Disney Infinity 3.0`) and
      `CrabeLoader.asi` must be there.
- [ ] **A foreign `dinput8.dll` is refused untouched.** Put any `dinput8.dll`
      that is not CrabeLoader's (an `.asi` loader, or a copy of the system one)
      in the folder and run the installer. It must refuse, say that an ASI
      loader can start `CrabeLoader.asi` if it is copied next to the game, and
      otherwise tell you to move or delete that file. The folder must be
      exactly as before.
- [ ] **A foreign `CrabeLoader.asi` is refused untouched.** Put any file that is
      not CrabeLoader under the name `CrabeLoader.asi` and run the installer. It
      must refuse and tell you to move or delete that file, and the folder must
      be exactly as before.
- [ ] **The log names the loader.** Launch the game and read the first line of
      `loader.log`. It must say `loaded as CrabeLoader.asi`. Any other name means
      a different copy is running the loader.
- [ ] **Keyboard and mouse still work in game.** Move, open the menus and click
      through them with keyboard and mouse. The game reaches DirectInput through
      the bootstrap's forwarding now, so dead input, or a crash on the first key
      press, means a forwarder is wrong.
- [ ] **Another ASI loader can start CrabeLoader.** Install Ultimate ASI Loader
      as `dinput8.dll` (no CrabeLoader bootstrap) and copy only
      `CrabeLoader.asi` next to `DisneyInfinity3.exe`. Launch: the overlay must
      open, mods must load, the first line of `loader.log` must say
      `loaded as CrabeLoader.asi`, and `loader.log` and `Crabe/` must be next to
      the executable. An `.asi` in `scripts/` must show as `already_loaded`, not
      loaded twice. Repeat with `CrabeLoader.asi` in `scripts/`: the log and
      `Crabe/` must still be next to the executable.
- [ ] **Steam's file check leaves CrabeLoader in place.** Run *Verify integrity
      of game files* in Steam, then launch. `dinput8.dll` and `CrabeLoader.asi`
      must still be there and the log must again say `loaded as CrabeLoader.asi`.
      Steam re-downloading anything is a sign a game file was changed.

## 1.1 — native .asi plugins

Covered automatically: `[plugins]` in `crabe.toml`, discovery order and every
skip reason (setting off, `skip` list, mod disabled by profile, ignored mod
folders), the PE check that refuses 64-bit and non-DLL files, and real loads of
two probe plugins (one starts, one returns `FALSE` from `DllMain`), in
`tests/cpp/test_asi_plugins.cpp`; `Crabe.Plugins` in
`tests/lua/test_plugins_api.lua`. What those suites cannot reach is the detour
on the game's own entry point and a real plugin running inside the game.

- [ ] **A plugin loads before the game starts.** Put a 32-bit `.asi` in
      `scripts/` and launch. `loader.log` must show `AsiLoader: loaded <name>
      (scripts)` before any `RenderHook` line, and no warning that the entry
      point could not be detoured.
- [ ] **A broken plugin does not stop the game.** Put a 64-bit `.asi` (or a
      text file renamed `.asi`) in `plugins/`. The game must start, and the log
      must give the reason it was refused.
- [ ] **`[plugins].asi = false` loads nothing.** Set it, launch, and confirm
      every `.asi` is logged as skipped and none is in the process.
- [ ] **A plugin using the plugin API talks to Lua.** Build a plugin that
      exports `CrabePluginInit`, calls `setValue(api, "test.key", "hello")` and
      `runLua(api, "Crabe.write('from plugin')")`. In game, `loader.log` must
      show `PluginApi: <name> started with plugin API v1` and `from plugin`,
      and `=Crabe.Plugins.get("test.key")` in the console must print `hello`.
- [ ] **Lua sees the list.** From the console, run
      `for _, p in ipairs(Crabe.Plugins.list()) do Crabe.write(p.file .. " " .. p.status) end`
      and compare with the log.

## The engine's figure registry

Physical Disney Infinity base support moved to a separate plugin project. The
checks below cover the engine's own figure registry (`Crabe.Gateway`) and what
the game does with a figure.

- [ ] **The bridge resolves.** Launch the game. `loader.log` must hold
      `EngineGateway: resolved (...)` and no `does not have the expected shape`
      line. A refusal means the build differs from the measured one.
- [ ] **A physical figure becomes the played character with its own level.**
      In a world, place a figure on Player 1. The character must change, and its
      level and skills must be the figure's, not the virtual reader's.
- [ ] **Lifting it gives the virtual reader's character back.** Remove the
      figure. The previous character must come back, and `loader.log` must show
      `virtual reader avatar ... restored`.
- [ ] **The game's saves are seen.** With the figure on the base, gain some
      experience. `loader.log` must show `the game saved level ...` once the game
      saves. Note when it happens (level up, checkpoint, world change).
- [ ] **Hub, Toy Box and a playset all accept the figure.** Repeat the placement
      in each. A failure is a figure the game ignores or rejects as invalid.
- [ ] **A save reaches the figure intact.** Only with a backup of the figure:
      turn "Save progress to figures" on, gain experience, wait for the save,
      then lift and replace the figure. It must come back with the new level,
      and `loader.log` must show `written and verified`.

## 1.2 — world map tools, crowds, traffic lanes, and 3D debug wireframes

Covered automatically: `EngineLights` vtable/sRGB guards (`test_lights`),
Present-time 3D `DrawBuffer` projection and near-plane clipping
(`test_draw_primitives`), `ScriptCall` / `HashKey` marshaling
(`test_hash_key_and_script_call`), and all Lua state machines, pooling, and
Bezier corner fillets (`test_lights.lua`, `test_zones.lua`,
`test_navigation.lua`, `test_events_director.lua`, `test_debug.lua`,
`test_crowd.lua`, `test_traffic.lua`). What those suites cannot reach is real
engine rendering, live camera `ViewProj` alignment, and actor physics in a
loaded Toy Box or Play Set.

- [ ] **3D wireframes track world geometry with zero camera lag.** Enable `3D
      Wireframe Overlay` in **Dev / Map Debug** and rotate the camera rapidly
      around a sphere/box zone trigger or vehicle bounding box. The wireframe
      must stay locked to the world floor with no 1-frame rubber-banding.
- [ ] **Live world lights and sky blends apply without reloading the map.** On
      a map with named `Renderer::Light` nodes and valid `realms/`, update
      intensity/color/falloff and run `Game.BlendToSky(realm, 2.5)`. Invalid
      realm names must return `false` cleanly instead of blackening the sky.
- [ ] **Crowds and traffic lanes stream, turn smoothly, and despawn cleanly.**
      Register a crowd group and a looped traffic lane: pedestrians must walk
      along routes within `spawnRadius`, vehicles must round 90-degree corners
      smoothly via Bezier fillets, and clearing groups/lanes or hot-reloading
      must despawn active and pooled actors via `Game.KillActor`.

## Adding to this file

New work orders append a section of their own, in the same shape:

```markdown
## T<n> — <what the change was>

Covered automatically: <what the suite already proves, and where>.

- [ ] **<Short claim.>** <How to check it, and what a failure looks like.>
```

Say what a failure looks like, not just what to do. An item nobody can fail is
not worth checking.
