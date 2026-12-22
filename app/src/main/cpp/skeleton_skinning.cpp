#include "skeleton_skinning.h"

#include <cmath>

namespace dra2 {

namespace {
Mat4f multiplyMat4(const Mat4f& a, const Mat4f& b) {
    Mat4f r;
    r.m.fill(0.0f);
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            }
            r.m[col * 4 + row] = sum;
        }
    }
    return r;
}
} // namespace

void SkeletonPalette::buildFromBody(const DecodedBody& body) {
    size_t n = body.bones.size();
    parents_.resize(n);
    local_mats_.assign(n, Mat4f{});
    world_mats_.assign(n, Mat4f{});
    active_time_sec_ = 0.0f;

    for (size_t i = 0; i < n; ++i) {
        parents_[i] = body.bones[i].parent_index;
    }

    // Forward-propagate bind-pose hierarchy (safe against out-of-order parent indices)
    for (size_t i = 0; i < n; ++i) {
        int16_t p = parents_[i];
        if (p >= 0 && static_cast<size_t>(p) < i) {
            world_mats_[i] = multiplyMat4(world_mats_[static_cast<size_t>(p)], local_mats_[i]);
        } else {
            world_mats_[i] = local_mats_[i];
        }
    }
}

void SkeletonPalette::evaluateClipPose(const BanmClipInfo& clip, float time_sec) {
    if (world_mats_.empty()) return;
    if (clip.duration_sec > 0.0f) {
        active_time_sec_ = std::fmod(std::max(0.0f, time_sec), clip.duration_sec);
    } else {
        active_time_sec_ = 0.0f;
    }

    // Propagate current local matrices through hierarchy.
    // TODO: Decode compressed banm track_spans into local_mats_[i] before propagation.
    for (size_t i = 0; i < world_mats_.size(); ++i) {
        int16_t p = parents_[i];
        if (p >= 0 && static_cast<size_t>(p) < i) {
            world_mats_[i] = multiplyMat4(world_mats_[static_cast<size_t>(p)], local_mats_[i]);
        } else {
            world_mats_[i] = local_mats_[i];
        }
    }
}


Mat4f SkeletonPalette::quatToMatrix(float qx, float qy, float qz, float qw, float tx, float ty, float tz) {
    Mat4f r;
    float xx = qx * qx, yy = qy * qy, zz = qz * qz;
    float xy = qx * qy, xz = qx * qz, yz = qy * qz;
    float wx = qw * qx, wy = qw * qy, wz = qw * qz;
    r.m[0]  = 1.0f - 2.0f * (yy + zz);
    r.m[1]  = 2.0f * (xy + wz);
    r.m[2]  = 2.0f * (xz - wy);
    r.m[3]  = 0.0f;
    r.m[4]  = 2.0f * (xy - wz);
    r.m[5]  = 1.0f - 2.0f * (xx + zz);
    r.m[6]  = 2.0f * (yz + wx);
    r.m[7]  = 0.0f;
    r.m[8]  = 2.0f * (xz + wy);
    r.m[9]  = 2.0f * (yz - wx);
    r.m[10] = 1.0f - 2.0f * (xx + yy);
    r.m[11] = 0.0f;
    r.m[12] = tx;
    r.m[13] = ty;
    r.m[14] = tz;
    r.m[15] = 1.0f;
    return r;
}

} // namespace dra2
