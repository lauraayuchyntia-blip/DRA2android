#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dra2 {

struct DecodedSurface {
    uint32_t width = 0;
    uint32_t height = 0;
    uint8_t mip_levels = 0;
    uint8_t frame_count = 0;
    std::vector<uint8_t> rgba; // width * height * 4
};

// Decodes PS2 "surf" resources found in DRA2 .RES archives (8bpp CLUT with CSM1 unswizzle).
bool decodeSurfTexture(const uint8_t* data, uint32_t size, DecodedSurface& out, std::string& error);

} // namespace dra2
