#include "rdms_decoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <vector>

namespace dra2 {

namespace {
int16_t readLeS16(const uint8_t* p) {
    return static_cast<int16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

void computeNormal(MeshVertex& a, MeshVertex& b, MeshVertex& c) {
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

bool decodeRdmsMesh(const uint8_t* data, size_t size, DecodedMesh& out, std::string& err) {
    out = DecodedMesh{};
    if (!data || size < 0x54) {
        err = "rdms buffer too small";
        return false;
    }

    float minx = std::numeric_limits<float>::max();
    float miny = std::numeric_limits<float>::max();
    float minz = std::numeric_limits<float>::max();
    float maxx = std::numeric_limits<float>::lowest();
    float maxy = std::numeric_limits<float>::lowest();
    float maxz = std::numeric_limits<float>::lowest();

    std::vector<uint8_t> adc;
    std::vector<MeshVertex> strip;

    // Scan directly for matching VIF UNPACK triplets: 0x6e (V4-8), 0x69 (V3-16), 0x65 (V2-16)
    size_t pos = 0x50;
    while (pos + 4 <= size) {
        uint32_t w = readLe32(data + pos);
        uint32_t cmd = (w >> 24) & 0xFFu;
        uint32_t num = (w >> 16) & 0xFFu;

        if (cmd == 0x6Eu && num >= 3 && num <= 128) {
            size_t adc_off = pos + 4;
            size_t adc_bytes = static_cast<size_t>(num) * 4u;
            size_t pos_hdr = adc_off + adc_bytes;
            if (pos_hdr + 4 <= size) {
                uint32_t w_pos = readLe32(data + pos_hdr);
                if (((w_pos >> 24) & 0xFFu) == 0x69u && ((w_pos >> 16) & 0xFFu) == num) {
                    size_t pos_off = pos_hdr + 4;
                    size_t pos_bytes = ((static_cast<size_t>(num) * 6u) + 3u) & ~size_t(3u);
                    size_t uv_hdr = pos_off + pos_bytes;
                    if (uv_hdr + 4 <= size) {
                        uint32_t w_uv = readLe32(data + uv_hdr);
                        if (((w_uv >> 24) & 0xFFu) == 0x65u && ((w_uv >> 16) & 0xFFu) == num) {
                            size_t uv_off = uv_hdr + 4;
                            size_t uv_bytes = static_cast<size_t>(num) * 4u;
                            if (uv_off + uv_bytes <= size) {
                                adc.resize(num);
                                strip.resize(num);
                                for (uint32_t i = 0; i < num; ++i) {
                                    adc[i] = data[adc_off + static_cast<size_t>(i) * 4u + 3u];
                                    const uint8_t* pp = data + pos_off + static_cast<size_t>(i) * 6u;
                                    // PS2 Z-up -> OpenGL Y-up
                                    float x = static_cast<float>(readLeS16(pp + 0));
                                    float y = static_cast<float>(readLeS16(pp + 4));
                                    float z = -static_cast<float>(readLeS16(pp + 2));
                                    const uint8_t* up = data + uv_off + static_cast<size_t>(i) * 4u;
                                    float u = static_cast<float>(readLeS16(up + 0)) / 4096.0f;
                                    float v = static_cast<float>(readLeS16(up + 2)) / 4096.0f;
                                    strip[i] = MeshVertex{x, y, z, 0.0f, 1.0f, 0.0f, u, v};
                                    minx = std::min(minx, x); maxx = std::max(maxx, x);
                                    miny = std::min(miny, y); maxy = std::max(maxy, y);
                                    minz = std::min(minz, z); maxz = std::max(maxz, z);
                                }

                                ++out.strip_count;
                                out.raw_vertex_count += num;
                                for (uint32_t i = 2; i < num; ++i) {
                                    if (adc[i] >= 0x80u) continue;
                                    MeshVertex a = strip[i - 2];
                                    MeshVertex b = strip[i - 1];
                                    MeshVertex c = strip[i];
                                    if (i & 1u) std::swap(a, b);
                                    computeNormal(a, b, c);
                                    out.vertices.push_back(a);
                                    out.vertices.push_back(b);
                                    out.vertices.push_back(c);
                                    ++out.triangle_count;
                                }
                                pos = uv_off + uv_bytes;
                                continue;
                            }
                        }
                    }
                }
            }
        }
        pos += 4;
    }

    if (out.triangle_count > 0) {
        recomputeSmoothNormals(out.vertices);
    }

    if (out.triangle_count == 0) {
        err = "No valid triangles decoded from rdms";
        return false;
    }

    out.center_x = 0.5f * (minx + maxx);
    out.center_y = 0.5f * (miny + maxy);
    out.center_z = 0.5f * (minz + maxz);
    float dx = maxx - minx, dy = maxy - miny, dz = maxz - minz;
    out.radius = 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz);
    if (out.radius < 1.0f) out.radius = 1.0f;
    return true;
}

} // namespace dra2
