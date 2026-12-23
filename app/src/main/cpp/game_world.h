#pragma once

#include <cstdint>
#include "touch_input.h"

namespace dra2 {

enum class FighterAction : uint8_t {
    Idle,
    Run,
    Jump,
    Dash,
    Block,
    AttackLight,
    AttackHeavy,
    AttackSpecial,
    Hurt,
    KO,
};

enum class MatchPhase : uint8_t {
    Playing,
    P1Win,
    P2Win,
};

struct FighterState {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float vz = 0.0f;
    float yaw = 0.0f;        // radians, 0 faces +Z, PI/2 faces +X
    float radius = 18.0f;

    float hp = 100.0f;
    float max_hp = 100.0f;
    float energy = 20.0f;
    float max_energy = 100.0f;

    bool grounded = true;
    bool hit_connected = false;
    FighterAction action = FighterAction::Idle;

    float action_timer = 0.0f;
    float attack_cooldown = 0.0f;
    float dash_cooldown = 0.0f;
    float hitstun_timer = 0.0f;
    float hit_flash = 0.0f;
    float anim_time = 0.0f;
    int combo_count = 0;

    bool hasActiveHitbox() const;
};

struct GameEvents {
    bool jump = false;
    bool light_swing = false;
    bool heavy_swing = false;
    bool special_cast = false;
    bool hit_landed = false;
    bool hit_blocked = false;
    bool ko = false;
    bool round_reset = false;
};

// Lightweight playable 3D arena combat core driven by real ISO assets & DualShock 2 touch input.
// Uses pure C++20 with zero Android/GLES dependencies so it can be unit-tested headlessly.
class GameWorld {
public:
    GameWorld();

    void resetMatch();
    void setArenaHalfExtents(float half_w, float half_d);
    void setModelRadius(float radius);

    GameEvents step(float dt, uint16_t p1_buttons);

    const FighterState& p1() const { return p1_; }
    const FighterState& p2() const { return p2_; }
    MatchPhase phase() const { return phase_; }
    float roundTimer() const { return round_timer_; }
    float arenaHalfW() const { return half_w_; }
    float arenaHalfD() const { return half_d_; }
    float modelScale() const { return model_scale_; }

    // Camera midpoint & dynamic zoom distance scaled to the two fighters
    void cameraFocus(float& out_x, float& out_y, float& out_z, float& out_dist) const;

private:
    void applyPlayerInput(FighterState& f, uint16_t buttons, float dt, GameEvents& ev);
    void applyCpuAi(FighterState& cpu, const FighterState& target, float dt, GameEvents& ev);
    void integrateFighter(FighterState& f, float dt);
    void resolveFighterPush(FighterState& a, FighterState& b);
    void resolveAttack(FighterState& attacker, FighterState& defender, GameEvents& ev);
    void startAttack(FighterState& f, FighterAction act, float duration, float cooldown);

    FighterState p1_{};
    FighterState p2_{};
    MatchPhase phase_ = MatchPhase::Playing;
    float round_timer_ = 99.0f;
    float half_w_ = 160.0f;
    float half_d_ = 120.0f;
    float model_scale_ = 1.0f;
    float ai_think_timer_ = 0.0f;
    float ai_strafe_dir_ = 1.0f;
    uint16_t prev_p1_buttons_ = 0;
};

} // namespace dra2
