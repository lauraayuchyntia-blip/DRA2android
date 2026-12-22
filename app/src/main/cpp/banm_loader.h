#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dra2 {

struct BanmTrackSpan {
    uint32_t offset = 0;
    uint32_t length = 0;
};

struct BanmClipInfo {
    uint32_t bone_count = 0;
    uint32_t channel_count = 0;
    uint32_t track_table_off = 0;
    float duration_sec = 0.0f;
    uint32_t frames_60fps = 0;
    std::vector<uint32_t> track_offsets;
    std::vector<BanmTrackSpan> track_spans;
};

// Decodes DRA2 "banm" animation clip headers and bone track offsets.
// TODO (Phase 4): Decode quantized keyframe quaternions/translations for live GPU skinning.
bool decodeBanmHeader(const uint8_t* data, uint32_t size, BanmClipInfo& out, std::string& error);

} // namespace dra2
