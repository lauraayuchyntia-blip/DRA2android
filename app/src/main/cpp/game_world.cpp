#include "game_world.h"

#include <algorithm>
#include <cmath>

namespace dra2 {

namespace {
constexpr float kGravity = -460.0f;
constexpr float kJumpVel = 225.0f;
constexpr float kMoveSpeed = 128.0f;
constexpr float kDashSpeed = 290.0f;
constexpr float kPi = 3.14159265f;

float clampf(float v, float lo, float hi) {
    return std::max(lo, std::min(hi, v));
}

float wrapAngle(float a) {
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

float approachAngle(float cur, float target, float max_delta) {
    float diff = wrapAngle(target - cur);
    if (std::fabs(diff) <= max_delta) return target;
    return cur + (diff > 0.0f ? max_delta : -max_delta);
}

bool isAttackAction(FighterAction a) {
    return a == FighterAction::AttackLight ||
           a == FighterAction::AttackHeavy ||
           a == FighterAction::AttackSpecial;
}
} // namespace

bool FighterState::hasActiveHitbox() const {
    if (!isAttackAction(action) || hit_connected) return false;
    if (action == FighterAction::AttackLight)   return action_timer <= 0.22f && action_timer >= 0.06f;
    if (action == FighterAction::AttackHeavy)   return action_timer <= 0.34f && action_timer >= 0.10f;
    if (action == FighterAction::AttackSpecial) return action_timer <= 0.44f && action_timer >= 0.08f;
    return false;
}

GameWorld::GameWorld() {
    resetMatch();
}

void GameWorld::resetMatch() {
    p1_ = FighterState{};
    p1_.x = -68.0f;
    p1_.z = 0.0f;
    p1_.yaw = kPi * 0.5f;

    p2_ = FighterState{};
    p2_.x = 68.0f;
    p2_.z = 0.0f;
    p2_.yaw = -kPi * 0.5f;

    phase_ = MatchPhase::Playing;
    round_timer_ = 99.0f;
    ai_think_timer_ = 0.35f;
    ai_strafe_dir_ = 1.0f;
    prev_p1_buttons_ = 0;
}

void GameWorld::setArenaHalfExtents(float half_w, float half_d) {
    half_w_ = std::max(100.0f, half_w);
    half_d_ = std::max(80.0f, half_d);
}

void GameWorld::setModelRadius(float radius) {
    // Normalize any decoded bmsh size to a consistent visual height in arena space.
    float safe_r = std::max(8.0f, radius);
    model_scale_ = 36.0f / safe_r;
}

void GameWorld::startAttack(FighterState& f, FighterAction act, float duration, float cooldown) {
    f.action = act;
    f.action_timer = duration;
    f.attack_cooldown = cooldown;
    f.hit_connected = false;
    // Slight forward lunge for snappy combat feel
    float lunge = (act == FighterAction::AttackHeavy) ? 85.0f : (act == FighterAction::AttackSpecial ? 110.0f : 50.0f);
    f.vx = std::sin(f.yaw) * lunge;
    f.vz = std::cos(f.yaw) * lunge;
}

void GameWorld::applyPlayerInput(FighterState& f, uint16_t buttons, float dt, GameEvents& ev) {
    const uint16_t pressed = static_cast<uint16_t>(buttons & ~prev_p1_buttons_);
    if (f.action == FighterAction::KO || f.hitstun_timer > 0.0f) return;

    if (isAttackAction(f.action) || f.action == FighterAction::Dash) {
        return; // Commit to active attack/dash frames
    }

    // Block (L1)
    if (buttons & BTN_L1) {
        f.action = FighterAction::Block;
        f.vx *= 0.72f;
        f.vz *= 0.72f;
        return;
    }

    // Attack buttons
    if (f.attack_cooldown <= 0.0f) {
        if ((pressed & BTN_CIRCLE) && f.energy >= 35.0f) {
            f.energy -= 35.0f;
            startAttack(f, FighterAction::AttackSpecial, 0.56f, 0.65f);
            ev.special_cast = true;
            return;
        }
        if (pressed & BTN_TRIANGLE) {
            startAttack(f, FighterAction::AttackHeavy, 0.44f, 0.50f);
            ev.heavy_swing = true;
            return;
        }
        if (pressed & BTN_SQUARE) {
            startAttack(f, FighterAction::AttackLight, 0.28f, 0.22f);
            ev.light_swing = true;
            return;
        }
    }

    // Movement from D-Pad
    float mx = 0.0f, mz = 0.0f;
    if (buttons & BTN_LEFT)  mx -= 1.0f;
    if (buttons & BTN_RIGHT) mx += 1.0f;
    if (buttons & BTN_UP)    mz -= 1.0f;
    if (buttons & BTN_DOWN)  mz += 1.0f;
    float mag = std::sqrt(mx * mx + mz * mz);
    if (mag > 0.01f) {
        mx /= mag;
        mz /= mag;
        float target_yaw = std::atan2(mx, mz);
        f.yaw = approachAngle(f.yaw, target_yaw, dt * 14.0f);
        f.vx = mx * kMoveSpeed;
        f.vz = mz * kMoveSpeed;
        if (f.grounded) f.action = FighterAction::Run;
    } else {
        f.vx *= 0.75f;
        f.vz *= 0.75f;
        if (f.grounded) f.action = FighterAction::Idle;
    }

    // Dash (R1)
    if ((pressed & BTN_R1) && f.dash_cooldown <= 0.0f) {
        f.action = FighterAction::Dash;
        f.action_timer = 0.16f;
        f.dash_cooldown = 0.65f;
        f.vx = std::sin(f.yaw) * kDashSpeed;
        f.vz = std::cos(f.yaw) * kDashSpeed;
        return;
    }

    // Jump (X)
    if ((pressed & BTN_CROSS) && f.grounded) {
        f.vy = kJumpVel;
        f.grounded = false;
        f.action = FighterAction::Jump;
        ev.jump = true;
    }
}

void GameWorld::applyCpuAi(FighterState& cpu, const FighterState& target, float dt, GameEvents& ev) {
    if (cpu.action == FighterAction::KO || cpu.hitstun_timer > 0.0f) return;
    if (isAttackAction(cpu.action) || cpu.action == FighterAction::Dash) return;

    float dx = target.x - cpu.x;
    float dz = target.z - cpu.z;
    float dist = std::sqrt(dx * dx + dz * dz);
    float to_target_yaw = std::atan2(dx, dz);
    cpu.yaw = approachAngle(cpu.yaw, to_target_yaw, dt * 8.0f);

    ai_think_timer_ -= dt;
    if (ai_think_timer_ <= 0.0f) {
        ai_think_timer_ = 0.45f;
        ai_strafe_dir_ = -ai_strafe_dir_;
    }

    // Defensive block when player is swinging close
    if (isAttackAction(target.action) && dist < 56.0f && cpu.hp < 85.0f && ai_strafe_dir_ > 0.0f) {
        cpu.action = FighterAction::Block;
        cpu.vx *= 0.7f;
        cpu.vz *= 0.7f;
        return;
    }

    // Close-range attacks with fair cooldowns
    if (dist < 50.0f && cpu.attack_cooldown <= 0.0f) {
        if (cpu.energy >= 45.0f && dist < 58.0f) {
            cpu.energy -= 35.0f;
            startAttack(cpu, FighterAction::AttackSpecial, 0.58f, 1.35f);
            ev.special_cast = true;
            return;
        }
        if (ai_strafe_dir_ > 0.0f) {
            startAttack(cpu, FighterAction::AttackLight, 0.30f, 0.75f);
            ev.light_swing = true;
        } else {
            startAttack(cpu, FighterAction::AttackHeavy, 0.46f, 1.15f);
            ev.heavy_swing = true;
        }
        return;
    }

    // Approach or lightly strafe
    if (dist > 44.0f) {
        float inv = 1.0f / std::max(dist, 1.0f);
        float speed = kMoveSpeed * 0.74f;
        cpu.vx = dx * inv * speed;
        cpu.vz = dz * inv * speed;
        if (cpu.grounded) cpu.action = FighterAction::Run;
    } else {
        float inv = 1.0f / std::max(dist, 1.0f);
        float sx = -dz * inv * ai_strafe_dir_;
        float sz = dx * inv * ai_strafe_dir_;
        cpu.vx = sx * (kMoveSpeed * 0.42f);
        cpu.vz = sz * (kMoveSpeed * 0.42f);
        if (cpu.grounded) cpu.action = FighterAction::Run;
    }
}

void GameWorld::integrateFighter(FighterState& f, float dt) {
    f.anim_time += dt;
    if (f.attack_cooldown > 0.0f) f.attack_cooldown = std::max(0.0f, f.attack_cooldown - dt);
    if (f.dash_cooldown > 0.0f)   f.dash_cooldown = std::max(0.0f, f.dash_cooldown - dt);
    if (f.hit_flash > 0.0f)       f.hit_flash = std::max(0.0f, f.hit_flash - dt * 5.0f);

    if (f.hitstun_timer > 0.0f) {
        f.hitstun_timer = std::max(0.0f, f.hitstun_timer - dt);
        f.vx *= 0.88f;
        f.vz *= 0.88f;
        if (f.hitstun_timer == 0.0f && f.action != FighterAction::KO) {
            f.action = f.grounded ? FighterAction::Idle : FighterAction::Jump;
            f.combo_count = 0;
        }
    }

    if (f.action_timer > 0.0f) {
        f.action_timer = std::max(0.0f, f.action_timer - dt);
        if (isAttackAction(f.action) || f.action == FighterAction::Dash) {
            f.vx *= 0.86f;
            f.vz *= 0.86f;
        }
        if (f.action_timer == 0.0f && f.action != FighterAction::KO && f.hitstun_timer <= 0.0f) {
            f.action = f.grounded ? FighterAction::Idle : FighterAction::Jump;
            f.hit_connected = false;
        }
    }

    if (f.action != FighterAction::KO && f.energy < f.max_energy) {
        f.energy = std::min(f.max_energy, f.energy + dt * 4.5f);
    }

    f.x += f.vx * dt;
    f.z += f.vz * dt;

    if (!f.grounded || f.vy > 0.0f) {
        f.vy += kGravity * dt;
        f.y += f.vy * dt;
        if (f.y <= 0.0f) {
            f.y = 0.0f;
            f.vy = 0.0f;
            f.grounded = true;
            if (f.action == FighterAction::Jump) {
                f.action = FighterAction::Idle;
            }
        }
    }

    f.x = clampf(f.x, -half_w_ + f.radius, half_w_ - f.radius);
    f.z = clampf(f.z, -half_d_ + f.radius, half_d_ - f.radius);
}

void GameWorld::resolveFighterPush(FighterState& a, FighterState& b) {
    float dx = b.x - a.x;
    float dz = b.z - a.z;
    float dist = std::sqrt(dx * dx + dz * dz);
    float min_dist = a.radius + b.radius;
    if (dist < min_dist && std::fabs(a.y - b.y) < 34.0f) {
        float nx = (dist > 0.001f) ? (dx / dist) : 1.0f;
        float nz = (dist > 0.001f) ? (dz / dist) : 0.0f;
        float overlap = 0.5f * (min_dist - dist);
        a.x -= nx * overlap;
        a.z -= nz * overlap;
        b.x += nx * overlap;
        b.z += nz * overlap;
    }
}

void GameWorld::resolveAttack(FighterState& attacker, FighterState& defender, GameEvents& ev) {
    if (!attacker.hasActiveHitbox() || defender.action == FighterAction::KO) return;

    float reach = 34.0f;
    float dmg = 9.0f;
    float kb = 115.0f;
    float stun = 0.22f;
    float gain = 10.0f;
    if (attacker.action == FighterAction::AttackHeavy) {
        reach = 40.0f; dmg = 17.0f; kb = 195.0f; stun = 0.34f; gain = 14.0f;
    } else if (attacker.action == FighterAction::AttackSpecial) {
        reach = 56.0f; dmg = 26.0f; kb = 260.0f; stun = 0.45f; gain = 0.0f;
    }

    float hx = attacker.x + std::sin(attacker.yaw) * (reach * 0.65f);
    float hz = attacker.z + std::cos(attacker.yaw) * (reach * 0.65f);
    float dx = defender.x - hx;
    float dz = defender.z - hz;
    float dy = defender.y - attacker.y;
    float dist_xz = std::sqrt(dx * dx + dz * dz);

    if (dist_xz <= (reach * 0.65f + defender.radius) && std::fabs(dy) < 42.0f) {
        attacker.hit_connected = true;
        attacker.energy = std::min(attacker.max_energy, attacker.energy + gain);

        bool blocked = (defender.action == FighterAction::Block);
        float final_dmg = blocked ? dmg * 0.30f : dmg;
        float final_kb = blocked ? kb * 0.35f : kb;
        defender.hp = std::max(0.0f, defender.hp - final_dmg);
        defender.energy = std::min(defender.max_energy, defender.energy + (blocked ? 6.0f : 9.0f));
        defender.hit_flash = 1.0f;

        float nx = std::sin(attacker.yaw);
        float nz = std::cos(attacker.yaw);
        defender.vx = nx * final_kb;
        defender.vz = nz * final_kb;

        if (blocked) {
            ev.hit_blocked = true;
        } else {
            defender.action = FighterAction::Hurt;
            defender.hitstun_timer = stun;
            defender.combo_count += 1;
            if (attacker.action == FighterAction::AttackHeavy || attacker.action == FighterAction::AttackSpecial) {
                defender.vy = 115.0f;
                defender.grounded = false;
            }
            ev.hit_landed = true;
        }

        if (defender.hp <= 0.0f) {
            defender.action = FighterAction::KO;
            defender.hitstun_timer = 0.0f;
            defender.action_timer = 0.0f;
            ev.ko = true;
        }
    }
}

GameEvents GameWorld::step(float dt, uint16_t p1_buttons) {
    GameEvents ev{};
    dt = clampf(dt, 0.001f, 0.05f);

    if (phase_ != MatchPhase::Playing) {
        const uint16_t pressed = static_cast<uint16_t>(p1_buttons & ~prev_p1_buttons_);
        prev_p1_buttons_ = p1_buttons;
        if (pressed & BTN_START) {
            resetMatch();
            ev.round_reset = true;
        } else {
            integrateFighter(p1_, dt);
            integrateFighter(p2_, dt);
        }
        return ev;
    }

    round_timer_ = std::max(0.0f, round_timer_ - dt);

    applyPlayerInput(p1_, p1_buttons, dt, ev);
    applyCpuAi(p2_, p1_, dt, ev);
    prev_p1_buttons_ = p1_buttons;

    integrateFighter(p1_, dt);
    integrateFighter(p2_, dt);
    resolveFighterPush(p1_, p2_);
    resolveAttack(p1_, p2_, ev);
    resolveAttack(p2_, p1_, ev);

    if (p2_.hp <= 0.0f) {
        phase_ = MatchPhase::P1Win;
    } else if (p1_.hp <= 0.0f) {
        phase_ = MatchPhase::P2Win;
    } else if (round_timer_ <= 0.0f) {
        phase_ = (p1_.hp >= p2_.hp) ? MatchPhase::P1Win : MatchPhase::P2Win;
    }

    return ev;
}

void GameWorld::cameraFocus(float& out_x, float& out_y, float& out_z, float& out_dist) const {
    out_x = 0.5f * (p1_.x + p2_.x);
    out_y = 22.0f + 0.35f * (p1_.y + p2_.y);
    out_z = 0.5f * (p1_.z + p2_.z);
    float dx = p2_.x - p1_.x;
    float dz = p2_.z - p1_.z;
    float sep = std::sqrt(dx * dx + dz * dz);
    out_dist = clampf(145.0f + sep * 0.95f, 165.0f, 340.0f);
}

} // namespace dra2
