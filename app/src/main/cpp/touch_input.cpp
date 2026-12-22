#include "touch_input.h"

#include <algorithm>
#include <cmath>

namespace dra2 {

namespace {
constexpr int kActionDown = 0;
constexpr int kActionUp = 1;
constexpr int kActionMove = 2;
constexpr int kActionCancel = 3;
constexpr int kActionPointerDown = 5;
constexpr int kActionPointerUp = 6;
} // namespace

TouchInput::TouchInput() {
    defaults_ = {
        { BTN_UP,       0.12f, 0.62f, 0.042f, 0.068f, 0.22f, 0.26f, 0.34f, "U" },
        { BTN_DOWN,     0.12f, 0.84f, 0.042f, 0.068f, 0.22f, 0.26f, 0.34f, "D" },
        { BTN_LEFT,     0.06f, 0.73f, 0.042f, 0.068f, 0.22f, 0.26f, 0.34f, "L" },
        { BTN_RIGHT,    0.18f, 0.73f, 0.042f, 0.068f, 0.22f, 0.26f, 0.34f, "R" },
        { BTN_TRIANGLE, 0.86f, 0.59f, 0.044f, 0.072f, 0.16f, 0.55f, 0.42f, "T" },
        { BTN_CROSS,    0.86f, 0.85f, 0.044f, 0.072f, 0.20f, 0.42f, 0.80f, "X" },
        { BTN_SQUARE,   0.78f, 0.72f, 0.044f, 0.072f, 0.66f, 0.28f, 0.60f, "S" },
        { BTN_CIRCLE,   0.94f, 0.72f, 0.044f, 0.072f, 0.75f, 0.24f, 0.24f, "O" },
        { BTN_L1,       0.12f, 0.26f, 0.070f, 0.048f, 0.20f, 0.24f, 0.30f, "L1" },
        { BTN_R1,       0.88f, 0.26f, 0.070f, 0.048f, 0.20f, 0.24f, 0.30f, "R1" },
        { BTN_SELECT,   0.42f, 0.90f, 0.055f, 0.040f, 0.20f, 0.24f, 0.30f, "SEL" },
        { BTN_START,    0.58f, 0.90f, 0.055f, 0.040f, 0.20f, 0.24f, 0.30f, "STA" },
    };
    buttons_ = defaults_;
}

void TouchInput::setViewport(int width, int height) {
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
}

void TouchInput::setScale(float scale) {
    scale_ = std::clamp(scale, 0.6f, 1.4f);
}

void TouchInput::setOpacity(float opacity) {
    opacity_ = std::clamp(opacity, 0.2f, 1.0f);
}

void TouchInput::setButtonPos(size_t index, float cx, float cy) {
    if (index >= buttons_.size()) return;
    buttons_[index].cx = std::clamp(cx, 0.04f, 0.96f);
    buttons_[index].cy = std::clamp(cy, 0.14f, 0.95f);
}

void TouchInput::resetLayout() {
    buttons_ = defaults_;
    scale_ = 1.0f;
    opacity_ = 0.55f;
}

int TouchInput::hitTest(float nx, float ny) const {
    for (size_t i = 0; i < buttons_.size(); ++i) {
        const auto& b = buttons_[i];
        if (std::fabs(nx - b.cx) <= b.hw * scale_ && std::fabs(ny - b.cy) <= b.hh * scale_) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void TouchInput::onTouch(int action_masked, int pointer_id, float x, float y) {
    float nx = x / static_cast<float>(width_);
    float ny = y / static_cast<float>(height_);

    if (edit_mode_) {
        if (action_masked == kActionDown) {
            drag_button_idx_ = hitTest(nx, ny);
        } else if (action_masked == kActionMove && drag_button_idx_ >= 0) {
            setButtonPos(static_cast<size_t>(drag_button_idx_), nx, ny);
        } else if (action_masked == kActionUp || action_masked == kActionCancel) {
            drag_button_idx_ = -1;
        }
        state_.buttons = 0;
        return;
    }

    if (action_masked == kActionDown || action_masked == kActionPointerDown || action_masked == kActionMove) {
        active_pointers_[pointer_id] = { nx, ny };
    } else if (action_masked == kActionUp || action_masked == kActionPointerUp) {
        active_pointers_.erase(pointer_id);
    } else if (action_masked == kActionCancel) {
        active_pointers_.clear();
    }
    recomputeButtons();
}

void TouchInput::recomputeButtons() {
    uint16_t mask = 0;
    if (!visible_) {
        state_.buttons = 0;
        return;
    }
    for (const auto& [_, pos] : active_pointers_) {
        int idx = hitTest(pos.first, pos.second);
        if (idx >= 0) mask |= buttons_[static_cast<size_t>(idx)].bit;
    }
    state_.buttons = mask;
}

} // namespace dra2
