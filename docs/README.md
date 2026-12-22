# CrabeLoader v1.2.0 Documentation

Welcome to the documentation repository for **CrabeLoader v1.2.0** — the decoupled, high-performance modloader and engine platform for *Disney Infinity 3.0: Gold Edition (PC)*.

> **Online Documentation:** [https://lucaslhomme.github.io/CrabeLoader/](https://lucaslhomme.github.io/CrabeLoader/)


---

## 📖 Table of Contents

### 1. In-Depth Modding Guides (`docs/guides/`)
A dedicated suite of structured guides in plain English explaining every modding subsystem:
* **[Mod Development Guide](guides/mods.md)** — Lifecycle hooks (`onInit`, `onUpdate`, `onDraw`, `onShutdown`), sandboxing, Dear ImGui UI creation, memory patching (`Crabe.Memory.patchBytes`, `Crabe.Memory.installCodeCave`), and live hot-reloading (`F4`).
* **[Skill Tree Modding Guide](guides/skilltrees.md)** — How character progression works in the engine, writing `.patch` chunk modifications and `.lua` full source overrides, and patching `ProgressionTable` (`BaseValues` and `Upgrades`).
* **[Character & Figurine Guide](guides/characters.md)** — The 5-stage actor resolution pipeline (`SKU -> AvatarData -> Name -> ActorList -> DNA`), adding cosmetic variants (`addCharacter`), exposing standalone unreleased heroes (`exposeCharacter`, e.g. Mace Windu, Thanos), and SKU numbering ranges.
* **[Wwise Audio Guide](guides/audio_wwise.md)** — Wwise `.bnk` / `.wem` layout on PC 1.03, supported codecs (PCM `0xFFFE`, ADPCM `0x0002`, Vorbis `0xFFFF`), the 48 MiB audio pool ceiling, and the custom music seek-starvation pitfall.
* **[Native `.asi` Plugins](guides/asi_plugins.md)** — Where native 32-bit `.asi` plugins load from and when, `[plugins]` in `crabe.toml`, `Crabe.Plugins`, and the C plugin API (`include/sdk/crabe_plugin.h`) for logging, hooks, Lua and values shared with mods.
* **[World Map Tools Guide](guides/world_map_tools.md)** — World lights & sky blending, zone triggers & transitions, NavMesh & patrols, particles/VFX, dynamic world events, distance-streamed crowds & vehicle traffic lanes, and zero-lag 3D debug wireframes (`Crabe.Debug`).
* **[Guides Overview](guides/README.md)** — Summary index of all modding guides.

### 2. Getting Started
* **[Quickstart Guide](modding.md)** — Minimal "Hello World" mod walkthrough to get your first script running in under two minutes.

### 3. Engine & API References
* **[Engine RVA Reference (`DisneyInfinity3.exe`)](rva_reference.md)** — 272 verified Relative Virtual Addresses (RVAs) organized by engine subsystem.
* **[Native Function Database](nativedb.md)** — Comprehensive catalog of 1,200+ native C++ engine functions exposed to Lua.
* **[Lua API Type Definitions (`crabe_api.def.lua`)](crabe_api.def.lua)** — EmmyLua type definitions for code completion and static analysis in VS Code / IDEs.

### 4. Architectural Invariants & Blueprint
* **[Architecture Blueprint (Long-Term Reference)](ARCHITECTURE_BLUEPRINT.md)** — Invariant rules, the 4-layer architecture model, decision flowchart ("where does my code belong?"), and the Definition of Done (DoD).

### 5. Reference Data, Examples & Templates
* **[Skill Tree Variable Reference](reference/skilltrees/README.md)** — Auto-generated `ProgressionTable` (`BaseValues` and `Upgrades`) reference for 105 shipped characters.
* **[Documentation Site](site/README.md)** — Starlight site built from repository Markdown and published to GitHub Pages.
* **[Examples](../examples/README.md)** — Worked example mods (`examples/mods/`) and skill tree patches (`examples/skilltrees/`).
* **[Mod Template](../templates/mod/)** — Starter mod scaffold copied into `mods/_template/` in release archives.

### 6. Maintenance Tools (`tools/`)
See **[Repository Tools & Build Utilities](guides/internal_tools.md)** for full CLI references.
* **[`tools/verify_rvas.py`](../tools/verify_rvas.py)** — Verifies engine RVAs across `src/domain/game_profile.cpp` and `docs/rva_reference.md` offline, and against `DisneyInfinity3.exe` PE sections when `--exe` is passed.
* **[`tools/log_summary.py`](../tools/log_summary.py)** — Summarizes the latest CrabeLoader session from `loader.log` (and optional `diagnostics.jsonl`), grouping repeated lines with `[xN]` counts.
* **[`tools/asset_validator.py`](../tools/asset_validator.py)** — Validates binary mod assets (`.dct`, `.tbody`, `.mtb`, `.sx`, `.dds`) with optional Scaleform linear checks.
* **[`tools/convert_dct.py`](../tools/convert_dct.py)** — Converts console DCT localization dictionaries (`v0x3000`) to PC Win32 (`v0x2000`).
* **[`tools/build_clean_install.py`](../tools/build_clean_install.py)** — Creates an isolated vanilla game install via hard links (with copy fallback), writes `steam_appid.txt`, and optionally overlays a mod zip without modifying the source directory.
* **[`tools/steam_manifest.py`](../tools/steam_manifest.py)** — Parses Steam depot manifests (`0x71F617D0`) and verifies game file sizes and optional SHA-1 digests.
* **[`tools/symbol_indexer.py`](../tools/symbol_indexer.py)** — Indexes MSVC x86 PE32 RTTI metadata and VFTable candidates into JSON.
* **[`tools/qa_runner.py`](../tools/qa_runner.py)** — Runs a Windows executable on an isolated hidden Win32 desktop for automated QA.

---

## Support & Sponsor

If you find this project helpful and want to support ongoing tools and mods:

☕ **[Buy Me a Coffee](https://buymeacoffee.com/crabecrabe)** (`buymeacoffee.com/crabecrabe`)
