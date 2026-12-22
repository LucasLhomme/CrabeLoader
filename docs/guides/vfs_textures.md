# CrabeLoader V2 — Virtual File System (VFS) & Loose Textures

## Local preview: loose UI material descriptors

The local preview loader additionally supports PC `.mtb` files under `ui/icons/`
and `ui/virtualreadercharacters/`. Put the individual files under a mod's
`assets/` directory and set `"looseMaterialOverrides": true` in its `mod.json`.
The feature flag `Crabe.Vfs.supportsLooseMaterials` identifies this implementation.
Existing official builds without this change do not support these overrides.

The engine file hook reads the selected loose file first, allocates its return
buffer through the engine allocator, and uses the original asset loader when no
eligible readable file exists. Invalid PC bundle headers also fall back. Texture
overrides retain their existing behavior. Changes are read on the next engine
load; an already-cached UI resource may need its screen or game reloaded.

Material opt-in is deliberately per mod. Updating the loader does not activate
older mods' dormant loose materials. Other asset types, archive mounting and audio
dependencies are outside this extension. Mods can therefore ship only their UI
descriptors and texture bodies, without replacing either original UI archive.

Technical specification and developer guide for **Virtual File System (VFS)** loose texture interception in **Disney Infinity 3.0: Gold Edition**.

---

## 1. Background & Motivation

In the retail PC release of *Disney Infinity 3.0*, textures are distributed as `.tbody` files (DDS containers) packed inside 256 two-character encrypted or unencrypted `.zip` archives under `assets/textures/<xx>.zip` (e.g. `a5.zip`, `b4.zip`).

### The Legacy Problem:
* Distributing a single custom texture required modders to repack and distribute an entire 50MB+ `.zip` archive matching the first two hex characters of the texture hash.
* If two independent mods introduced textures starting with `a5`, installing both caused a fatal file overwrite collision: one mod would overwrite the other's `.zip`.

### The CrabeLoader V2 Solution:
CrabeLoader hooks the engine's own file loader (the function that turns a path such as `textures/<hash>.tbody` into a memory buffer), below the Win32 file calls. If any active mod supplies the matching texture as a loose `.tbody` file, the loader returns the mod's file instead of the archive member. The buffer comes from the engine's own allocator, so the engine frees it like any other.

Why not the Win32 hooks alone? Textures are requested by hash from the engine's loader, which reads them out of `assets/textures/<xx>.zip`. Windows only ever sees the archive being opened, never the texture, so a loose texture was indexed but never served. This was measured in game (2026-10-08): a loose copy of an existing texture was indexed yet the engine kept loading the archive version until the loader hook was added.

---

## 2. Directory Structure & Canonical Resolution

To provide custom textures, place `.tbody` files inside your mod's `textures/` folder:

```text
mods/<mod_id>/
├── mod.json
├── characters/
│   └── sor_sora/
└── textures/
    ├── a5a0000050a40001.tbody       <- Loose diffuse atlas
    └── a5a0000050a40002.tbody       <- Loose normal map
```

### Canonical Matching Rules:
The VFS manager normalizes all incoming file queries and supports multiple canonical aliases:
1. **Raw Hash**: `<hash>.tbody` (e.g. `a5a0000050a40001.tbody`)
2. **Prefixed**: `textures/<hash>.tbody`
3. **Subfolder**: `textures/<xx>/<hash>.tbody`

All lookups are **case-insensitive** and O(1) in memory via `std::unordered_map`.

---

## 3. Reloading After an Edit

The loose file is read each time the engine requests that texture. A texture the engine already holds in memory is not requested again, so:

* **Restart the game** to be certain an edited texture is picked up.
* **`F4`** re-scans `mods/` (so a newly added `.tbody` is indexed) and flushes the material cache and Direct3D 11 views, but it does **not** evict the engine's own texture cache. A texture that is already loaded may therefore keep its old pixels after `F4`; this has not been verified in game and is a known limit.

## 3b. Scope & Safety

* Loose `.tbody` texture requests are served through `EngineAssetLoader`. Additionally, CrabeLoader hooks `OpenGenieFile` (RVA `0x1CB10`) to serve readable loose mod overrides ahead of packed `.zip` archives at priority 0. Toggle the `OpenGenieFile` hook in `Crabe/crabe.toml` with `[vfs].loose_over_packed = true` (default).
* If anything fails while serving a loose file (unreadable file, empty file, allocation failure), the engine silently falls back to the archive version and a warning is written to `loader.log`.
* Each served texture is logged once per request in `loader.log` as `EngineAssetLoader: served loose override '<path>'` (capped at 500 lines).
* Next to `DisneyInfinity3.exe`, an empty file named `crabe_disable_asset_override.txt` turns the substitution off, and `crabe_probe_asset_loader.txt` logs every texture request the engine makes (for diagnosing a texture that does not show up).

### VFS Caveats

* **Root files without `/` bypass `_root_.zip`:** Files requested without a directory separator (such as `tips.lua` or `namedcameras.lua`) are resolved outside `_root_.zip` (from `assets/data.zip`). Override them via loose file shadowing rather than placing them inside `_root_.zip`.
* **Nested `.zip` archives inside `_root_.zip` are not mounted automatically:** Packing a `.zip` archive inside `_root_.zip` leaves its contents invisible to the engine. Store unpacked loose files directly at their expected internal paths.

---

## 4. Technical Specifications

| Property | Value |
| :--- | :--- |
| **Container Format** | `.tbody` (Standard DDS file with optional 16-byte DI3 header) |
| **Supported Pixel Formats** | DXT1 (BC1), DXT5 (BC3), RGBA8 |
| **Mipmap Requirements** | Complete mipmap pyramid down to 4x4 recommended |
| **Hash Length** | 16 hexadecimal characters (64-bit integer, e.g. `a5a0000050a40001`) |
| **Material Linkage** | Referenced by 8-byte hash inside `.mtb` material bundles |

---

## 5. Frequently Asked Questions (FAQ)

### Can I replace specific in-game objects, world assets, or props (e.g. a Star Wars wall)?
**Yes, absolutely.** The Virtual File System (VFS) intercepts file access at the Win32 API level (`CreateFile`, `GetFileAttributes`, `FindFirstFile`) for files the engine opens from disk, and at the engine's own file loader for `.tbody` textures. Loose `.tbody` textures can therefore be overridden or added without modifying the original game files. Other asset types are overridden only where the game opens them from disk (for example whole archives such as `characters/<name>.zip`).

### Why is there no Lua API like `replaceTexture("wall", "new_texture")`?
In *Disney Infinity 3.0* (built on Avalanche Software's **Octane** engine):
* Textures are not identified at runtime by human-readable names like `"star_wars_wall.png"`.
* Each texture is compiled into a `.tbody` file (a Direct3D DDS container with a 16-byte header) and referenced by a **64-bit hexadecimal hash** (e.g., `e4b1000089a10002.tbody`).
* 3D models and material definitions (`.mtb` bundles) link directly to these 64-bit texture hashes.
* Because this linkage is compiled into assets and handled directly by the engine's renderer, there is no need for a dedicated runtime Lua API. Overriding is **100% zero-code and drop-in**:

### Step-by-Step Workflow:
1. **Find the Asset / Texture Hash:** Use community modding tools (such as DI Model Viewer, QuickBMS with Octane/DI scripts, or RenderDoc) to inspect the object's model or material and retrieve its 16-character texture hash.
2. **Author the Replacement:** Export your texture in DDS format (DXT1/BC1 or DXT5/BC3 with mipmaps) and convert it to `.tbody`.
3. **Drop it into your Mod:** Place the file in your mod's directory:
   ```text
   mods/<mod_name>/textures/<hash>.tbody
   ```
4. **Instant Reload:** Start the game or press **`F4`** in-game to flush the material cache and see your texture update live without restarting `DisneyInfinity3.exe`.

