#include "engine_diagnostics.h"

#include <sstream>

namespace dra2 {

std::string formatDiagnosticsReport(const EngineDiagnostics& d) {
    std::ostringstream os;
    os << "GPU Profile: " << d.target_gpu_profile << "\n";
    os << "ISO: " << (d.iso_open ? "Mounted" : "Not loaded")
       << " | SLUS_210.67: " << (d.elf_verified ? "OK" : "Missing") << "\n";
    os << "RES Archives: " << d.res_count
       << " | SHAREDSO: " << (d.shared_sfx_found ? "Yes" : "No")
       << " | STREAMS: " << (d.streams_found ? "Yes" : "No") << "\n";
    os << "Scene: tris=" << d.active_tris
       << " tex=" << d.active_textures
       << " bones=" << d.active_bones
       << " anims=" << d.active_anims << "\n";
    os << "Lua: " << d.active_lua_scripts
       << " | GS Tags: " << d.active_gs_tags
       << " | Recomp: " << (d.recomp_linked ? "Linked" : "Pending PS2Recomp");
    return os.str();
}

} // namespace dra2
