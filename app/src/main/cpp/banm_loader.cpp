#include "banm_loader.h"

#include <cmath>
#include <cstring>

namespace dra2 {

namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

float readLeF32(const uint8_t* p) {
    uint32_t bits = readLe32(p);
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}
} // namespace

bool decodeBanmHeader(const uint8_t* data, uint32_t size, BanmClipInfo& out, std::string& error) {
    out = {};
    if (!data || size < 0x18) {
        error = "banm block too small";
        return false;
    }

    out.bone_count = readLe32(data + 0x00);
    out.channel_count = readLe32(data + 0x08);
    out.track_table_off = 0x14u;
    out.duration_sec = readLeF32(data + 0x10);

    if (out.bone_count == 0 || out.bone_count > 256) {
        error = "banm invalid bone_count";
        return false;
    }
    if (!std::isfinite(out.duration_sec) || out.duration_sec < 0.0f || out.duration_sec > 300.0f) {
        error = "banm invalid duration";
        return false;
    }

    out.frames_60fps = static_cast<uint32_t>(std::lround(out.duration_sec * 60.0f));
    out.track_offsets.reserve(out.bone_count);
    for (uint32_t i = 0; i < out.bone_count; ++i) {
        uint32_t off = out.track_table_off + i * 4u;
        if (off + 4u <= size) {
            uint32_t track_off = readLe32(data + off);
            if (track_off < size) {
                out.track_offsets.push_back(track_off);
            }
        }
    }
    // Build validated byte spans [offset, next_offset) for each bone track
    out.track_spans.clear();
    out.track_spans.reserve(out.track_offsets.size());
    for (size_t i = 0; i < out.track_offsets.size(); ++i) {
        uint32_t start = out.track_offsets[i];
        uint32_t end = (i + 1u < out.track_offsets.size()) ? out.track_offsets[i + 1u] : size;
        if (start < size && end >= start && end <= size) {
            out.track_spans.push_back(BanmTrackSpan{start, end - start});
        }
    }
    return true;
}

} // namespace dra2
