#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace dra2 {

enum Ps2Button : uint16_t {
    BTN_SELECT   = 1u << 0,
    BTN_START    = 1u << 3,
    BTN_UP       = 1u << 4,
    BTN_RIGHT    = 1u << 5,
    BTN_DOWN     = 1u << 6,
    BTN_LEFT     = 1u << 7,
    BTN_L1       = 1u << 10,
    BTN_R1       = 1u << 11,
    BTN_TRIANGLE = 1u << 12,
    BTN_CIRCLE   = 1u << 13,
    BTN_CROSS    = 1u << 14,
    BTN_SQUARE   = 1u << 15,
};

struct TouchButtonRect {
    Ps2Button bit;
    float cx, cy;     // normalized [0..1] screen coords
    float hw, hh;     // half width / height normalized
    float r, g, b;
    const char* label;
};

struct Ps2PadState {
    uint16_t buttons = 0;
};

class TouchInput {
public:
    TouchInput();

    void setViewport(int width, int height);
    void onTouch(int action_masked, int pointer_id, float x, float y);
    const Ps2PadState& state() const { return state_; }
    const std::vector<TouchButtonRect>& layout() const { return buttons_; }
    bool isPressed(Ps2Button btn) const { return (state_.buttons & btn) != 0; }

    // Customization settings
    void setVisible(bool visible) { visible_ = visible; }
    bool isVisible() const { return visible_; }
    void setScale(float scale);
    float scale() const { return scale_; }
    void setOpacity(float opacity);
    float opacity() const { return opacity_; }
    void setEditMode(bool edit) { edit_mode_ = edit; drag_button_idx_ = -1; }
    bool isEditMode() const { return edit_mode_; }
    void setButtonPos(size_t index, float cx, float cy);
    void resetLayout();

private:
    void recomputeButtons();
    int hitTest(float nx, float ny) const;

    int width_ = 1280;
    int height_ = 720;
    bool visible_ = true;
    bool edit_mode_ = false;
    float scale_ = 1.0f;
    float opacity_ = 0.55f;
    int drag_button_idx_ = -1;
    std::vector<TouchButtonRect> defaults_;
    std::vector<TouchButtonRect> buttons_;
    std::unordered_map<int, std::pair<float, float>> active_pointers_;
    Ps2PadState state_{};
};

} // namespace dra2
