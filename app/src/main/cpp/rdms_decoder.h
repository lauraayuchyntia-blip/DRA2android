#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "bmsh_decoder.h"

namespace dra2 {

// Decodes a static DRA2 PS2 `rdms` mesh (stage/arena/props) into flat triangles
// using the verified VIF UNPACK stream (0x6e V4-8 ADC, 0x69 V3-16 pos, 0x65 V2-16 UV).
bool decodeRdmsMesh(const uint8_t* data, size_t size, DecodedMesh& out, std::string& err);

} // namespace dra2
