#include "recomp_bridge.h"
#include "recomp_stubs.h"

namespace dra2 {

namespace {
GsHleContext g_gs_hle;

constexpr RecompSectionInfo kSections[] = {
    { ".text",                      TargetElfMeta::kTextAddr,                false },
    { ".vutext",                    TargetElfMeta::kVuTextAddr,              false },
    { ".text.textureManager",       TargetElfMeta::kTextureManagerAddr,      false },
    { ".text.sortAndCullScene",     TargetElfMeta::kSortAndCullSceneAddr,    false },
    { ".text.updateNodeGraph",      TargetElfMeta::kUpdateNodeGraphAddr,     false },
    { ".text.collision",            TargetElfMeta::kCollisionAddr,           false },
    // Verified PS2Recomp call chain inside .text.syncSkeleton:
    //   sub_0041EAA8 -> func_41EEC8, func_41FA50
    //   sub_0041F7D8 -> func_4202C0 (bone node stride 0xC0, dirty flag +0xB9, index lh +0x08)
    { ".text.syncSkeleton",         TargetElfMeta::kSyncSkeletonAddr,        false },
    { ".text.aiNodegraph",          TargetElfMeta::kAiNodegraphAddr,         false },
    { ".text.renderMeshInstances",  TargetElfMeta::kRenderMeshInstancesAddr, false },
    { ".text.renderCommon",         TargetElfMeta::kRenderCommonAddr,        false },
    { ".text.drawing",              TargetElfMeta::kDrawingAddr,             false },
};
} // namespace

bool recompInitFromIso() {
    g_gs_hle.beginFrame();
#ifdef DRA2_HAS_RECOMP_GAME
    return true;
#else
    // Private PS2Recomp unity build (recomp_out/) is not linked in this build.
    // All 108 Sony SDK stubs remain tracked via recompStubTable().
    return false;
#endif
}

void recompStepFrame(uint16_t /*pad_buttons*/) {
    g_gs_hle.beginFrame();
    // Execute one frame of recompiled combat/update loop & submit GIF DMAs to g_gs_hle
    // once linked with DRA2_HAS_RECOMP_GAME.
}

bool recompDispatchSection(uint32_t vaddr, uint16_t /*pad_buttons*/, std::string& out_error) {
    for (const auto& s : kSections) {
        if (s.vaddr == vaddr) {
            if (!s.linked) {
                size_t total_stubs = 0;
                (void)recompStubTable(total_stubs);
                out_error = std::string("Recompiled section not yet linked: ") + s.name +
                            " (" + std::to_string(total_stubs) + " SDK stubs mapped)";
                return false;
            }
            return true;
        }
    }
    out_error = "Unknown SLUS_210.67 section address";
    return false;
}

const RecompSectionInfo* recompSectionTable(size_t& out_count) {
    out_count = sizeof(kSections) / sizeof(kSections[0]);
    return kSections;
}

GsHleContext& recompGetGsContext() {
    return g_gs_hle;
}

} // namespace dra2
