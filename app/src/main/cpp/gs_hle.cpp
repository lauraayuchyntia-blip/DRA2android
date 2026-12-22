#include "gs_hle.h"

#include <cstring>

namespace dra2 {

namespace {
uint64_t readLe64(const uint8_t* p) {
    uint64_t v = 0;
    std::memcpy(&v, p, 8);
    return v;
}
} // namespace

GifTag GsHleContext::parseGifTag(const uint8_t* tag16) {
    GifTag t;
    uint64_t lo = readLe64(tag16);
    uint64_t hi = readLe64(tag16 + 8);
    t.nloop = static_cast<uint16_t>(lo & 0x7FFFu);
    t.eop = ((lo >> 15) & 1u) != 0u;
    t.pre = ((lo >> 46) & 1u) != 0u;
    t.prim = static_cast<uint16_t>((lo >> 47) & 0x7FFu);
    t.flg = static_cast<GifMode>((lo >> 58) & 0x3u);
    uint8_t nr = static_cast<uint8_t>((lo >> 60) & 0xFu);
    t.nreg = (nr == 0u) ? 16u : nr;
    t.regs = hi;
    return t;
}

void GsHleContext::beginFrame() {
    draw_list_.clear();
    gif_tags_processed_ = 0;
}

void GsHleContext::applyRegister(uint8_t reg, uint64_t val) {
    switch (reg) {
        case GS_PRIM:
            prim_ = static_cast<uint16_t>(val & 0x7FFu);
            break;
        case GS_RGBAQ:
            cur_vert_.r = static_cast<uint8_t>(val & 0xFFu);
            cur_vert_.g = static_cast<uint8_t>((val >> 8) & 0xFFu);
            cur_vert_.b = static_cast<uint8_t>((val >> 16) & 0xFFu);
            cur_vert_.a = static_cast<uint8_t>((val >> 24) & 0xFFu);
            break;
        case GS_UV:
            cur_vert_.u = static_cast<float>(val & 0x3FFFu) / 16.0f;
            cur_vert_.v = static_cast<float>((val >> 16) & 0x3FFFu) / 16.0f;
            break;
        case GS_XYZ2:
        case GS_XYZF2: {
            // GS fixed-point XYZ (12.4)
            cur_vert_.x = static_cast<float>(val & 0xFFFFu) / 16.0f;
            cur_vert_.y = static_cast<float>((val >> 16) & 0xFFFFu) / 16.0f;
            cur_vert_.z = static_cast<float>((val >> 32) & 0xFFFFFFu);
            if (draw_list_.empty() || draw_list_.back().prim_type != (prim_ & 0x7u) ||
                draw_list_.back().tex0 != tex0_1_) {
                GsDrawCommand cmd;
                cmd.prim_type = static_cast<uint8_t>(prim_ & 0x7u);
                cmd.tex0 = tex0_1_;
                cmd.alpha = alpha_1_;
                cmd.test = test_1_;
                draw_list_.push_back(std::move(cmd));
            }
            draw_list_.back().vertices.push_back(cur_vert_);
            break;
        }
        case GS_TEX0_1:    tex0_1_ = val; break;
        case GS_ALPHA_1:   alpha_1_ = val; break;
        case GS_TEST_1:    test_1_ = val; break;
        case GS_FRAME_1:   frame_1_ = val; break;
        case GS_ZBUF_1:    zbuf_1_ = val; break;
        case GS_SCISSOR_1: scissor_1_ = val; break;
        default: break;
    }
}

bool GsHleContext::submitGifPacket(const uint8_t* data, size_t byte_len) {
    if (!data || byte_len < 16u) return false;
    size_t pos = 0;
    while (pos + 16u <= byte_len) {
        GifTag tag = parseGifTag(data + pos);
        pos += 16u;
        ++gif_tags_processed_;
        if (tag.pre) {
            prim_ = tag.prim;
        }
        if (tag.flg == GifMode::Packed) {
            size_t needed = static_cast<size_t>(tag.nloop) * static_cast<size_t>(tag.nreg) * 16u;
            if (pos + needed > byte_len) return false;
            for (uint16_t i = 0; i < tag.nloop; ++i) {
                for (uint8_t r = 0; r < tag.nreg; ++r) {
                    uint8_t reg = static_cast<uint8_t>((tag.regs >> (r * 4u)) & 0xFu);
                    uint64_t lo = readLe64(data + pos);
                    uint64_t hi = readLe64(data + pos + 8);
                    pos += 16u;
                    if (reg == 0x0Eu) {
                        // A+D descriptor: lo = value, hi = register addr
                        applyRegister(static_cast<uint8_t>(hi & 0xFFu), lo);
                    } else {
                        applyRegister(reg, lo);
                    }
                }
            }
        } else if (tag.flg == GifMode::RegList) {
            size_t words = static_cast<size_t>(tag.nloop) * static_cast<size_t>(tag.nreg);
            size_t needed = ((words + 1u) / 2u) * 16u;
            if (pos + needed > byte_len) return false;
            for (uint16_t i = 0; i < tag.nloop; ++i) {
                for (uint8_t r = 0; r < tag.nreg; ++r) {
                    uint8_t reg = static_cast<uint8_t>((tag.regs >> (r * 4u)) & 0xFu);
                    size_t widx = static_cast<size_t>(i) * tag.nreg + r;
                    uint64_t val = readLe64(data + pos + widx * 8u);
                    applyRegister(reg, val);
                }
            }
            pos += needed;
        } else if (tag.flg == GifMode::Image) {
            size_t needed = static_cast<size_t>(tag.nloop) * 16u;
            if (pos + needed > byte_len) return false;
            // TODO: Route raw IMAGE uploads directly into GS VRAM texture cache
            pos += needed;
        }
        if (tag.eop) break;
    }
    return true;
}

} // namespace dra2
