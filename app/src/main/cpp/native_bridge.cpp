#include <jni.h>
#include <android/log.h>
#include <chrono>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "audio_player.h"
#include "banm_loader.h"
#include "bmsh_decoder.h"
#include "body_loader.h"
#include "engine_diagnostics.h"
#include "game_world.h"
#include "gles_renderer.h"
#include "gshd_loader.h"
#include "iso9660.h"
#include "lua_loader.h"
#include "lua_runtime.h"
#include "rdms_decoder.h"
#include "recomp_bridge.h"
#include "res_archive.h"
#include "skeleton_skinning.h"
#include "surf_decoder.h"
#include "touch_input.h"
#include "wave_decoder.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "DRA2_NATIVE", __VA_ARGS__)

namespace {
std::mutex g_mutex;
dra2::Iso9660Reader g_iso;
dra2::GlesRenderer g_renderer;
dra2::TouchInput g_input;
dra2::AudioPlayer g_audio;
dra2::LuaRuntimeHost g_lua_host;
dra2::SkeletonPalette g_skeleton;
dra2::GameWorld g_world;
std::vector<dra2::DecodedWave> g_sfx_cache;
std::chrono::steady_clock::time_point g_last_game_tp = std::chrono::steady_clock::now();
dra2::EngineDiagnostics g_diag;
std::vector<uint8_t> g_active_res_raw;
int g_wave_index = 0;
std::vector<std::string> g_res_files;
int g_res_index = 0;
int g_bmsh_index = 0;
std::string g_status = "Phase 9 · OpenGL ES 3.0 · OpenSL ES · Lua Host · Pilih file ISO SLUS_210.67";

std::string loadCurrentArchiveAndAssets() {
    if (!g_iso.isOpen() || g_res_files.empty()) {
        return "ISO belum terbuka atau tidak ada file .RES";
    }
    const std::string& path = g_res_files[static_cast<size_t>(g_res_index)];
    std::vector<uint8_t> raw;
    if (!g_iso.readFile(path, raw)) {
        return "Gagal baca " + path;
    }

    dra2::ResArchive archive;
    if (!archive.parse(std::move(raw))) {
        return path + " error: " + archive.lastError();
    }

    // Resolve exact mesh -> gshd -> surf material link first (verified self-relative int32 pointers)
    auto bmsh_preview = archive.findEntriesByTag("bmsh");
    auto rdms_preview = archive.findEntriesByTag("rdms");
    size_t bound_gshd = static_cast<size_t>(-1);
    size_t bound_surf = static_cast<size_t>(-1);
    if (!bmsh_preview.empty()) {
        size_t sel = bmsh_preview[static_cast<size_t>(g_bmsh_index % static_cast<int>(bmsh_preview.size()))];
        bound_gshd = archive.resolveSelfRelTarget(sel, 0x30u, "gshd");
    } else if (!rdms_preview.empty()) {
        size_t sel = rdms_preview[static_cast<size_t>(g_bmsh_index % static_cast<int>(rdms_preview.size()))];
        bound_gshd = archive.resolveSelfRelTarget(sel, 0x04u, "gshd");
    }
    if (bound_gshd != static_cast<size_t>(-1)) {
        bound_surf = archive.resolveSelfRelTarget(bound_gshd, 0x60u, "surf");
        uint32_t gsz = 0;
        const uint8_t* gptr = archive.entryData(bound_gshd, gsz);
        dra2::DecodedGshd gshd;
        std::string gerr;
        if (dra2::decodeGshdMaterial(gptr, gsz, gshd, gerr)) {
            g_renderer.setMaterialTint(gshd);
        }
    }

    // Decode up to 12 surf textures, putting the material-bound surf at slot 0
    auto surf_indices = archive.findEntriesByTag("surf");
    std::vector<dra2::DecodedSurface> decoded_tex;
    if (bound_surf != static_cast<size_t>(-1)) {
        uint32_t sz = 0;
        const uint8_t* ptr = archive.entryData(bound_surf, sz);
        dra2::DecodedSurface s;
        std::string err;
        if (dra2::decodeSurfTexture(ptr, sz, s, err)) {
            decoded_tex.push_back(std::move(s));
        }
    }
    for (size_t i = 0; i < surf_indices.size() && decoded_tex.size() < 12; ++i) {
        if (surf_indices[i] == bound_surf) continue;
        uint32_t sz = 0;
        const uint8_t* ptr = archive.entryData(surf_indices[i], sz);
        dra2::DecodedSurface s;
        std::string err;
        if (dra2::decodeSurfTexture(ptr, sz, s, err)) {
            decoded_tex.push_back(std::move(s));
        }
    }
    g_renderer.uploadTextures(decoded_tex);

    // Decode selected bmsh 3D mesh
    auto bmsh_indices = archive.findEntriesByTag("bmsh");
    uint32_t tris = 0;
    if (!bmsh_indices.empty()) {
        size_t sel = static_cast<size_t>(g_bmsh_index % static_cast<int>(bmsh_indices.size()));
        uint32_t sz = 0;
        const uint8_t* ptr = archive.entryData(bmsh_indices[sel], sz);
        dra2::DecodedMesh mesh;
        std::string err;
        if (dra2::decodeBmshMesh(ptr, sz, mesh, err)) {
            g_renderer.uploadMesh(mesh);
            g_world.setModelRadius(mesh.radius);
            g_world.resetMatch();
            tris = mesh.triangle_count;
            g_renderer.setMode(dra2::RenderMode::PlayableArena);
        } else {
            g_renderer.clearMesh();
            g_renderer.setMode(dra2::RenderMode::TextureGrid);
        }
    } else {
        // Fallback to static rdms mesh (stage/arena/prop archives)
        auto rdms_indices = archive.findEntriesByTag("rdms");
        if (!rdms_indices.empty()) {
            size_t sel = static_cast<size_t>(g_bmsh_index % static_cast<int>(rdms_indices.size()));
            uint32_t sz = 0;
            const uint8_t* ptr = archive.entryData(rdms_indices[sel], sz);
            dra2::DecodedMesh mesh;
            std::string err;
            if (dra2::decodeRdmsMesh(ptr, sz, mesh, err)) {
                g_renderer.uploadMesh(mesh);
                tris = mesh.triangle_count;
                g_renderer.setMode(dra2::RenderMode::Mesh3D);
            } else {
                g_renderer.clearMesh();
                g_renderer.setMode(dra2::RenderMode::TextureGrid);
            }
        } else {
            g_renderer.clearMesh();
            g_renderer.setMode(dra2::RenderMode::TextureGrid);
        }
    }

    // Decode body skeleton (if present)
    auto body_indices = archive.findEntriesByTag("body");
    size_t bones = 0;
    if (!body_indices.empty()) {
        uint32_t sz = 0;
        const uint8_t* ptr = archive.entryData(body_indices[0], sz);
        dra2::DecodedBody body;
        std::string err;
        if (dra2::decodeBodySkeleton(ptr, sz, body, err)) {
            bones = body.bones.size();
            g_skeleton.buildFromBody(body);
        }
    }

    // Decode banm animation clip headers
    auto banm_indices = archive.findEntriesByTag("banm");
    size_t anims_ok = 0;
    for (size_t idx : banm_indices) {
        uint32_t sz = 0;
        const uint8_t* ptr = archive.entryData(idx, sz);
        dra2::BanmClipInfo clip;
        std::string err;
        if (dra2::decodeBanmHeader(ptr, sz, clip, err)) {
            ++anims_ok;
        }
    }

    // Extract plaintext Lua scripts (if LUA.RES)
    auto lua_scripts = dra2::extractLuaScripts(archive);
    if (!lua_scripts.empty()) {
        g_lua_host.indexScripts(lua_scripts);
    }

    // Verify rdms static meshes & wave SPU2 ADPCM audio entries
    auto rdms_all = archive.findEntriesByTag("rdms");
    auto wave_all = archive.findEntriesByTag("wave");
    size_t waves_ok = 0;
    g_sfx_cache.clear();
    for (size_t idx : wave_all) {
        uint32_t sz = 0;
        const uint8_t* ptr = archive.entryData(idx, sz);
        dra2::DecodedWave w;
        std::string err;
        if (dra2::decodeWaveAdpcm(ptr, sz, w, err)) {
            if (g_sfx_cache.size() < 4 && !w.pcm.empty()) {
                g_sfx_cache.push_back(w);
            }
            ++waves_ok;
        }
    }

    g_diag.iso_open = g_iso.isOpen();
    g_diag.elf_verified = (g_iso.find(dra2::TargetElfMeta::kBootElf) != nullptr);
    g_diag.shared_sfx_found = (g_iso.find("SHAREDSO.RES") != nullptr);
    g_diag.streams_found = (g_iso.find("STREAMS.RES") != nullptr);
    g_diag.res_count = g_res_files.size();
    g_diag.active_bones = bones;
    g_diag.active_anims = anims_ok;
    g_diag.active_lua_scripts = lua_scripts.size();
    g_diag.active_gs_tags = dra2::recompGetGsContext().gifTagsProcessed();
    g_diag.active_tris = tris;
    g_diag.active_textures = static_cast<uint32_t>(decoded_tex.size());
    std::ostringstream os;
    os << "[" << (g_res_index + 1) << "/" << g_res_files.size() << "] "
       << path << " · tex=" << decoded_tex.size() << "/" << surf_indices.size()
       << " · tris=" << tris;
    if (bones > 0) os << " · bones=" << bones;
    if (!banm_indices.empty()) os << " · anim=" << anims_ok << "/" << banm_indices.size();
    if (!lua_scripts.empty()) os << " · lua=" << lua_scripts.size() << " (deps=" << g_lua_host.totalDependencies() << ",cfg=" << g_lua_host.numberCount() << ")";
    if (!rdms_all.empty()) os << " · rdms=" << rdms_all.size();
    if (!wave_all.empty()) os << " · wav=" << waves_ok << "/" << wave_all.size();
    return os.str();
}
} // namespace

extern "C" {

JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onSurfaceCreated(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_renderer.init();
}

JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onSurfaceChanged(JNIEnv*, jobject, jint w, jint h) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_renderer.resize(w, h);
    g_input.setViewport(w, h);
}

JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onDrawFrame(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - g_last_game_tp).count();
    g_last_game_tp = now;
    if (g_iso.isOpen() && g_renderer.mode() == dra2::RenderMode::PlayableArena) {
        dra2::GameEvents ev = g_world.step(dt, g_input.state().buttons);
        if (!g_sfx_cache.empty()) {
            size_t pick = 0;
            bool play = false;
            if (ev.ko && g_sfx_cache.size() > 3) { pick = 3; play = true; }
            else if (ev.hit_landed && g_sfx_cache.size() > 1) { pick = 1; play = true; }
            else if ((ev.heavy_swing || ev.special_cast) && g_sfx_cache.size() > 2) { pick = 2; play = true; }
            else if (ev.jump) { pick = 0; play = true; }
            if (play) {
                g_audio.playPcm16Mono(g_sfx_cache[pick].pcm, g_sfx_cache[pick].sample_rate, false);
            }
        }
        g_renderer.renderPlayableArena(g_input, g_world, true);
    } else {
        g_renderer.render(g_input, g_iso.isOpen());
    }
}

JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onTouchEvent(JNIEnv*, jobject, jint action, jint id, jfloat x, jfloat y) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_input.onTouch(action, id, x, y);
}

JNIEXPORT jstring JNICALL
Java_com_dra2_nativeport_Dra2Native_onOpenIsoFd(JNIEnv* env, jobject, jint fd) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_iso.openFd(fd)) {
        g_status = "Gagal mount ISO: " + g_iso.lastError();
        return env->NewStringUTF(g_status.c_str());
    }
    g_res_files = g_iso.listResFiles();
    g_res_index = 0;
    g_bmsh_index = 0;
    g_wave_index = 0;

    for (size_t i = 0; i < g_res_files.size(); ++i) {
        if (g_res_files[i] == "CHARACTE/AGUMONEN.RES") {
            g_res_index = static_cast<int>(i);
            break;
        }
    }

    const bool has_elf = g_iso.find(dra2::TargetElfMeta::kBootElf) != nullptr;
    const bool has_shared_sfx = g_iso.find("SHAREDSO.RES") != nullptr;
    const bool has_streams = g_iso.find("STREAMS.RES") != nullptr;
    g_status = (has_elf ? "SLUS_210.67 OK · " : "ELF belum ketemu · ") + loadCurrentArchiveAndAssets();
    if (has_shared_sfx) g_status += " · SHAREDSO";
    if (has_streams) g_status += " · STREAMS";
    LOGI("%s", g_status.c_str());
    return env->NewStringUTF(g_status.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_dra2_nativeport_Dra2Native_onCycleArchive(JNIEnv* env, jobject, jint delta) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_res_files.empty()) {
        g_status = "Pilih ISO terlebih dahulu";
        return env->NewStringUTF(g_status.c_str());
    }
    int n = static_cast<int>(g_res_files.size());
    g_res_index = ((g_res_index + delta) % n + n) % n;
    g_bmsh_index = 0;
    g_wave_index = 0;
    g_status = loadCurrentArchiveAndAssets();
    return env->NewStringUTF(g_status.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_dra2_nativeport_Dra2Native_onToggleMode(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_renderer.toggleMode();
    std::string mode = (g_renderer.mode() == dra2::RenderMode::PlayableArena) ? "Arena Playable" : ((g_renderer.mode() == dra2::RenderMode::Mesh3D) ? "3D Mesh" : "Texture Grid");
    g_status = "Mode: " + mode + " · tris=" + std::to_string(g_renderer.meshTriangleCount());
    return env->NewStringUTF(g_status.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_dra2_nativeport_Dra2Native_onCycleLod(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_iso.isOpen() || g_res_files.empty()) {
        g_status = "Pilih ISO terlebih dahulu";
        return env->NewStringUTF(g_status.c_str());
    }
    ++g_bmsh_index;
    g_status = loadCurrentArchiveAndAssets();
    return env->NewStringUTF(g_status.c_str());
}

JNIEXPORT jstring JNICALL
Java_com_dra2_nativeport_Dra2Native_getStatusText(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return env->NewStringUTF(g_status.c_str());
}


JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onApplySettings(
    JNIEnv*, jobject, jboolean show_pad, jfloat pad_scale, jfloat pad_opacity, jboolean auto_rotate, jboolean edit_layout
) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_input.setVisible(show_pad == JNI_TRUE);
    g_input.setScale(pad_scale);
    g_input.setOpacity(pad_opacity);
    g_input.setEditMode(edit_layout == JNI_TRUE);
    g_renderer.setAutoRotate(auto_rotate == JNI_TRUE);
}

JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onResetController(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_input.resetLayout();
}

JNIEXPORT jfloatArray JNICALL
Java_com_dra2_nativeport_Dra2Native_onGetButtonLayout(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto& layout = g_input.layout();
    std::vector<jfloat> coords;
    coords.reserve(layout.size() * 2u);
    for (const auto& b : layout) {
        coords.push_back(b.cx);
        coords.push_back(b.cy);
    }
    jfloatArray arr = env->NewFloatArray(static_cast<jsize>(coords.size()));
    if (arr && !coords.empty()) {
        env->SetFloatArrayRegion(arr, 0, static_cast<jsize>(coords.size()), coords.data());
    }
    return arr;
}

JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onSetButtonPos(JNIEnv*, jobject, jint index, jfloat cx, jfloat cy) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (index >= 0) {
        g_input.setButtonPos(static_cast<size_t>(index), cx, cy);
    }
}


JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onApplyGraphicsSettings(
    JNIEnv*, jobject, jfloat res_scale, jint target_fps, jboolean nearest_filter, jboolean rim_light, jint preferred_lod
) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_renderer.setGraphicsSettings(res_scale, target_fps, nearest_filter == JNI_TRUE, rim_light == JNI_TRUE);
    if (preferred_lod >= 0) {
        g_bmsh_index = preferred_lod;
    }
}

JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onStartPerfTest(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_renderer.startPerfTest();
}

JNIEXPORT void JNICALL
Java_com_dra2_nativeport_Dra2Native_onStopPerfTest(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_renderer.stopPerfTest();
}

JNIEXPORT jfloatArray JNICALL
Java_com_dra2_nativeport_Dra2Native_onGetPerfStats(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    dra2::PerfStats s = g_renderer.perfStats();
    jfloat vals[5] = {
        s.active ? 1.0f : 0.0f,
        s.elapsed_sec,
        s.avg_fps,
        s.min_fps > 500.0f ? 0.0f : s.min_fps,
        s.max_frame_ms
    };
    jfloatArray arr = env->NewFloatArray(5);
    if (arr) {
        env->SetFloatArrayRegion(arr, 0, 5, vals);
    }
    return arr;
}


JNIEXPORT jstring JNICALL
Java_com_dra2_nativeport_Dra2Native_onPlayNextSfx(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_iso.isOpen() || g_res_files.empty()) {
        g_status = "Pilih ISO terlebih dahulu";
        return env->NewStringUTF(g_status.c_str());
    }
    const std::string& path = g_res_files[static_cast<size_t>(g_res_index)];
    std::vector<uint8_t> raw;
    if (!g_iso.readFile(path, raw)) {
        g_status = "Gagal baca " + path;
        return env->NewStringUTF(g_status.c_str());
    }
    dra2::ResArchive archive;
    if (!archive.parse(std::move(raw))) {
        g_status = path + " error: " + archive.lastError();
        return env->NewStringUTF(g_status.c_str());
    }
    auto waves = archive.findEntriesByTag("wave");
    if (waves.empty()) {
        g_status = "Tidak ada audio wave di " + path;
        return env->NewStringUTF(g_status.c_str());
    }
    int idx_sel = g_wave_index % static_cast<int>(waves.size());
    ++g_wave_index;
    uint32_t sz = 0;
    const uint8_t* ptr = archive.entryData(waves[static_cast<size_t>(idx_sel)], sz);
    dra2::DecodedWave w;
    std::string err;
    if (!dra2::decodeWaveAdpcm(ptr, sz, w, err)) {
        g_status = "Wave decode fail: " + err;
        return env->NewStringUTF(g_status.c_str());
    }
    bool ok = g_audio.playPcm16Mono(w.pcm, w.sample_rate, false);
    std::ostringstream os;
    os << (ok ? "Play SFX " : "Audio init fail ") << (idx_sel + 1) << "/" << waves.size()
       << " · " << w.sample_rate << " Hz · " << w.pcm.size() << " smp";
    g_status = os.str();
    return env->NewStringUTF(g_status.c_str());
}


JNIEXPORT jstring JNICALL
Java_com_dra2_nativeport_Dra2Native_getDiagnosticsReport(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::string rep = dra2::formatDiagnosticsReport(g_diag);
    return env->NewStringUTF(rep.c_str());
}

} // extern "C"
