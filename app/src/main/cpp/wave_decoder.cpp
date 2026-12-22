#include "wave_decoder.h"

#include <algorithm>
#include <cmath>

namespace dra2 {

namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

// Standard PS2 SPU2 / VAG ADPCM filter coefficients
constexpr double kF0[5] = { 0.0, 60.0 / 64.0, 115.0 / 64.0, 98.0 / 64.0, 122.0 / 64.0 };
constexpr double kF1[5] = { 0.0, 0.0, -52.0 / 64.0, -55.0 / 64.0, -60.0 / 64.0 };
} // namespace

bool decodeWaveAdpcm(const uint8_t* data, size_t size, DecodedWave& out, std::string& err) {
    out = DecodedWave{};
    if (!data || size < 0x20) {
        err = "wave buffer too small";
        return false;
    }

    uint8_t format = data[0x04];
    out.channels = data[0x05];
    out.sample_rate = readLe32(data + 0x08);
    out.adpcm_bytes = readLe32(data + 0x10);

    if (format != 0x04u) {
        err = "Unsupported wave format code";
        return false;
    }
    if (out.sample_rate == 0 || out.sample_rate > 96000u) {
        err = "Invalid wave sample rate";
        return false;
    }
    if (0x20u + static_cast<size_t>(out.adpcm_bytes) > size) {
        out.adpcm_bytes = static_cast<uint32_t>(size - 0x20u);
    }

    size_t blocks = static_cast<size_t>(out.adpcm_bytes) / 16u;
    out.pcm.reserve(blocks * 28u);

    double s1 = 0.0;
    double s2 = 0.0;
    const uint8_t* p = data + 0x20;

    for (size_t b = 0; b < blocks; ++b, p += 16) {
        uint8_t predict_nr = (p[0] >> 4) & 0x0Fu;
        uint8_t shift_factor = p[0] & 0x0Fu;
        uint8_t flags = p[1];
        if (predict_nr > 4u) predict_nr = 0u;
        if (shift_factor > 12u) shift_factor = 12u;

        double f0 = kF0[predict_nr];
        double f1 = kF1[predict_nr];

        for (int i = 0; i < 14; ++i) {
            uint8_t byte = p[2 + i];
            int nibbles[2] = { byte & 0x0F, (byte >> 4) & 0x0F };
            for (int n = 0; n < 2; ++n) {
                int32_t sample = nibbles[n] << 12;
                if (sample & 0x8000) sample -= 0x10000;
                double d = static_cast<double>(sample >> shift_factor);
                d += s1 * f0 + s2 * f1;
                s2 = s1;
                s1 = d;
                int32_t clamped = static_cast<int32_t>(std::lrint(std::clamp(d, -32768.0, 32767.0)));
                out.pcm.push_back(static_cast<int16_t>(clamped));
            }
        }
        if (flags == 0x01u || flags == 0x07u) break;
    }

    if (out.pcm.empty()) {
        err = "No PCM samples decoded from wave";
        return false;
    }
    return true;
}

} // namespace dra2
