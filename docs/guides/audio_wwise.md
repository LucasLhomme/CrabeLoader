# Wwise Audio Guide (PC 1.03)

Clean-room technical guide for **Wwise** audio banks, streamed media, supported codecs, memory pool constraints, and playback pitfalls in **Disney Infinity 3.0: Gold Edition (PC)**.

---

## 1. Engine & Directory Layout

*Disney Infinity 3.0* uses **Audiokinetic Wwise** on PC. Vanilla audio assets live under `assets/sound/`:

```text
assets/sound/
├── init.bnk                     <- Master Wwise initialization bank
├── bankloads.bdp                <- Bank loading metadata
├── events.hash                  <- Event name/hash table
├── musicstates.bin              <- Music state configuration
├── soundloc.bin                 <- Localization table
├── <bank_name>.bnk              <- Soundbanks (characters, levels, props, SFX)
├── <prefix>__<group>.bnk        <- Split / router sub-banks (e.g. ambiences, dialog)
├── dialog/
│   └── <locale>/                <- Localized dialogue archives and .dbnk files
└── streams/
    ├── <media_id>.wem           <- Non-localized streamed media (music, SFX)
    └── <locale>/
        └── <media_id>.wem       <- Localized streamed media
```

### Practical Notes
* **Small `.bnk` files are not always empty stubs:** Very small banks (under 1 KB) are often real metadata or routing banks referencing events or external streams. Do not delete or replace them with zero-byte files.
* **Zero-touch replacement:** Mirror the target path beneath your mod folder (for example, `mods/<my_mod>/sound/<bank_name>.bnk` or `mods/<my_mod>/sound/streams/<media_id>.wem`). CrabeLoader's Win32 file hook shadows the original file without altering `assets/sound/`.

---

## 2. Supported Audio Codecs on PC 1.03

The PC 1.03 audio engine registers decoders for three media formats:

| Codec | Format Tag / ID | Container / Notes |
| :--- | :--- | :--- |
| **PCM** | `wFormatTag = 0xFFFE` (codec ID `0x00010001`) | Must use extensible tag `0xFFFE`; standard `0x0001` is rejected by the PC stream header parser (`0x15A6B50`). |
| **Wwise IMA ADPCM** | `wFormatTag = 0x0002` (codec ID `0x00020001`) | Requires `nBlockAlign = 36 * channels`, `wBitsPerSample = 4`, and `wSamplesPerBlock = 64`. Sub-blocks must be **contiguous per channel** (`[ch0:36B][ch1:36B]`), which is **not** compatible with standard 4-byte interleaved IMA ADPCM output from generic tools such as `ffmpeg -acodec adpcm_ima_wav`. |
| **Vorbis** | `0xFFFF` | Default retail format for streamed music and long SFX. Lowest risk on PC 1.03 and unaffected by the seek-starvation pitfall described below. |

Console-specific codecs (such as ATRAC9) have no native decoder in the PC 1.03 executable and must be transcoded to one of the formats above before playback.

### Bandwidth & Streaming Buffer Impact
The retail engine requests a `3000 ms` target auto-stream buffer length (`fTargetAutoStmBufferLength`). At typical stereo sample rates:
* **Uncompressed PCM** (`~192 KB/s`) consumes roughly `576 KB` per active stream. Playing four concurrent music stems exceeds the stock `2 MiB` I/O pool.
* **Wwise ADPCM** (`~54 KB/s`) consumes roughly `162 KB` per active stream.
* **Vorbis** (`0xFFFF`) offers the smallest memory footprint and avoids the non-Vorbis music seek bug.

---

## 3. The 48 MiB Audio Pool Ceiling

The Windows audio subsystem reserves a **48 MiB** sub-heap ceiling. Stock PC pool defaults sit well inside that budget:

* **Streaming I/O pool:** `2 MiB` (with `3000 ms` target auto-stream buffer length)
* **Default pool:** `5 MiB`
* **Lower-engine pool:** `~2.8 MiB`

### Pitfalls When Resizing Pools
* **Do not exceed 48 MiB total:** Pushing fixed pool allocations above the Windows audio sub-heap ceiling causes an immediate startup crash.
* **Watch for `AK_InsufficientMemory` (`AKRESULT = 52`):** Multi-stem music tracks and uncompressed PCM streams can exhaust the stock `2 MiB` I/O pool even when stream open initially succeeds. If you adjust pool sizes in a native plugin, keep total fixed pools comfortably below `48 MiB` (for example, reducing the target stream buffer length from `3000 ms` to `500 ms` and increasing the I/O pool moderately, leaving ample headroom for dynamic allocations).

---

## 4. Custom Music Seek-Starvation Pitfall (Non-Vorbis Streams)

When playing **PCM (`0xFFFE`)** or **ADPCM (`0x0002`)** streamed music through the PC 1.03 music engine, streams can fail silently even when pools are large enough and stream creation returns `AK_Success` (`1`):

1. Immediately after processing the first buffer, if the source returns `AK_NoDataReady` (`0x2E`), the music playback path marks the stream for recovery and calls the `CAkMusicPBI` vtable slot `13` handler (RVA `0x152C560`, `__thiscall`, `ret 4`).
2. That handler computes a forward seek (typically `+1024` samples) and advances the virtual file position past the freshly read I/O chunk.
3. The auto-stream buffer manager then purges the unread chunk (`PopBuffer`), leaving the stream starving and repeating the seek loop indefinitely (silence with no crash).

**Vorbis (`0xFFFF`)** streams avoid this bug because they return `AK_DataReady` (`0x2D`) on the first buffered read.

### Recommendations for Modders & Plugin Authors
* **Prefer Vorbis (`0xFFFF`)** for custom streamed music whenever possible.
* **Verify audibly, not just by return code:** An `AKRESULT = 1` result when opening a bank or stream does not prove audio is playing. Confirm zero `AKRESULT = 52` errors and verify playback on the isolated music bus.
* **Built-in CrabeLoader fix:** CrabeLoader ships an optional patch (`src/infrastructure/patch/patch_wwise_music.cpp`) enabled by default in `Crabe/crabe.toml` (`[audio].fix_music_streams = true`). It suppresses the redundant seek triggered from the post-first-buffer `AK_NoDataReady` call site inside `0x152C560` so custom PCM/ADPCM streams transition cleanly to `AK_DataReady`. Set `fix_music_streams = false` under `[audio]` to disable it.

---

## 5. Related Documentation

* **[Asset Replacement Guide](asset_replacement.md)** — Overview of replacing textures, meshes, UI icons, and Wwise audio.
* **[Native `.asi` Plugins](asi_plugins.md)** — PC 1.03 x86 ABI, hooking, and lifecycle guidance for native audio fixes.
