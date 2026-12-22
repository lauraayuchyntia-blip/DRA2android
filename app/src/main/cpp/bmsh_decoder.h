#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dra2 {

struct MeshVertex {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float nx = 0.0f, ny = 0.0f, nz = 1.0f;
    float u = 0.0f, v = 0.0f;
    uint8_t bone_idx[3]{0, 0, 0};
};

struct DecodedMesh {
    std::vector<MeshVertex> vertices; // expanded GL_TRIANGLES (skipping PS2 ADC restarts)
    uint32_t strip_count = 0;
    uint32_t raw_vertex_count = 0;
    uint32_t triangle_count = 0;
    float min_x = 0.0f, min_y = 0.0f, min_z = 0.0f;
    float max_x = 0.0f, max_y = 0.0f, max_z = 0.0f;
    float center_x = 0.0f, center_y = 0.0f, center_z = 0.0f;
    float radius = 1.0f;
};

// Decodes Digimon Rumble Arena 2 (SLUS_210.67) PS2 VIF "bmsh" skeletal/bind meshes.
bool decodeBmshMesh(const uint8_t* data, uint32_t size, DecodedMesh& out, std::string& error);

} // namespace dra2
