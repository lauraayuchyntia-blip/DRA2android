#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace dra2 {

enum class RecompStubCategory : uint8_t {
    Gs,
    Dma,
    Cd,
    Mc,
    Pad,
    Vpu,
    Sif,
    Fs,
    Tty,
    Deci2,
    Kernel,
    Cache,
    Math,
    Libc,
};

enum class RecompStubStatus : uint8_t {
    StubTracked,      // Mapped & tracked; awaiting full runtime link
    GsHleReady,       // Bound to GsHleContext / GLES3 pipeline
    IsoHookReady,     // Bound to Iso9660Reader (pread64)
    AndroidSaveReady, // Bound to Android app-private Memory Card dir
    TouchPadReady,    // Bound to TouchInput / Ps2ControllerView
    NativeHost,       // Handled directly by Android/POSIX C++20 stdlib
};

struct RecompStubEntry {
    const char* name;
    uint32_t vaddr;
    RecompStubCategory category;
    RecompStubStatus status;
};

// Complete table of 108 Sony SDK / runtime stubs discovered by PS2Recomp's ps2_analyzer
// in SLUS_210.67 (recomp/dra2_auto.toml).
const RecompStubEntry* recompStubTable(size_t& out_count);
const RecompStubEntry* recompFindStubByName(std::string_view name);
const RecompStubEntry* recompFindStubByAddress(uint32_t vaddr);
size_t recompCountStubsByCategory(RecompStubCategory category);
size_t recompCountStubsByStatus(RecompStubStatus status);
const char* recompStubCategoryName(RecompStubCategory category);
const char* recompStubStatusName(RecompStubStatus status);

} // namespace dra2
