#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dra2 {

struct BodyBone {
    uint32_t name_hash = 0;
    int16_t parent_index = -1;
    uint16_t flags = 0;
    float local_pos[3]{0.0f, 0.0f, 0.0f};
    float bind_scale[3]{1.0f, 1.0f, 1.0f};
};

struct DecodedBody {
    std::vector<BodyBone> bones;
    uint32_t root_count = 0;
};

// Decodes DRA2 "body" skeleton rig blocks (verified 24 bones, stride 0xA0 in AGUMONEN.RES).
bool decodeBodySkeleton(const uint8_t* data, uint32_t size, DecodedBody& out, std::string& error);

} // namespace dra2
