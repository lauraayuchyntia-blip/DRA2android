#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dra2 {

struct DecodedWave {
    uint32_t sample_rate = 0;
    uint16_t channels = 0;
    uint32_t adpcm_bytes = 0;
    std::vector<int16_t> pcm; // Mono/interleaved 16-bit signed PCM
};

// Decodes a DRA2 PS2 SPU2 `wave` entry (0x20-byte header + 16-byte VAG/ADPCM blocks)
// into 16-bit signed PCM samples.
bool decodeWaveAdpcm(const uint8_t* data, size_t size, DecodedWave& out, std::string& err);

} // namespace dra2
