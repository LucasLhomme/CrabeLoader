# CrabeLoader v1.1.1 Documentation

Welcome to the documentation repository for **CrabeLoader v1.1.1** — the decoupled, high-performance modloader and engine platform for *Disney Infinity 3.0: Gold Edition (PC)*.

> **Online Documentation:** [https://lucaslhomme.github.io/CrabeLoader/](https://lucaslhomme.github.io/CrabeLoader/)


---

## 📖 Table of Contents

### 1. In-Depth Modding Guides (`docs/guides/`)
A dedicated suite of structured guides in plain English explaining every modding subsystem:
* **[Mod Development Guide](guides/mods.md)** — Lifecycle hooks (`onInit`, `onUpdate`, `onDraw`, `onShutdown`), sandboxing, Dear ImGui UI creation, memory patching (`Crabe.Memory.patchBytes`, `Crabe.Hooks.installCodeCave`), and live hot-reloading (`F4`).
* **[Skill Tree Modding Guide](guides/skilltrees.md)** — How character progression works in the engine, writing `.patch` chunk modifications and `.lua` full source overrides, structure of `SkillTree.Nodes` and `CharacterStats`.
* **[Character & Figurine Guide](guides/characters.md)** — The 5-stage actor resolution pipeline (`SKU -> AvatarData -> Name -> ActorList -> DNA`), adding cosmetic variants (`addCharacter`), exposing standalone unreleased heroes (`exposeCharacter`, e.g. Mace Windu, Thanos), and SKU numbering ranges.
* **[Wwise Audio Guide](guides/audio_wwise.md)** — Wwise `.bnk` / `.wem` layout on PC 1.03, supported codecs (PCM `0xFFFE`, ADPCM `0x0002`, Vorbis `0xFFFF`), the 48 MiB audio pool ceiling, and the custom music seek-starvation pitfall.
* **[Native `.asi` Plugins](guides/asi_plugins.md)** — Where native 32-bit `.asi` plugins load from and when, `[plugins]` in `crabe.toml`, `Crabe.Plugins`, and the C plugin API (`include/sdk/crabe_plugin.h`) for logging, hooks, Lua and values shared with mods.
* **[Guides Overview](guides/README.md)** — Summary index of all modding guides.

### 2. Getting Started
* **[Quickstart Guide](modding.md)** — Minimal "Hello World" mod walkthrough to get your first script running in under two minutes.

### 3. Engine & API References
* **[Engine RVA Reference (`DisneyInfinity3.exe`)](rva_reference.md)** — 269 verified Relative Virtual Addresses (RVAs) organized by engine subsystem.
* **[Native Function Database](nativedb.md)** — Comprehensive catalog of 1,200+ native C++ engine functions exposed to Lua.
* **[Lua API Type Definitions (`crabe_api.def.lua`)](crabe_api.def.lua)** — EmmyLua type definitions for code completion and static analysis in VS Code / IDEs.

### 4. Architectural Invariants & Blueprint
* **[Architecture Blueprint (Long-Term Reference)](ARCHITECTURE_BLUEPRINT.md)** — Invariant rules, the 4-layer architecture model, decision flowchart ("where does my code belong?"), and the Definition of Done (DoD).

---

## Support & Sponsor

If you find this project helpful and want to support ongoing tools and mods:

? **[Buy Me a Coffee](https://buymeacoffee.com/crabecrabe)** (uymeacoffee.com/crabecrabe)
