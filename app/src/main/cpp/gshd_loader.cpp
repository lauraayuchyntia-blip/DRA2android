#include "gshd_loader.h"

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

float safeUnit(float v, float fallback) {
    if (!std::isfinite(v) || v < 0.0f || v > 4.0f) return fallback;
    return v;
}
} // namespace

bool decodeGshdMaterial(const uint8_t* data, uint32_t size, DecodedGshd& out, std::string& error) {
    out = {};
    if (!data || size < 0x30) {
        error = "gshd block too small";
        return false;
    }

    out.raw_size = size;
    for (int i = 0; i < 4; ++i) {
        out.rgba0[i] = safeUnit(readLeF32(data + 0x08 + i * 4), 1.0f);
        out.rgba1[i] = safeUnit(readLeF32(data + 0x18 + i * 4), 1.0f);
    }
    float ext = readLeF32(data + 0x2C);
    out.extra_param = std::isfinite(ext) ? ext : 0.0f;
    return true;
}

} // namespace dra2
