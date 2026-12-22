#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "banm_loader.h"
#include "body_loader.h"

namespace dra2 {

struct Mat4f {
    std::array<float, 16> m{
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1
    };
};

// Computes hierarchical world-space bone matrix palette (up to 64 bones) from a DRA2 `body` rig.
// TODO: Feed decoded quantized quaternion/translation keyframes from `banm_loader` track_spans
//       once exact bitstream encoding is verified against SLUS_210.67 `.text.syncSkeleton` (track reader `0x0041f7d8`, quantized keyframe decoder `0x004202c4`).
class SkeletonPalette {
public:
    void buildFromBody(const DecodedBody& body);
    void evaluateClipPose(const BanmClipInfo& clip, float time_sec);

    size_t boneCount() const { return world_mats_.size(); }
    const std::vector<Mat4f>& worldMatrices() const { return world_mats_; }
    float activeTimeSec() const { return active_time_sec_; }
    // Matches quaternion -> 4x4 matrix conversion verified at 0x004202c4 in SLUS_210.67.
    static Mat4f quatToMatrix(float qx, float qy, float qz, float qw, float tx, float ty, float tz);

private:
    std::vector<int16_t> parents_;
    std::vector<Mat4f> local_mats_;
    std::vector<Mat4f> world_mats_;
    float active_time_sec_ = 0.0f;
};

} // namespace dra2
