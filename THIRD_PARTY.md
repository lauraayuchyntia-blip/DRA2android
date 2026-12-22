# Third-Party Notices & Attributions

This project does **not** include any copyrighted game binaries, assets, textures, audio, or scripts from *Digimon Rumble Arena 2* (`SLUS_210.67`). Users must supply their own legally obtained copy of the game disc image.

*Digimon*, *Digimon Rumble Arena 2*, *PlayStation 2*, and *DualShock 2* are trademarks of their respective owners (Bandai / Bandai Namco Entertainment, Akiyoshi Hongo / Toei Animation, and Sony Interactive Entertainment). This is an independent, non-commercial engine port research project.

## Libraries & Tooling

| Component | Usage | License | Source |
| --- | --- | --- | --- |
| **Android NDK / Bionic / libc++** | Native C++20 compilation, `GLESv3`, `EGL`, `OpenSLES`, `log` | Apache-2.0 / BSD-style (NDK terms) | https://developer.android.com/ndk |
| **AndroidX AppCompat / Activity** | Android activity lifecycle & SAF document picker | Apache-2.0 | https://developer.android.com/jetpack/androidx |
| **OpenGL ES 3.0 & OpenSL ES** | Hardware 3D/2D rendering & low-latency audio APIs | Khronos Specifications | https://www.khronos.org/ |
| **Gradle & Android Gradle Plugin** | Build automation & APK packaging | Apache-2.0 | https://gradle.org/ |
| **GitHub Actions (`actions/checkout`, `actions/setup-java`, `gradle/actions/setup-gradle`, `actions/upload-artifact`)** | CI APK build pipeline | MIT / Apache-2.0 | https://github.com/actions |
| **Lua 5.4.7** *(optional, off by default via `-DDRA2_ENABLE_LUA_VM=ON`)* | Embedded Lua VM fetched via CMake `FetchContent` | MIT | https://www.lua.org/license.html |
| **PS2Recomp** *(external, not bundled)* | Offline MIPS R5900 → C++ static recompilation helper referenced in `recomp/build_recomp.sh` | See upstream repository license | https://github.com/ran-j/PS2Recomp |

## Generated Banner

The banner image at `assets/readme-banner.jpg` is an original geometric developer banner created specifically for this repository and contains no copyrighted game art or logos.
