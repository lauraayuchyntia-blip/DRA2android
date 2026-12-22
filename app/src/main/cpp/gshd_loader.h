#pragma once

#include <cstdint>
#include <string>

namespace dra2 {

struct DecodedGshd {
    float rgba0[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float rgba1[4]{1.0f, 1.0f, 1.0f, 1.0f};
    float extra_param = 0.0f;
    uint32_t raw_size = 0;
};

// Decodes DRA2 "gshd" material/shader parameter blocks.
bool decodeGshdMaterial(const uint8_t* data, uint32_t size, DecodedGshd& out, std::string& error);

} // namespace dra2
