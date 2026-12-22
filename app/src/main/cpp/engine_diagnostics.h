#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace dra2 {

struct EngineDiagnostics {
    bool iso_open = false;
    bool elf_verified = false;
    bool shared_sfx_found = false;
    bool streams_found = false;
    bool recomp_linked = false;
    size_t res_count = 0;
    size_t active_bones = 0;
    size_t active_anims = 0;
    size_t active_lua_scripts = 0;
    size_t active_gs_tags = 0;
    uint32_t active_tris = 0;
    uint32_t active_textures = 0;
    std::string target_gpu_profile = "GLES 3.0 / Low-End Safe (PowerVR GE8320)";
};

std::string formatDiagnosticsReport(const EngineDiagnostics& d);

} // namespace dra2
