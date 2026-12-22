#pragma once

#include <cstdint>

namespace dra2 {

// Verified target metadata from SLUS_210.67 (Digimon Rumble Arena 2, USA, NTSC, v1.02)
struct TargetElfMeta {
    static constexpr const char* kBootElf = "SLUS_210.67";
    static constexpr const char* kSha256  = "590f453c7e39faeec8a2e46352b2655a18d1eb6e12fe693fe75583efcd15dacd";
    static constexpr uint32_t kEntryPoint = 0x00100008u;

    // Named executable sections discovered in SLUS_210.67
    static constexpr uint32_t kTextAddr                 = 0x00100000u;
    static constexpr uint32_t kVuTextAddr               = 0x004103e0u;
    static constexpr uint32_t kTextureManagerAddr       = 0x00414220u;
    static constexpr uint32_t kSortAndCullSceneAddr     = 0x00415cf0u;
    static constexpr uint32_t kUpdateNodeGraphAddr      = 0x00417ee8u;
    static constexpr uint32_t kCollisionAddr            = 0x0041ab20u;
    static constexpr uint32_t kSyncSkeletonAddr         = 0x0041eaa8u;
    static constexpr uint32_t kAiNodegraphAddr          = 0x00421a70u;
    static constexpr uint32_t kRenderMeshInstancesAddr  = 0x00423780u;
    static constexpr uint32_t kRenderCommonAddr         = 0x00425640u;
    static constexpr uint32_t kDrawingAddr              = 0x00427900u;
};

// TODO (Phase 2): Hook generated MIPS R5900 -> C++ recompiled functions here.
// Phase 1 intentionally fails loudly / returns false instead of faking game logic.
bool recompInitFromIso();
void recompStepFrame(uint16_t pad_buttons);

} // namespace dra2
