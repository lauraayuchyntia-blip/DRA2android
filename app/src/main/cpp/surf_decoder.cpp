#include "surf_decoder.h"

#include <algorithm>
#include <cstring>

namespace dra2 {

namespace {
uint32_t readLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t readLe16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

// PS2 GS CSM1 256-color CLUT unswizzle: swaps blocks 1 and 2 of every 32-entry group.
inline uint8_t unswizzleCsm1(uint8_t idx) {
    uint8_t p = idx & 0x18;
    if (p == 0x08) return static_cast<uint8_t>((idx & ~0x18) | 0x10);
    if (p == 0x10) return static_cast<uint8_t>((idx & ~0x18) | 0x08);
    return idx;
}

inline uint8_t ps2AlphaToRgba8(uint8_t a) {
    uint32_t scaled = static_cast<uint32_t>(a) * 255u / 128u;
    return static_cast<uint8_t>(std::min<uint32_t>(255u, scaled));
}
} // namespace

bool decodeSurfFrame(const uint8_t* data, uint32_t size, uint32_t frame_index, DecodedSurface& out, std::string& error) {
    out = {};
    if (!data || size < 0x20) {
        error = "surf block too small";
        return false;
    }

    uint32_t fmt = readLe32(data + 0x08);
    uint8_t bpp_code = static_cast<uint8_t>(fmt & 0xFF);
    uint8_t frame_count = static_cast<uint8_t>((fmt >> 8) & 0xFF);
    uint8_t mip_levels = static_cast<uint8_t>((fmt >> 24) & 0xFF);
    uint16_t width = readLe16(data + 0x0c);
    uint16_t height = readLe16(data + 0x0e);

    if (width == 0 || height == 0 || width > 1024 || height > 1024) {
        error = "surf invalid dimensions";
        return false;
    }

    // Verified layout in AGUMONEN.RES:
    //   slot 0 at 0x10: self-relative offset to 256-entry RGBA CLUT (1024 bytes)
    //   slot 1 at 0x14: self-relative offset to mip0 pixel indices (width * height bytes)
    uint32_t rel_clut = readLe32(data + 0x10);
    uint32_t rel_mip0 = readLe32(data + 0x14);
    size_t clut_off = 0x10u + static_cast<size_t>(rel_clut);
    size_t mip0_off = 0x14u + static_cast<size_t>(rel_mip0);

    size_t pixel_count = static_cast<size_t>(width) * static_cast<size_t>(height);

    // Advance mip0_off by verified mip-chain stride when decoding frame_index > 0
    if (frame_count > 1u && frame_index > 0u) {
        size_t frame_stride = 0;
        uint32_t mw = width, mh = height;
        uint32_t mips = mip_levels > 0u ? mip_levels : 1u;
        for (uint32_t m = 0; m < mips && mw > 0u && mh > 0u; ++m) {
            frame_stride += static_cast<size_t>(mw) * static_cast<size_t>(mh);
            mw >>= 1;
            mh >>= 1;
        }
        uint32_t use_idx = frame_index % frame_count;
        size_t cand = mip0_off + static_cast<size_t>(use_idx) * frame_stride;
        if (cand + pixel_count <= size) {
            mip0_off = cand;
        } else {
            size_t alt = mip0_off + static_cast<size_t>(use_idx) * pixel_count;
            if (alt + pixel_count <= size) {
                mip0_off = alt;
            }
        }
    }

    if (bpp_code == 0x07) {
        // 8-bit paletted surface (verified in AGUMONEN.RES 32x32, 64x64, 128x128)
        if (clut_off + 1024u > size || mip0_off + pixel_count > size) {
            error = "surf 8bpp CLUT/mip0 out of bounds";
            return false;
        }
        const uint8_t* clut = data + clut_off;
        const uint8_t* pixels = data + mip0_off;

        out.width = width;
        out.height = height;
        out.mip_levels = mip_levels;
        out.frame_count = frame_count;
        out.rgba.resize(pixel_count * 4);

        for (size_t i = 0; i < pixel_count; ++i) {
            uint8_t c_idx = unswizzleCsm1(pixels[i]);
            const uint8_t* c = clut + static_cast<size_t>(c_idx) * 4;
            out.rgba[i * 4 + 0] = c[0];
            out.rgba[i * 4 + 1] = c[1];
            out.rgba[i * 4 + 2] = c[2];
            out.rgba[i * 4 + 3] = ps2AlphaToRgba8(c[3]);
        }
        return true;
    }

    if (bpp_code == 0x06) {
        // 4-bit paletted surface (16-color CLUT, 64 bytes; packed 2 pixels/byte)
        size_t packed_bytes = (pixel_count + 1u) / 2u;
        if (clut_off + 64u > size || mip0_off + packed_bytes > size) {
            error = "surf 4bpp CLUT/mip0 out of bounds";
            return false;
        }
        const uint8_t* clut = data + clut_off;
        const uint8_t* pixels = data + mip0_off;
        out.width = width;
        out.height = height;
        out.mip_levels = mip_levels;
        out.frame_count = frame_count;
        out.rgba.resize(pixel_count * 4u);
        for (size_t i = 0; i < pixel_count; ++i) {
            uint8_t byte = pixels[i >> 1];
            uint8_t c_idx = (i & 1u) ? static_cast<uint8_t>((byte >> 4) & 0x0Fu) : static_cast<uint8_t>(byte & 0x0Fu);
            const uint8_t* c = clut + static_cast<size_t>(c_idx) * 4u;
            out.rgba[i * 4u + 0] = c[0];
            out.rgba[i * 4u + 1] = c[1];
            out.rgba[i * 4u + 2] = c[2];
            out.rgba[i * 4u + 3] = ps2AlphaToRgba8(c[3]);
        }
        return true;
    }

    if (bpp_code == 0x00 || bpp_code == 0x08) {
        // 32-bit direct RGBA8888 surface (PS2 alpha scaled 0x80 -> 0xFF)
        size_t byte_len = pixel_count * 4u;
        if (mip0_off + byte_len > size) {
            error = "surf 32bpp mip0 out of bounds";
            return false;
        }
        const uint8_t* src = data + mip0_off;
        out.width = width;
        out.height = height;
        out.mip_levels = mip_levels;
        out.frame_count = frame_count;
        out.rgba.resize(byte_len);
        for (size_t i = 0; i < pixel_count; ++i) {
            out.rgba[i * 4u + 0] = src[i * 4u + 0];
            out.rgba[i * 4u + 1] = src[i * 4u + 1];
            out.rgba[i * 4u + 2] = src[i * 4u + 2];
            out.rgba[i * 4u + 3] = ps2AlphaToRgba8(src[i * 4u + 3]);
        }
        return true;
    }

    error = "Unsupported surf bpp_code";
    return false;
}


bool decodeSurfTexture(const uint8_t* data, uint32_t size, DecodedSurface& out, std::string& error) {
    return decodeSurfFrame(data, size, 0u, out, error);
}

} // namespace dra2
