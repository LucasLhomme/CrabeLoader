# DI2 CrabeLoader Audio browser — preview 0.4

Built December 5, 2026 from the local `G:\GitHub\CrabeLoader\2.0` v0.25 source snapshot. Source and build are preserved under this folder. This adds an **Audio** tab to the loader's existing F5 overlay.

Version 0.4 adds opt-in `audioAliases` mod declarations for separate audio assets whose names are missing from DI2's native metadata/admission tables. It checks the measured executable and native function fingerprint, validates donor profiles and alias conflicts, and calls the original admission check with a temporary donor-name descriptor. Actual file paths remain custom; native budget refusals are preserved. The Audio tab shows status/counters. No alias is active without an enabled mod declaring it. The Clu example and full manual-editing workflow are in `CluCompleteness/AudioAudit3/SeparateCluAudio/` in the research workspace; the new separate route is experimental until tested in-game.

Version 0.3 reads native sample names directly from bounded FSB5 v1 name tables when available, rather than relying only on FMOD retaining names at runtime. Rows show a one-based sample number, name and duration. If no usable name exists, a bank filename/sample-number fallback is displayed. These are bank sample identifiers, not necessarily standalone WAV filenames or character/speaker labels.

Version 0.2 adapts 3.0's DirectInput capture approach. The focused overlay in MENU mode blocks keyboard/mouse state and buffered input as well as mouse/raw/window messages. F5 closes the overlay; F6 restores gameplay input with the UI visible. Held menu buttons/keys remain blocked until released after closing. Controller input is unchanged. Alt-Tab/focus loss disables the capture predicate. The Main tab reports hook installation status.

Input validation: policy tests passed for axes/buttons/keyboard, buffered events, release latches, null buffers and unsupported layouts. A separate-process native test passed real DirectInput device discovery and hook installation and preservation of failed unacquired reads. Actual in-game camera/attack suppression still requires user verification.

## Use

1. Launch the F: DI2 installation with CrabeLoader and enter a Toy Box.
2. Press **F5**, then select **Audio**. Use **F6** if you need the free mouse pointer.
3. Click **Refresh loaded audio** to query FMOD's current projects and bank references.
4. Open **Sound files opened this session**, filter for `samflynn`, `clu`, or another name, and select an `.fsb`. This includes externally loaded dialogue banks seen by the file hook.
5. Alternatively select a FMOD bank reference, choose a resolved backing file, and click **Open selected file for preview**.
6. Select a sample and click **Play selected sample**. Set volume as needed. **Stop preview** stops this browser's channel; previews also stop after 15 seconds while the gameplay script hook continues ticking.
7. **Export snapshot** writes `audio-browser-snapshot.json` beside the game executable, with projects, bank-reference counts/memory, observed sound files and the selected preview's sample list.

Refresh after character/world changes. If the overlay says it is waiting for the gameplay script thread, leave any paused game menu and return to the Toy Box. The renderer queues commands; FMOD actions execute through the existing active gameplay Lua hook.

## Scope and accuracy

- **Loaded FMOD projects / bank references:** a live metadata snapshot from EventSystem APIs. A project reference does not guarantee all wave data is resident; memory/reference counts are displayed.
- **Sound files opened this session:** successful read-open history from the existing VFS hooks, not proof that each file remains loaded or belongs only to the current Toy Box. Includes `.fev`, `.fsb`, `.dlg`, and `.name`; only `.fsb` files can be selected for sample playback. Failed opens and writes are not added. History is bounded to 4,096 unique paths.
- **Preview:** opens a separate streaming handle for the selected on-disk bank. It does not reuse/release the game's own bank handles and does not change audio assets. Preview opens can themselves appear in the observed-file history.
- **Backing-file resolution:** searches `assets/sound` and English `assets/sound/dialog/enu` using the bank basename and known `_str`, `_tb`, `_ps`, `_se` variants. These are explicit on-disk candidates, not assertions that every candidate is loaded. Observed VFS paths can preview redirected files directly. Memory-only or unobserved banks and other-language aliases may not resolve.
- **Raw sample playback:** 2D at adjustable volume, bypassing event selection, subtitles, actor conditions and dialogue cooldowns. The current preview limit is 15 seconds; longer music/lines are cut short. This is not an event trigger/debugger.
- Sample names are native names from the bank. In the Clu shared-slot test, names such as `TRS0101` can contain Clu recordings; consult the conversion mapping to distinguish content from slot name. The F: game retains its own assets, so its Sam recordings remain its own unless separately modified.
- The panel supports the measured Win32 DI2 Gold build only (timestamp `0x58544921`, image size `0x0184D000`). Native manager lookup accounts for module relocation. FMOD exports must all resolve or actions remain unavailable.
- This build uses the game's existing audio system. It never initializes a second game audio system, patches native project registration, automatically plays a bank, or stops world sounds.

## Validation completed

- Release Win32 ASI and native harness compiled with MSVC.
- External harness using DI2's original FMOD 4.44.38 DLLs: project name and bank-reference enumeration, streaming bank open, 189 sample names, native `TRS0100` lookup, NOSOUND start/stop, invalid-index rejection, close and re-query all passed.
- Live Win32 VFS regression in an isolated test process: ANSI/Unicode reads, redirection, write pass-through, successful-open observation, failed-open exclusion and preservation of `ERROR_FILE_NOT_FOUND` passed.
- In-game rendering, audible preview and scene-transition behavior still require user verification. No claim of exhaustive engine sound residency is made.

Build command:

```powershell
cmake -S "F:\DisneyInfinityPortalTest\DI2AudioBrowser\Source" -B "F:\DisneyInfinityPortalTest\DI2AudioBrowser\Build" -G "Visual Studio 18 2026" -A Win32 -DCRABE_DI2_DEPENDENCY_ROOT="F:/DisneyInfinityPortalTest/CrabeLoaderCompatibilityResearch/Build/_deps" -DCRABE_DI2_BUILD_TESTS=OFF
cmake --build "F:\DisneyInfinityPortalTest\DI2AudioBrowser\Build" --config Release --parallel 4
```

The temporary native integration and VFS harnesses are built as `test_audio_browser_native.exe` and `test_audio_vfs.exe`. The former uses NOSOUND and does not attach to the running game.

## Installation and rollback

The package replaces `CrabeLoader.asi` in an existing DI2 CrabeLoader installation; its existing `dinput8.dll` bootstrap remains required. Do not copy it into DI3. Close the target game first and back up the old ASI. `installation.json` records the actual target, backup and hashes when installed. Restore the backed-up ASI with the game closed to remove the feature. It does not require changing any FSB, FEV, DLG, character ZIP, mod enablement or save.

## ABI references

The API declarations and data layouts were checked against Firelight's FMOD Ex header (copyright Firelight Technologies), available in this [preserved SDK header](https://github.com/thibaudcolas/icopter/blob/master/Classes/engine/sound/FMOD%20Libraries/Headers/fmod_event.h), and verified against the game's native DLLs. This is FMOD Ex EventSystem, not the newer FMOD Studio API.
