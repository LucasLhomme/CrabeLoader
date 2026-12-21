# Repository Tools & Build Utilities

A complete developer reference for the internal tools, code generators, asset pipeline scripts, and CI linters **tracked directly inside the CrabeLoader repository** (`tools/` and `src/cli/`).

---

## 1. Tooling Inventory (Tracked in Repository)

The CrabeLoader repository contains a suite of Python, C++, and CMake tools designed to automate character creation, figure registry cryptography, API embedding, and code quality enforcement:

| Tool Path | Language | Primary Purpose |
| :--- | :--- | :--- |
| [`tools/character_pipeline/build_character.py`](../../tools/character_pipeline/build_character.py) | Python 3.9+ | End-to-end CLI to clone, retarget, and generate standalone playable character mods. |
| [`tools/character_pipeline/make_icon.py`](../../tools/character_pipeline/make_icon.py) | Python 3.9+ | Converts square PNG portraits into Octane `.tbody` DDS textures and 80-byte `.mtb` descriptors. |
| [`tools/di3_gateway/di3_gateway.py`](../../tools/di3_gateway/di3_gateway.py) | Python 3.8+ | Reads, decrypts, and edits encrypted AES-128-CBC figure registry (gateway) files. |
| [`tools/embed_api.py`](../../tools/embed_api.py) | Python 3.8+ | Compiles `src/api/*.lua` into `include/application/embedded_api.hpp` byte arrays. |
| [`tools/embed_api_def.py`](../../tools/embed_api_def.py) | Python 3.8+ | Generates EmmyLua definitions and C++ headers for IDE autocomplete and CLI validation. |
| [`tools/generate_choreography_catalog.py`](../../tools/generate_choreography_catalog.py) | Python 3.8+ | Scans shipped choreography archives and generates `src/api/30_choreographies.lua`. |
| [`tools/check_headers.py`](../../tools/check_headers.py) | Python 3.8+ | CI linter enforcing the strict 3-line file description header format across all source files. |
| [`tools/verify_rvas.py`](../../tools/verify_rvas.py) | Python 3.10+ (stdlib) | Verifies RVAs across `src/domain/game_profile.cpp` and `docs/rva_reference.md` offline or against PE sections (`--exe`). |
| [`tools/log_summary.py`](../../tools/log_summary.py) | Python 3.10+ (stdlib) | Summarizes the latest CrabeLoader session from `loader.log` (and optional `diagnostics.jsonl`). |
| [`tools/asset_validator.py`](../../tools/asset_validator.py) | Python 3.10+ (stdlib) | Validates binary mod assets (`.dct`, `.tbody`, `.mtb`, `.sx`, `.dds`) with optional Scaleform checks. |
| [`tools/convert_dct.py`](../../tools/convert_dct.py) | Python 3.10+ (stdlib) | Converts console DCT localization dictionaries (`v0x3000`) to PC Win32 (`v0x2000`). |
| [`tools/build_clean_install.py`](../../tools/build_clean_install.py) | Python 3.10+ (stdlib) | Creates an isolated vanilla game install via NTFS hard links (with copy fallback) and optional mod zip overlay. |
| [`tools/steam_manifest.py`](../../tools/steam_manifest.py) | Python 3.10+ (stdlib) | Parses Steam depot manifests (`0x71F617D0`) and verifies game file sizes and optional SHA-1 digests. |
| [`tools/symbol_indexer.py`](../../tools/symbol_indexer.py) | Python 3.10+ (stdlib) | Indexes MSVC x86 PE32 RTTI metadata and VFTable candidates into JSON and supports `find`/`inspect`. |
| [`tools/qa_runner.py`](../../tools/qa_runner.py) | Python 3.10+ (stdlib) | Launches a Windows executable on an isolated hidden Win32 desktop (`CreateDesktopW`) for automated QA. |
| [`tools/build_stamp.cmake`](../../tools/build_stamp.cmake) | CMake | Injects git commit hash, build timestamp, and compiler flags into the binary. |
| [`src/cli/` (`crabe-cli`)](cli.md) | C++23 | The official CrabeLoader CLI tool for mod scaffolding, validation, dependency resolution, and API typo checking. |

---

## 2. Character Creation Pipeline: `build_character.py` & `make_icon.py`

Located under `tools/character_pipeline/`, these tools automate the entire workflow of turning a vanilla actor into a standalone custom character mod.

### 2.1. Fast-Track CLI Usage
```powershell
python tools/character_pipeline/build_character.py `
    --base EMP_Luke `
    --name SOR_Sora `
    --mod sora `
    --icon path/to/icon.png `
    --deploy
```

### 2.2. Pipeline Execution Steps:
1. **Extraction**: Unpacks the base actor's model from `assets/characters/<base>/<base>.zip` and `.dnax` from `assets/characters/characters.zip`.
2. **Binary Byte-Preserving Retargeting**:
   * Clones `.bent`, `.oct`, `.mtb`, `.vbuf`, `.ibuf`, and `.dnax`.
   * Strictly enforces that `--name` and `--base` have the **exact same string length** (e.g. `SOR_Sora` and `EMP_Luke` are both 8 characters) to allow direct in-place binary patching without corrupting Octane scene graph offsets.
   * Modifies body material name so the clone receives its own unique 64-bit texture hash.
3. **HUD Icon Generation (`make_icon.py`)**:
   * Reads a 256×256 or 512×512 PNG image.
   * Compresses it into DirectDraw Surface (DDS DXT5) with mipmaps.
   * Prepends the 16-byte Octane `.tbody` header.
   * Generates the companion 80-byte `.mtb` descriptor.
4. **Manifest Creation**: Generates `mod.json` with the required `character` block.
5. **Deployment**: Deploys the completed mod to `mods/<mod>/`.

---

## 3. Gateway & Figure Registry Tool: `di3_gateway.py`

The gateway is the game's **encrypted figure registry** (`assets/characters/gateway*.zip`). It maps a `sku_id` into a recognized Disney Infinity figure. Without a valid registry entry, the game refuses to play the character, displaying *"Figurine Disney Infinity manquante"*.

Each slot is encrypted with **AES-128-CBC** (`KEY = 000102030405060708090a0b0c0d0e0f`, `IV = 0123456789012345`) and PKCS7 padding.

### 3.1. Available Commands

```powershell
# 1. Verify cryptography reproduces existing gateway files byte-for-byte
python tools/di3_gateway/di3_gateway.py check --game "<GameRoot>"

# 2. List all registered AVATAR slots across all installed playsets
python tools/di3_gateway/di3_gateway.py list --game "<GameRoot>"

# 3. Decrypt and dump every slot into readable text
python tools/di3_gateway/di3_gateway.py dump --game "<GameRoot>"

# 4. Find unused SKU IDs in the safe range
python tools/di3_gateway/di3_gateway.py freesku --game "<GameRoot>"

# 5. Add a new character slot by cloning an existing base slot
python tools/di3_gateway/di3_gateway.py add --game "<GameRoot>" `
    --sku 1000340 --name SOR_Sora --clone-from 1000201 --write
```

---

## 4. API Code Generator: `embed_api.py` & `embed_api_def.py`

CrabeLoader embeds its entire Lua runtime API directly into the binary DLL/ASI so the loader has **zero external disk dependencies** at startup.

### 4.1. How `embed_api.py` Works:
1. Iterates through all scripts in `src/api/*.lua` in alphabetical order.
2. Strips UTF-8 Byte Order Marks (BOMs).
3. Sanitizes file names into valid C++ variable identifiers (`00_core.lua` -> `mod_00_core_lua`).
4. Generates `include/application/embedded_api.hpp` containing `inline constexpr unsigned char` byte arrays.

```powershell
python tools/embed_api.py
```
During compilation, CMake automatically runs `embed_api.py` whenever any file in `src/api/` is modified.

### 4.2. API Definitions Generator: `embed_api_def.py`
Generates `include/cli/embedded_api_def.hpp` and EmmyLua definition tables used by `crabe-cli` to validate mod scripts for typos and nonexistent API functions before launching the game.

---

## 5. Choreography Catalog Generator: `generate_choreography_catalog.py`

In vanilla Disney Infinity 3.0, the game contains thousands of animation choreographies (emotes, victory dances, cutscenes) stored in `assets/choreographies/*.zip`.

Historically, mods attempted to scan this directory at runtime using `io.popen("dir ...")`, which blocked the game thread for several seconds and caused stutter.

### Solution:
`generate_choreography_catalog.py` scans the game directory once and pre-compiles all choreography names into a single indexed string inside `src/api/30_choreographies.lua`:

```powershell
python tools/generate_choreography_catalog.py "<GameRoot>"
```
At runtime, `Game.ListChoreographies()` and `Game.PlayChoreography(name)` provide O(1) instantaneous access with zero disk I/O.

---

## 6. Header Format Linter: `check_headers.py`

To maintain documentation integrity across the codebase, CrabeLoader enforces a strict 3-line description header on every source file.

### Required Header Format:
```cpp
/*
** CrabeLoader
** File description:
** <Line 1: exact responsibility of this file>
** <Line 2: constraint or architectural mechanism the reader must know>
** <Line 3: what this file deliberately does not do, or defers to>
**
** Authors: @LucasLhomme
*/
```

### Running the Linter:
```powershell
# Checks all files; returns exit code 1 if any file fails
python tools/check_headers.py

# Lists every source file currently in scope
python tools/check_headers.py --list
```
This script runs in GitHub Actions CI to guarantee that no un-commented or improperly formatted files are merged.

---

## 7. Official Command-Line Interface: `crabe-cli`

Compiled from `src/cli/`, `crabe-cli` is the command-line utility for modders and automated pipelines (see [cli.md](cli.md) for full details):

```powershell
# Scaffold a new mod directory with mod.json and main.lua
crabe-cli new-mod com.example.my-mod --name "My Mod" --dir mods/my_mod

# Validate mod manifest, entry script, .asi PE32 exports, and .ini ASCII encoding
crabe-cli validate mods/my_mod

# Run the real dependency resolver against a mods directory
crabe-cli resolve mods

# Check Lua files for typos against embedded docs/crabe_api.def.lua
crabe-cli check-api mods/my_mod/main.lua
```

---

## 8. Clean-Room Maintenance & QA Utilities

All eight utilities below use pure Python standard library with zero external dependencies (Python 3.10+):

### 8.1. `verify_rvas.py` — RVA Consistency & PE Section Verifier
Validates formatting, counts, duplicate symbols, and `-0x400000` mismatches between `src/domain/game_profile.cpp` and `docs/rva_reference.md`, and checks PE sections read-only when `--exe` is provided.
```powershell
python tools/verify_rvas.py
python tools/verify_rvas.py --exe "<GameRoot>/DisneyInfinity3.exe"
```

### 8.2. `log_summary.py` — Latest-Session Log Summarizer
Scans backwards from the end of `loader.log` in chunks so large multi-session logs summarize cleanly with `[xN]` deduplication counts.
```powershell
python tools/log_summary.py
python tools/log_summary.py path/to/loader.log --grep "VfsHook|ERROR"
python tools/log_summary.py --max-lines 40 --diagnostics diagnostics.jsonl
```

### 8.3. `asset_validator.py` — Binary Mod Asset Validator
Checks `.dct` (`DICT` magic, PC version `0x2000`), `.tbody`, `.mtb`, `.sx`, and `.dds` files for structural defects and optional Scaleform linear/sRGB checks. Exit codes: `0` clean, `1` errors, `2` warnings with `--strict`.
```powershell
python tools/asset_validator.py mods/my_mod
python tools/asset_validator.py mods/my_mod --scaleform --strict
python tools/asset_validator.py mods/my_mod --scaleform --fix-scaleform-srgb
python tools/asset_validator.py mods/my_mod --json
```

### 8.4. `convert_dct.py` — Console-to-PC DCT Dictionary Converter
Converts console DCT localization dictionaries (`v0x3000`, 24-byte header, 8-byte entries) to PC Win32 (`v0x2000`, 32-byte header, 12-byte entries) with optional button tag remapping.
```powershell
python tools/convert_dct.py input.dct -o output.dct
python tools/convert_dct.py input.dct --in-place --no-remap-buttons
python tools/convert_dct.py input.dct -o output.dct --strict
python tools/convert_dct.py --batch-dir path/to/lang
```

### 8.5. `build_clean_install.py` — Hard-Link Clean Install Builder
Creates an isolated vanilla game copy using NTFS hard links (`os.link`, falling back to `shutil.copy2`), writes `steam_appid.txt` (default `541670`), and optionally overlays a mod zip after zip-slip validation.
```powershell
python tools/build_clean_install.py --src "<vanilla_dir>" --dest "<clean_dir>"
python tools/build_clean_install.py --src "<vanilla_dir>" --dest "<clean_dir>" --mod-zip mod.zip
python tools/build_clean_install.py --src "<vanilla_dir>" --dest "<clean_dir>" --dry-run --force
```

### 8.6. `steam_manifest.py` — Steam Depot Manifest Verifier
Decodes binary Steam depot manifests (`0x71F617D0`) and verifies game file sizes and optional streaming SHA-1 digests.
```powershell
python tools/steam_manifest.py --manifest depot.manifest --list --limit 20
python tools/steam_manifest.py --manifest depot.manifest --game-dir "<GameRoot>"
python tools/steam_manifest.py --manifest depot.manifest --game-dir "<GameRoot>" --quick --json
python tools/steam_manifest.py --manifest depot.manifest --game-dir "<GameRoot>" --include "*.dll"
```

### 8.7. `symbol_indexer.py` — PE32 RTTI & VFTable Indexer
Parses Win32 PE32 headers, scans `.data`/`.rdata` for MSVC x86 TypeDescriptors, links `RTTICompleteObjectLocator` entries, and indexes VFTable candidates into JSON.
```powershell
python tools/symbol_indexer.py index --exe path/to/app.exe -o symbols.json
python tools/symbol_indexer.py find --db symbols.json SampleClass --limit 20
python tools/symbol_indexer.py find --db symbols.json 0x00002020
python tools/symbol_indexer.py inspect --db symbols.json SampleClass --max-slots 32
```

### 8.8. `qa_runner.py` — Hidden Win32 Desktop QA Runner
Runs a Windows executable on an isolated hidden Win32 desktop (`CreateDesktopW`, default `CrabeQA_Hidden`), waits up to `--timeout` seconds, sends `WM_CLOSE` cleanly, and terminates only the spawned child process as a last resort.
```powershell
python tools/qa_runner.py --exe path/to/game.exe
python tools/qa_runner.py --exe path/to/game.exe --timeout 30 --log loader.log
python tools/qa_runner.py --exe path/to/game.exe --steam-appid 541670 --dry-run
python tools/qa_runner.py --exe path/to/game.exe --visible --extra-arg -windowed
```
