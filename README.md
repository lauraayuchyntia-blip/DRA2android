<h1 align="center">
  <img src="assets/readme-banner.jpg" alt="DRA2 Native — Digimon Rumble Arena 2 Native Android Engine" width="100%">
</h1>

<p align="center">
  <a href="#download"><b>Download</b></a>
  &nbsp;·&nbsp;
  <a href="#features">Features</a>
  &nbsp;·&nbsp;
  <a href="#coverage">Coverage</a>
  &nbsp;·&nbsp;
  <a href="#settings">Settings</a>
  &nbsp;·&nbsp;
  <a href="#build"><b>Build</b></a>
  &nbsp;·&nbsp;
  <a href="#ps2recomp">PS2Recomp</a>
  &nbsp;·&nbsp;
  <a href="#license">License</a>
</p>

<p align="center">
  A native Android NDK &amp; OpenGL ES 3.0 engine port foundation for <b>Digimon Rumble Arena 2</b> (<code>SLUS_210.67</code>, NTSC-U v1.02).<br>
  Bring your own legally obtained ISO. Built automatically via GitHub Actions.
</p>

## Download

Prebuilt debug APKs are generated directly by the **GitHub Actions** workflow:

1. Open the **Actions** tab in this repository.
2. Select the latest **Build DRA2 Native Engine APK** run.
3. Download the `dra2-native-engine-debug-apk` artifact and install it on Android 8.0+ (`arm64-v8a` / `armeabi-v7a`, OpenGL ES 3.0).
4. Launch the app in portrait mode, tap **LOAD ISO**, select your `SLUS_210.67` `.iso`, then tap **RUN**.

## Features

- **Direct ISO9660 Streaming:** Reads straight from Android's SAF file descriptor via `pread64()` with `FILEMAP.TXT` logical-to-physical path mapping — no full ISO copy needed.
- **Custom Console Launcher & PS2 Controller:** Code-built portrait launcher (`LOAD ISO` → `RUN` → `PENGATURAN`), custom dark settings overlay, and a sharp vector **DualShock 2** virtual controller (`△`, `○`, `✕`, `□`, rounded D-Pad cross, `L1`/`R1`, `SELECT`/`START`).
- **Low-End Friendly Renderer:** Lightweight OpenGL ES 3.0 pipeline targeting smooth performance on entry-level GPUs such as PowerVR GE8320 (Android 10).
- **Double-Buffered Audio:** Native OpenSL ES ring-buffered playback for decoded PS2 SPU2 ADPCM `wave` banks and SFX.

## Coverage

| Subsystem | Module | Status | Verified Result |
| --- | --- | :---: | --- |
| ISO9660 reader & `FILEMAP.TXT` | `iso9660.cpp` | [x] | Reads directly via `pread64()` |
| `.RES` container parser | `res_archive.cpp` | [x] | `res\n` v`0x00020007`, 152 entries in `AGUMONEN.RES` |
| Texture decoder `surf` | `surf_decoder.cpp` | [x] | 48/48 in `AGUMONEN.RES`, 9/9 in `SYSTEM.RES`, 5-frame anim, 4/8/32bpp |
| Character 3D mesh `bmsh` | `bmsh_decoder.cpp` | [x] | 3 LODs (2,917 / 1,619 / 626 tris) |
| Static arena/prop mesh `rdms` | `rdms_decoder.cpp` | [x] | 2/2 in `AGUMONEN.RES` (760 tris each) |
| Material binding `mesh → gshd → surf` | `gshd_loader.cpp` | [x] | `bmsh[35/36]` → `gshd[33]` → `surf[30]`, `rdms` exact links |
| Skeleton rig & matrix palette | `body_loader.cpp`, `skeleton_skinning.cpp` | [x] | 24 bones, `quatToMatrix()` verified at `0x004202c4` |
| Animation headers & spans `banm` | `banm_loader.cpp` | [x] | 46/46 clips, 1,148 validated track spans |
| Audio decoder `wave` (SPU2 ADPCM) | `wave_decoder.cpp` | [x] | 22/22 in `AGUMONEN.RES` (536,284 PCM samples) |
| OpenSL ES streaming audio | `audio_player.cpp` | [x] | Double-buffered ring queue + `SHAREDSO`/`STREAMS` detection |
| Lua extractor & config host | `lua_loader.cpp`, `lua_runtime.cpp` | [x] | 23/23 scripts, 18 `doresource` deps, 129 config numbers |
| Optional Lua 5.4 VM hook | `CMakeLists.txt` | [x] | Enable via `-DDRA2_ENABLE_LUA_VM=ON` |
| GS HLE GIFtag parser & PS2 Gouraud renderer | `gs_hle.cpp`, `gles_renderer.cpp` | [x] | Per-vertex Gouraud (`0x80` GS 2× modulate), alpha cutout, smooth normals |
| Playable 3D Arena loop (P1 vs CPU) | `game_world.cpp`, `gles_renderer.cpp` | [x] | Movement, jump/dash/block, light/heavy/special attacks, HP/Energy HUD, SFX triggers, KO & rematch |
| Recomp section bridge & SDK stubs | `recomp_bridge.cpp`, `recomp_stubs.cpp` | [x] | 11 sections + **108 Sony SDK stubs** mapped (`GS/DMA=7`, `CD=5`, `MC=15`, `Pad=18`, `NativeHost=16`, `Tracked=47`) |
| Unity-build shard generator | `recomp/generate_unity_build.py` | [x] | Batches 11,715 `.cpp` into **92 shards** + 5 large files for CI RAM safety |
| Optional private recomp CMake hook | `app/src/main/cpp/CMakeLists.txt` | [x] | Enable via `-DDRA2_RECOMP_UNITY_DIR=<path>` + `-DDRA2_PS2RECOMP_RUNTIME_DIR=<path>` |
| Diagnostics panel | `engine_diagnostics.cpp` | [x] | Live status inside `PENGATURAN` |
| Compressed `banm` bitstream decode | `skeleton_skinning.cpp` | [ ] | Verified call chain: `0x0041eaa8` → `0x0041eec8`/`0x0041fa50`, `0x0041f7d8` → `0x004202c0` |
| `PS2Recomp` analysis & C++ generation | `recomp/dra2_auto.toml` | [x] | Verified: 108 SDK stubs, **11,717 C++ files (263 MB)** generated from `SLUS_210.67` |
| Full `PS2Recomp` runtime link | `recomp_bridge.cpp` | [ ] | Link private generated `recomp_out/` with `ps2xRuntime` + Android `sse2neon` |
| On-device runtime validation | Android 10 / GE8320 | [ ] | Install APK and tune frame pacing |

## Settings

The in-app **PENGATURAN** overlay saves all options via `SharedPreferences`:

- **Performance Mode (HP Kentang):** One-tap preset — `50%` resolution, `30 FPS`, `Nearest` filtering, rim light off, auto-turntable off, `LOD Low`.
- **Test Performance (2–3 min) & Use Performance Settings:** Measures real frame times (`avg_fps`, `min_fps`, `max_frame_ms`) and automatically applies the matching tier:
  - `< 28 FPS` → **Ultra Low** (`50%` · `30 FPS` · `Nearest` · `LOD Low`)
  - `28–45 FPS` → **Balanced** (`75%` · `45 FPS` · `Linear` · `LOD Med`)
  - `> 45 FPS` → **High** (`100%` · `60 FPS` · `Linear` · `LOD High`)
- **Graphics:** Resolution scale (`50% / 75% / 100%`), target FPS (`30 / 45 / 60 / MAX`), texture filter (`Nearest / Linear`), rim light toggle, auto-turntable toggle.
- **DualShock 2 Controller:** Show/hide, scale (`60%–140%`), opacity (`20%–100%`), drag-to-reposition edit mode, reset layout.

## Build

Push this repository to GitHub and let `.github/workflows/build-apk.yml` compile both `arm64-v8a` and `armeabi-v7a` debug APKs.

To enable the optional embedded **Lua 5.4.7 VM**, pass `-DDRA2_ENABLE_LUA_VM=ON` to CMake:

```bash
cmake -B build -DDRA2_ENABLE_LUA_VM=ON
```

## PS2Recomp

No copyrighted game files or binaries are included in this repository. To generate C++ code from your own legally obtained `SLUS_210.67` (SHA-256 `590f453c7e39faeec8a2e46352b2655a18d1eb6e12fe693fe75583efcd15dacd`, entry `0x00100008`):

```bash
./recomp/build_recomp.sh /path/to/SLUS_210.67 recomp/generated recomp/unity
```

A manual helper workflow is also provided in `.github/workflows/ps2recomp-pipeline.yml`.

## License

This project's original source code is licensed under the [MIT License](LICENSE). Third-party libraries, tools, and trademark disclaimers are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
