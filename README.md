# DRA2 Native Engine (`SLUS_210.67`)

Native Android NDK + OpenGL ES 3.0 engine port foundation for **Digimon Rumble Arena 2 (USA, NTSC, v1.02 — `SLUS_210.67`)**, compiled automatically with **GitHub Actions**.

## Build Status & Features

- [x] **ISO9660 runtime reader (`iso9660.cpp`)** — reads directly from Android SAF file descriptor via `pread64()` without copying the ISO to internal storage, plus `FILEMAP.TXT` logical-to-physical mapping
- [x] **`.RES` archive parser (`res_archive.cpp`)** — verified `res\n` v`0x00020007` header, type tags, 20-byte entry table, and `strg` string table
- [x] **Texture decoder `surf` + multi-frame animation (`surf_decoder.cpp`)** — verified 48/48 in `CHARACTE/AGUMONEN.RES` (including 5-frame animated `surf[0]` & `surf[17]` via `decodeSurfFrame()`) and 9/9 in `SYSTEM.RES` (all `bpp=0x07` CSM1 CLUT)
- [x] **Static mesh decoder `rdms` (`rdms_decoder.cpp`)** — decodes stage/arena/prop VIF UNPACK triplets (`0x6e` V4-8 ADC, `0x69` V3-16 Z-up→Y-up, `0x65` V2-16 UV); verified 2/2 in `AGUMONEN.RES` (760 tris each)
- [x] **Live audio SFX playback (`audio_player.cpp`, OpenSL ES)** — plays decoded PS2 SPU2 `wave` PCM directly on Android via the `SFX` button
- [x] **Audio decoder `wave` (`wave_decoder.cpp`)** — decodes PS2 SPU2 VAG/ADPCM (`0x20`-byte header + 16-byte blocks) to 16-bit PCM; verified 22/22 in `AGUMONEN.RES` (536,284 samples)
- [x] **3D mesh decoder `bmsh` (`bmsh_decoder.cpp`)** — decodes PS2 VIF DMA streams (`0x6c018000` GIFtag, `V3-8` bone refs, `V4-8` ADC restart byte, `V3-16` positions Z-up → Y-up, `V2-16` UVs `/4096.0f`); verified all 3 LODs in `AGUMONEN.RES` (2,917 / 1,619 / 626 triangles)
- [x] **Skeleton rig loader `body` (`body_loader.cpp`)** — verified 24 bones (1 root, stride `0xA0`) in `AGUMONEN.RES`
- [x] **Animation loader & track spans `banm` (`banm_loader.cpp`)** — verified 46/46 clip headers, offset arrays (from `0x14`), and validated `[offset, length)` bone track spans (`track_spans`) in `AGUMONEN.RES`
- [x] **Material-to-texture binding (`mesh -> gshd -> surf`)** — resolves self-relative `int32` pointers (`bmsh+0x30`/`rdms+0x04` → `gshd`, `gshd+0x60` → `surf`) so each mesh binds its exact texture & `uTint` (verified in `AGUMONEN.RES`: `bmsh[35/36]` → `gshd[33]` → `surf[30]`, `rdms[12]` → `gshd[11]` → `surf[10]`, `rdms[19]` → `gshd[18]` → `surf[17]`)
- [x] **Plaintext Lua extractor & host indexer (`lua_loader.cpp`, `lua_runtime.cpp`)** — verified 23/23 scripts, 18 `doresource` dependencies, 129 numeric config values, and top-level tables (`CPPTypes`, `anglecam`, `boss_level`, `digimons`, `arenas`, `music`, `sounds`, `hud`, `menu`) in `LUA.RES`
- [x] **OpenGL ES 3.0 3D + 2D renderer (`gles_renderer.cpp`)** — depth test, directional + rim lighting, turntable camera, `3D/TEX` mode switch, `LOD` switcher
- [x] **UI Konsol Custom & Flow Portrait → RUN → Landscape (`MainActivity.kt`, `Ps2ControllerView.kt`)** — launcher portrait custom-drawn (grid + emblem vektor, kartu status ISO `SLUS_210.67`, tombol `LOAD ISO` → `RUN` → `PENGATURAN`), overlay `PENGATURAN` custom (bukan `AlertDialog` bawaan Android), serta virtual controller bergaya **PS2 DualShock 2** (vektor `△`, `○`, `✕`, `□`, D-Pad cross, `L1/R1`, `SELECT/START`)
- [x] **Menu `Pengaturan` lengkap (`MainActivity.kt`, `gles_renderer.cpp`, `touch_input.cpp`)** — resolusi (`50%/75%/100%`), target FPS (`30/45/60/Unlimited`), filter tekstur (`Nearest`/`Linear`), toggle rim light, auto-turntable, dan kustomisasi virtual controller (tampil/sembunyi, scale `60%–140%`, opacity `20%–100%`, drag-to-reposition, reset) tersimpan di `SharedPreferences`
- [x] **`Performance Mode` (HP Kentang) & `Test Performance` (`gles_renderer.cpp`, `MainActivity.kt`)** — preset 1-klik (`50%` res, `30 FPS`, `Nearest`, tanpa rim light, `LOD Low`), sesi profiling FPS/frame-time 2–3 menit, serta tombol `Use Performance Settings` (auto-tier: `<28` Ultra Low, `28–45` Balanced, `>45` High)
- [x] **`PS2Recomp` target config (`recomp/dra2.toml`)** — verified `SLUS_210.67` SHA-256, entry point `0x00100008`, 13 named sections, and 8 `.DVP.overlay` ranges
- [x] **GitHub Actions CI (`.github/workflows/build-apk.yml`)** — `arm64-v8a` & `armeabi-v7a`, `minSdk 26`, `extractNativeLibs="true"`, `useLegacyPackaging = true`, V1+V2 debug signing

## Remaining Work (Roadmap)

- [ ] **Compressed `banm` keyframe decoding & GPU skinning** — live 24-bone character animation
- [ ] **Multi-frame / animated `surf` & extra `bpp_code` formats** — support additional texture formats across arenas/UI/FX
- [ ] **Full Lua VM execution (`lua_runtime.cpp`)** — attach Lua 4.0/5.x VM inside `executeScript()` for live gameplay script execution
- [ ] **Static recomp integration (`recomp_bridge.cpp`)** — hook `PS2Recomp`-generated MIPS R5900 → C++ code for `SLUS_210.67` (`.text`, `.text.collision`, `.text.syncSkeleton`, `.text.aiNodegraph`, combat loop)
- [ ] **Full Graphics Synthesizer (GS) HLE draw-list replay** — replace preview renderer with real game frame submission
- [ ] **BGM & shared SFX streaming (`SHAREDSO.RES`, `STREAMS.RES`)** — extend OpenSL ES playback to full streaming audio banks
- [ ] **On-device Android runtime test & performance tuning** — verify APK launch, rendering, and frame pacing on PowerVR GE8320 / Android 10

## Build via GitHub Actions

1. Push this repository to GitHub.
2. Open the **Actions** tab → **Build DRA2 Native Engine APK**.
3. Download the `dra2-native-engine-debug-apk` artifact and install on your Android device (Android 8.0+ / OpenGL ES 3.0).
4. Tap **Pilih ISO** and select your own legally obtained `SLUS_210.67` (Digimon Rumble Arena 2 USA) `.iso`.

## Target Binary Info (User-Supplied)

- Boot ELF: `SLUS_210.67` (NTSC-U, v1.02)
- SHA-256: `590f453c7e39faeec8a2e46352b2655a18d1eb6e12fe693fe75583efcd15dacd`
- Entry Point: `0x00100008`

No copyrighted game assets or binaries are included in this repository.
