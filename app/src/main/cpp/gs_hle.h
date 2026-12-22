#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dra2 {

// Standard PS2 GS register addresses used in GIF PACKED/REGLIST tags
enum GsReg : uint8_t {
    GS_PRIM     = 0x00,
    GS_RGBAQ    = 0x01,
    GS_ST       = 0x02,
    GS_UV       = 0x03,
    GS_XYZF2    = 0x04,
    GS_XYZ2     = 0x05,
    GS_TEX0_1   = 0x06,
    GS_CLAMP_1  = 0x08,
    GS_ALPHA_1  = 0x42,
    GS_TEST_1   = 0x47,
    GS_FRAME_1  = 0x4C,
    GS_ZBUF_1   = 0x4E,
    GS_SCISSOR_1= 0x40,
};

enum class GifMode : uint8_t {
    Packed  = 0,
    RegList = 1,
    Image   = 2,
    Disable = 3,
};

struct GifTag {
    uint16_t nloop = 0;
    bool eop = false;
    bool pre = false;
    uint16_t prim = 0;
    GifMode flg = GifMode::Packed;
    uint8_t nreg = 0;
    uint64_t regs = 0;
};

struct GsVertex {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float u = 0.0f, v = 0.0f;
    uint8_t r = 255, g = 255, b = 255, a = 128;
};

struct GsDrawCommand {
    uint8_t prim_type = 0; // GS PRIM[2:0] (3=tri, 4=tristrip, 5=trifan, 6=sprite)
    uint64_t tex0 = 0;
    uint64_t alpha = 0;
    uint64_t test = 0;
    std::vector<GsVertex> vertices;
};

// PS2 Graphics Synthesizer (GS) HLE register state & GIFtag draw-list collector.
// Ready to receive live GIF DMA packets from PS2Recomp-generated SLUS_210.67 code.
class GsHleContext {
public:
    void beginFrame();
    bool submitGifPacket(const uint8_t* data, size_t byte_len);

    const std::vector<GsDrawCommand>& drawList() const { return draw_list_; }
    size_t gifTagsProcessed() const { return gif_tags_processed_; }
    uint64_t frameReg() const { return frame_1_; }
    uint64_t zbufReg() const { return zbuf_1_; }
    uint64_t scissorReg() const { return scissor_1_; }

    static GifTag parseGifTag(const uint8_t* tag16);

private:
    void applyRegister(uint8_t reg, uint64_t val);

    uint16_t prim_ = 0;
    uint64_t tex0_1_ = 0;
    uint64_t alpha_1_ = 0;
    uint64_t test_1_ = 0;
    uint64_t frame_1_ = 0;
    uint64_t zbuf_1_ = 0;
    uint64_t scissor_1_ = 0;

    GsVertex cur_vert_{};
    size_t gif_tags_processed_ = 0;
    std::vector<GsDrawCommand> draw_list_;
};

} // namespace dra2
