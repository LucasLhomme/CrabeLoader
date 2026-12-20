# DI2 character audio: loader integration and manual editing

Recorded December 5, 2026. This guide preserves the proven shared-slot method and the new experimental separate-file implementation. Do not treat an offline bank check as an in-game result.

## 1. What is proven

DI2 can audibly play a converted DI3 Clu recording. The successful control uses Clu DNA with `LoadAudio = TRN_Sam`, `DialogID = TRS`, native Sam FEV projects, and a converted recording inserted into an existing Sam FSB slot. The varied build replaces 252 of 264 sample slots using 238 source recordings and restores native selection metadata.

The separate-file loader route below is newly implemented. Its native admission hook and complete custom FEV/DLG chain still require an in-game test. It is packaged as an optional mod so disabling it restores the existing game's routing/assets without editing Sam's files.

## 2. Why new files alone are insufficient

The measured DI2 executable has a static 474-entry FEV metadata/admission table and a separate 165-entry FSB table. `TRN_Sam.fev`, `TRS_SamFlynn.fev` and logical `SamFlynn.fsb` are registered; `TRN_Clu.fev` is not. A fresh unregistered project can be refused before any file open. This was supported by native disassembly, a cold-start trace without Clu audio requests, and a control where changing LoadAudio to TRN_Sam immediately produced requests and audible playback.

Adding a string to `locks.lua`, renaming a character, adding a localization key, or merely copying a new FEV/FSB does not populate this native metadata table.

## 3. Manual route A: reproduce the known-working shared Sam slot

This is the tested archive/loose-file editing route **without the new loader admission feature**. It temporarily changes Sam's audio as well as Clu's.

### Character data

In the target installation's own `assets/characters/characters.zip`, edit the applicable Clu DNA entries. The Catalyst installation tested here uses both `trn_clu.dnax` and `pir_jacksparrow_infinite.dnax`. Change only:

```lua
DNA.AgentGadgets.Identification.LoadAudio = "TRN_Sam"
DNA.AgentGadgets.Identification.DialogID = "TRS"
```

Keep Clu's Name (`TRN_Clu`), actor type (`AV_Clu`), models, tools and gameplay data. Some entries are Lua 5.1 bytecode, not text. Do not globally replace a pooled `TRN_Clu` constant: Name and LoadAudio may share it. The research builders decode literal tables, change the intended field, recompile, decode again and verify all other values remain identical.

Use your installation's archive as the base. Do not copy a complete character ZIP from another installation: it can carry unrelated Catalyst, Finn, roster or gameplay changes. Repack only the intended entries and verify every other decompressed member is unchanged.

### Audio files

Keep native Sam FEVs and effects banks. Install the three files from the verified `MappedCluVoice/assets/` stage:

```text
assets/sound/dialog/enu/samflynn_str.fsb
assets/sound/dialog/enu/samflynn_tb.fsb
assets/sound/dialog/in2_samflynn.dlg
```

The DLG here is the original native Sam table, not the earlier repetitive line-100 diagnostic. Preserve native `TRS` sample names and companion `.name` files. Preserve the sample counts (189 `_str`, 75 `_tb`) and bank metadata. This route's installed and original hashes are recorded in `MappedCluVoice/installation.json` and the earlier stage manifests.

Before any replacement, close DI2, back up the current files and character archive, and verify their hashes. Start a fresh game process after changing banks. Test Clu and Sam, since both share the media. Restore the matching backups to undo the test; do not roll back unrelated game archives.

## 4. Loader route B: separate Clu files, Sam preserved

The new optional `di2_clu_audio` mod supplies this tree:

```text
mods/di2_clu_audio/
  mod.json
  main.lua
  patches/identity.lua
  assets/sound/trn_clu.fev
  assets/sound/trn_clu_se.fsb
  assets/sound/trn_cluvoice.fev
  assets/sound/trn_cluvoice_se.fsb
  assets/sound/dialog/in2_cluvoice.dlg
  assets/sound/dialog/enu/cluvoice_str.fsb
  assets/sound/dialog/enu/cluvoice_str.name
  assets/sound/dialog/enu/cluvoice_tb.fsb
  assets/sound/dialog/enu/cluvoice_tb.name
```

The mod patches only Clu DNA at load time:

```lua
LoadAudio = "TRN_Clu"
DialogID = "CLU"
```

The selector requires Clu-related constants, and the patch itself additionally requires `Identification.ActorTypeMask == "AV_Clu"`. Sam DNA is rejected by the patch. The mod adds no roster slot; an existing Clu/Catalyst character route is still required. Its optional `loadAfter` places its assets after `catalyst_project_di2` when present.

Sam's FEV, FSB, NAME, DLG, character archive and save files are not replaced by this mod. Turning the mod off and restarting removes its VFS overrides and runtime DNA patch. If the base installation already has the older manual shared-slot edits, disabling this mod does not undo those pre-existing edits; restore their backups separately.

### Admission alias declaration

The loader recognizes this optional `mod.json` field:

```json
"audioAliases": [
  {"name": "trn_clu.fev", "profile": "trn_sam.fev"},
  {"name": "trn_cluvoice.fev", "profile": "trs_samflynn.fev"},
  {"name": "cluvoice.fsb", "profile": "samflynn.fsb"},
  {"name": "cluvoice_str.fsb", "profile": "samflynn.fsb"},
  {"name": "cluvoice_tb.fsb", "profile": "samflynn.fsb"},
  {"name": "cluvoice_ps.fsb", "profile": "samflynn.fsb"},
  {"name": "trn_clu_se.fsb", "profile": "samflynn.fsb"},
  {"name": "trn_cluvoice_se.fsb", "profile": "samflynn.fsb"}
]
```

These are explicit resource-profile substitutions **only for the admission check**. They do not redirect Clu's actual file opens to Sam. The `_ps` declaration covers an optional request; no nonexistent Sam `_ps` bank is invented or packaged. Effects/profile estimates are borrowed diagnostics, not measured new memory budgets; the original native budget decision is still authoritative.

Rules: at most 32 declarations per mod; simple basenames up to 31 bytes; `.fev` or `.fsb` only; donor and alias must have the same extension and distinct names. Names are normalized to lowercase. A donor must occur in the corresponding native table. Aliases cannot replace a name already in that table. Conflicting donors for one alias refuse feature initialization rather than changing arbitrary native entries.

### Native implementation

The supported executable has PE timestamp `0x58544921`, image size `0x0184D000`. Preferred-image addresses below use base `0x00400000`; the loader adjusts for the actual module base.

- Admission function: preferred VA `0x013F4440`, RVA `0x00FF4440`.
- Expected entry bytes: `83 EC 4C 53 55 8B 6C 24 58 8B 45 04 56 57`.
- FEV table: preferred VA `0x019478D8`, stride 24 bytes.
- FSB table: preferred VA `0x0194A560`, stride 16 bytes.
- Descriptor layout: 20 bytes — command/type at `+0`, filename pointer `+4`, directory pointer `+8`, group pointer `+12`, full-name pointer `+16`.

For a declared custom filename, the detour copies the descriptor and replaces **only the temporary filename pointer** with the donor profile's name while calling the original admission function. It returns that function's decision. The caller retains the original descriptor and uses the custom filename for subsequent file loading. Other requests call the original function unchanged. This does not globally return success, disable the budget check, modify the disk executable, or overwrite its registration tables.

The Audio tab displays initialization status, declared aliases and admission/refusal counters. `di2-probe.log` records bounded lines such as:

```text
AUDIO PROFILE trn_clu.fev uses trn_sam.fev: admitted=1 (actual load path unchanged)
```

`admitted=1` proves only that this native check allowed the request; it does not prove that the FEV or its samples subsequently loaded. `admitted=0` means the original check refused it; investigate rather than forcing it true.

### Important manual-editing boundary

There is currently **no verified archives-only procedure for introducing a new native registration name while also preserving Sam**. A separate-name manual installation needs this loader feature or an equivalently researched native plugin. Do not describe adding a file as registering a project. No standalone disk-EXE patch is supplied; extending native tables correctly would require verified pointer references, metadata and allocation limits, not only a new filename string.

## 5. How the separate audio assets are built

Reproducible local builder: `AudioAudit3/build_separate_clu_audio.py`. It stages files and does not install them.

1. Begin with the preserved original thin `trn_clu.fev`, native full `trs_samflynn.fev`, and native effects banks.
2. Clone the full project as `TRN_CluVoice`. Use equal-width replacements: `TRS_SamFlynn` → `TRN_CluVoice`, `SamFlynn` → `CluVoice`, `samflynn` → `cluvoice`. The top-level thin project remains `TRN_Clu`. Equal widths preserve RIFF/string offsets; all chunk bounds are independently rechecked.
3. Clone the varied converted banks. Change each sample-name prefix `TRS` → `CLU` inside the FSB name table, leaving compressed payloads and selection numbers untouched. Assign distinct deterministic diagnostic bank IDs at bytes 36–51 so the clones do not reuse Sam's identities. These IDs are MD5 of `di2_clu_audio:<label>`; this is the builder's identity scheme, not a claim about the original authoring tool's hash algorithm.
4. Change equal-width `TRS` prefixes to `CLU` in the cloned binary NAME sidecars. Their full format is not reconstructed; no unverified table resizing is performed.
5. Clone the native Sam version-19 DLG, preserve its original line IDs and variation rules, change the bank prefix `TRS\0` → `CLU\0` and equal-width dialogue strings `samflynn` → `cluvoice`. This matches the cloned FEV event names, e.g. `dialog_cluvoice`.
6. Clone effects bank name-table references as needed, without replacing compressed audio bytes. Neither the main game banks nor Sam's files are edited.

The general codec/container reference and FSB bitfields are in `DI2_DI3_AUDIO_TECHNICAL_REFERENCE.md`. Bank writers must update offsets, length/loop metadata and 32-byte alignment when changing payload sizes. Preserve a PCM source WAV and source/target hashes for each conversion.

## 6. Mapping coverage and known limits

`MappedCluVoice/mapping.json` preserves the event-key and per-slot map used by this build: 44 shared event keys, 252 converted slots, 238 unique source recordings. Unequal variation counts use documented cycling, not a verified textual meaning for every take. Reused effort IDs 30 and 31 required a documented effort-preserving heuristic. One target event has no source-key match.

Twelve fallback payloads are still Sam audio: native target IDs 0001, 0002 and 0133–0142. In the separate bank their **names are now CLU-prefixed but their payloads are still Sam**. Prefix/name is not proof of speaker. Match the actual sound against `CluVoiceReference/LISTEN.html` or trace the selected slot before replacing a fallback.

The source dump includes 157 English members and 272 numeric-bank-000 members; the alternate 001 bank is not included in the map/dump. This is English dialogue plus selected effort audio, not a full multilingual port. Subtitle text/timing is a separate integration problem and is not changed here. Idle/spawn selection can be conditional or session-dependent; do not force all idles to repeat simply because only one event has triggered during a short test.

## 7. Test and rollback checklist

1. With the target game closed, back up the installed ASI. Install the compatible loader and `mods/di2_clu_audio` folder. Do not overwrite the target's Sam banks or character ZIP for this route.
2. Fresh launch, enter the Toy Box as Clu. Inspect Audio profile status and `di2-probe.log` for initialization and admission lines.
3. Refresh the Audio browser and inspect observed file-open history. Expected custom names include `trn_clu.fev`, `trn_cluvoice.fev`, `cluvoice_str.fsb`, `cluvoice_tb.fsb`, their NAME tables and `in2_cluvoice.dlg`. Optional missing `_ps` alone is not proof of a failed core route.
4. Test spawn speech, idle, jumping, attack effects, projectiles and damage. Compare reference recordings. Test Sam too: on a previously unmodified base his files and identity should remain native.
5. Record the actual loaded files, selected event/sample where possible, audible result and hashes. A successful resource check, FMOD NOSOUND acceptance and an audible line are three separate outcomes.
6. If Clu becomes silent or loading fails, set this mod's `enabled` to `false` and restart. Restore the pre-feature ASI if needed. Do not remove or replace unrelated mods/saves.

## 8. Evidence and status

- `asset-manifest.json`: generated separate-file hashes and input provenance.
- `validation.json`: build, metadata/payload checks, identity patch tests and validation limitations.
- `test_identity_patch.lua`: verifies only Clu's audio identity changes and Sam is rejected.
- `validate_native_assets.ps1`: external 32-bit NOSOUND custom-project check. The initial attempt could not run because Windows denied its temporary Add-Type assembly; it is not recorded as a successful custom-FEV test.
- Existing trusted native helper accepts the separate `cluvoice_str.fsb`, reports 189 samples and finds CLU0100 at the expected PCM length. Its additional FEV checks concern earlier control FEVs, not this new complete chain.
- `installation.json`, when present, records the actual ASI/mod installation and pre-install hashes. The new separate-name route remains experimental until its in-game result is recorded.
