#include "body_loader.h"

#include <cstring>

namespace dra2 {

namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

int16_t readLe16s(const uint8_t* p) {
    uint16_t v = static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
    return static_cast<int16_t>(v);
}

uint16_t readLe16u(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

float readLeF32(const uint8_t* p) {
    uint32_t bits = readLe32(p);
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

constexpr uint32_t kBoneStride = 0xA0u;
} // namespace

bool decodeBodySkeleton(const uint8_t* data, uint32_t size, DecodedBody& out, std::string& error) {
    out = {};
    if (!data || size < 0x1C) {
        error = "body block too small";
        return false;
    }

    uint32_t nbones = readLe32(data + 0x00);
    uint32_t tbl_off = readLe32(data + 0x04);
    if (nbones == 0 || nbones > 256) {
        error = "body invalid bone count";
        return false;
    }
    if (tbl_off + static_cast<size_t>(nbones) * kBoneStride > size) {
        error = "body bone table out of bounds";
        return false;
    }

    out.bones.reserve(nbones);
    for (uint32_t i = 0; i < nbones; ++i) {
        const uint8_t* p = data + tbl_off + i * kBoneStride;
        BodyBone b;
        b.name_hash = readLe32(p + 0x04);
        b.parent_index = readLe16s(p + 0x0C);
        b.flags = readLe16u(p + 0x0E);
        if (b.parent_index < 0) ++out.root_count;

        b.local_pos[0] = readLeF32(p + 0x10);
        b.local_pos[1] = readLeF32(p + 0x14);
        b.local_pos[2] = readLeF32(p + 0x18);
        b.bind_scale[0] = readLeF32(p + 0x40);
        b.bind_scale[1] = readLeF32(p + 0x44);
        b.bind_scale[2] = readLeF32(p + 0x48);
        out.bones.push_back(b);
    }

    return true;
}

} // namespace dra2
