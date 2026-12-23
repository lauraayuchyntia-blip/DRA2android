#include "bmsh_decoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>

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

void computeFlatNormal(MeshVertex& a, MeshVertex& b, MeshVertex& c) {
    float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
    float vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
    float nx = uy * vz - uz * vy;
    float ny = uz * vx - ux * vz;
    float nz = ux * vy - uy * vx;
    float len = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (len > 1e-6f) {
        nx /= len; ny /= len; nz /= len;
    } else {
        nx = 0.0f; ny = 1.0f; nz = 0.0f;
    }
    a.nx = b.nx = c.nx = nx;
    a.ny = b.ny = c.ny = ny;
    a.nz = b.nz = c.nz = nz;
}

struct Vec3Acc {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

struct PosKey {
    int32_t x, y, z;
    bool operator==(const PosKey& o) const { return x == o.x && y == o.y && z == o.z; }
};

struct PosKeyHash {
    size_t operator()(const PosKey& k) const {
        size_t h = static_cast<size_t>(k.x) * 73856093u;
        h ^= static_cast<size_t>(k.y) * 19349663u;
        h ^= static_cast<size_t>(k.z) * 83492791u;
        return h;
    }
};

void recomputeSmoothNormals(std::vector<MeshVertex>& verts) {
    // Accumulate area-weighted face normals at matching vertex positions (PS2 V3-16 are integer).
    std::unordered_map<PosKey, Vec3Acc, PosKeyHash> acc;
    acc.reserve(verts.size() / 2 + 16);
    for (size_t i = 0; i + 2 < verts.size(); i += 3) {
        const MeshVertex& a = verts[i];
        const MeshVertex& b = verts[i + 1];
        const MeshVertex& c = verts[i + 2];
        float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
        float vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
        float nx = uy * vz - uz * vy;
        float ny = uz * vx - ux * vz;
        float nz = ux * vy - uy * vx;
        for (size_t k = 0; k < 3; ++k) {
            const MeshVertex& v = verts[i + k];
            PosKey key{
                static_cast<int32_t>(std::lround(v.x)),
                static_cast<int32_t>(std::lround(v.y)),
                static_cast<int32_t>(std::lround(v.z))
            };
            auto& sum = acc[key];
            sum.x += nx; sum.y += ny; sum.z += nz;
        }
    }
    for (auto& v : verts) {
        PosKey key{
            static_cast<int32_t>(std::lround(v.x)),
            static_cast<int32_t>(std::lround(v.y)),
            static_cast<int32_t>(std::lround(v.z))
        };
        auto it = acc.find(key);
        if (it != acc.end()) {
            float len = std::sqrt(it->second.x * it->second.x + it->second.y * it->second.y + it->second.z * it->second.z);
            if (len > 1e-6f) {
                v.nx = it->second.x / len;
                v.ny = it->second.y / len;
                v.nz = it->second.z / len;
            }
        }
    }
}
} // namespace

bool decodeBmshMesh(const uint8_t* data, uint32_t size, DecodedMesh& out, std::string& error) {
    out = {};
    if (!data || size < 0x40) {
        error = "bmsh block too small";
        return false;
    }

    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float min_z = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float max_y = std::numeric_limits<float>::lowest();
    float max_z = std::numeric_limits<float>::lowest();

    uint32_t pos = 0;
    while (pos + 20 <= size) {
        uint32_t w = readLe32(data + pos);
        if (w != 0x6c018000u) {
            pos += 4;
            continue;
        }

        uint32_t nloop = readLe32(data + pos + 16) & 0x7FFFu;
        uint32_t p = pos + 20;

        std::vector<uint8_t> bones;
        std::vector<uint8_t> adc_flags;
        std::vector<float> pos_xyz;
        std::vector<float> uvs;

        while (p + 4 <= size && nloop > 0) {
            uint32_t cmd = readLe32(data + p);
            if (cmd == 0x17000000u) { // MSCNT
                p += 4;
                break;
            }
            uint32_t op = (cmd >> 24) & 0x7Fu;
            uint32_t num = (cmd >> 16) & 0xFFu;
            if (num == 0) num = 256;
            p += 4;

            if (op == 0x6Au) { // V3-8 bone indices
                uint32_t raw_bytes = num * 3u;
                uint32_t aligned = (raw_bytes + 3u) & ~3u;
                if (p + aligned > size) break;
                bones.assign(data + p, data + p + raw_bytes);
                p += aligned;
            } else if (op == 0x6Eu) { // V4-8 (color/normal + ADC restart byte at [3])
                uint32_t raw_bytes = num * 4u;
                uint32_t aligned = (raw_bytes + 3u) & ~3u;
                if (p + aligned > size) break;
                adc_flags.resize(num);
                for (uint32_t k = 0; k < num; ++k) {
                    adc_flags[k] = data[p + k * 4u + 3u];
                }
                p += aligned;
            } else if (op == 0x69u) { // V3-16 positions (PS2 Z-up -> OpenGL Y-up)
                uint32_t raw_bytes = num * 6u;
                uint32_t aligned = (raw_bytes + 3u) & ~3u;
                if (p + aligned > size) break;
                pos_xyz.resize(num * 3u);
                for (uint32_t k = 0; k < num; ++k) {
                    float px = static_cast<float>(readLe16s(data + p + k * 6u + 0));
                    float py = static_cast<float>(readLe16s(data + p + k * 6u + 2));
                    float pz = static_cast<float>(readLe16s(data + p + k * 6u + 4));
                    // Convert PS2 Z-up to OpenGL Y-up: (x, z, -y)
                    pos_xyz[k * 3u + 0] = px;
                    pos_xyz[k * 3u + 1] = pz;
                    pos_xyz[k * 3u + 2] = -py;
                    min_x = std::min(min_x, px); max_x = std::max(max_x, px);
                    min_y = std::min(min_y, pz); max_y = std::max(max_y, pz);
                    min_z = std::min(min_z, -py); max_z = std::max(max_z, -py);
                }
                p += aligned;
            } else if (op == 0x65u) { // V2-16 fixed-point UVs (/ 4096.0f)
                uint32_t raw_bytes = num * 4u;
                uint32_t aligned = (raw_bytes + 3u) & ~3u;
                if (p + aligned > size) break;
                uvs.resize(num * 2u);
                for (uint32_t k = 0; k < num; ++k) {
                    float u = static_cast<float>(readLe16s(data + p + k * 4u + 0)) / 4096.0f;
                    float v = static_cast<float>(readLe16s(data + p + k * 4u + 2)) / 4096.0f;
                    uvs[k * 2u + 0] = u;
                    uvs[k * 2u + 1] = v;
                }
                p += aligned;
            } else if (op == 0x6Cu) { // V4-32
                uint32_t aligned = num * 16u;
                if (p + aligned > size) break;
                p += aligned;
            } else if (op == 0x6Du) { // V4-16
                uint32_t aligned = (num * 8u + 3u) & ~3u;
                if (p + aligned > size) break;
                p += aligned;
            } else {
                break;
            }
        }

        size_t vcount = pos_xyz.size() / 3u;
        if (vcount >= 3) {
            ++out.strip_count;
            out.raw_vertex_count += static_cast<uint32_t>(vcount);

            auto buildVert = [&](size_t idx) {
                MeshVertex mv;
                mv.x = pos_xyz[idx * 3u + 0];
                mv.y = pos_xyz[idx * 3u + 1];
                mv.z = pos_xyz[idx * 3u + 2];
                if (idx * 2u + 1u < uvs.size()) {
                    mv.u = uvs[idx * 2u + 0];
                    mv.v = uvs[idx * 2u + 1];
                }
                if (idx * 3u + 2u < bones.size()) {
                    mv.bone_idx[0] = bones[idx * 3u + 0] / 3u;
                    mv.bone_idx[1] = bones[idx * 3u + 1] / 3u;
                    mv.bone_idx[2] = bones[idx * 3u + 2] / 3u;
                }
                return mv;
            };

            for (size_t i = 2; i < vcount; ++i) {
                // Skip triangles flagged with PS2 ADC no-draw (0xFF)
                if (i < adc_flags.size() && adc_flags[i] >= 0x80u) {
                    continue;
                }
                MeshVertex v0 = buildVert(i - 2);
                MeshVertex v1 = (i % 2 == 0) ? buildVert(i - 1) : buildVert(i);
                MeshVertex v2 = (i % 2 == 0) ? buildVert(i) : buildVert(i - 1);
                computeFlatNormal(v0, v1, v2);
                out.vertices.push_back(v0);
                out.vertices.push_back(v1);
                out.vertices.push_back(v2);
                ++out.triangle_count;
            }
        }

        pos = std::max<uint32_t>(pos + 4u, p);
    }

    if (out.triangle_count > 0) {
        recomputeSmoothNormals(out.vertices);
    }

    if (out.triangle_count == 0) {
        error = "No drawable VIF triangles found in bmsh";
        return false;
    }

    out.min_x = min_x; out.min_y = min_y; out.min_z = min_z;
    out.max_x = max_x; out.max_y = max_y; out.max_z = max_z;
    out.center_x = 0.5f * (min_x + max_x);
    out.center_y = 0.5f * (min_y + max_y);
    out.center_z = 0.5f * (min_z + max_z);
    float dx = max_x - min_x, dy = max_y - min_y, dz = max_z - min_z;
    out.radius = std::max(1.0f, 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz));
    return true;
}

} // namespace dra2
