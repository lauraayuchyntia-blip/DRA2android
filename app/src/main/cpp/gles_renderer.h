#pragma once

#include <GLES3/gl3.h>
#include <chrono>
#include <cstdint>
#include <vector>

#include "bmsh_decoder.h"
#include "game_world.h"
#include "gs_hle.h"
#include "gshd_loader.h"
#include "surf_decoder.h"
#include "touch_input.h"

namespace dra2 {

struct GlTextureSlot {
    GLuint id = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

enum class RenderMode {
    PlayableArena,
    Mesh3D,
    TextureGrid,
};

struct PerfStats {
    bool active = false;
    uint32_t frames = 0;
    float elapsed_sec = 0.0f;
    float avg_fps = 0.0f;
    float min_fps = 0.0f;
    float max_frame_ms = 0.0f;
};

class GlesRenderer {
public:
    struct Mat4 { float m[16]{}; };
    GlesRenderer() = default;
    ~GlesRenderer();

    bool init();
    void resize(int width, int height);
    void clearTextures();
    void uploadTextures(const std::vector<DecodedSurface>& surfaces);
    void clearMesh();
    void uploadMesh(const DecodedMesh& mesh);
    void setMaterialTint(const DecodedGshd& gshd);
    void setAutoRotate(bool enabled) { auto_rotate_ = enabled; }
    void setGraphicsSettings(float res_scale, int target_fps, bool nearest_filter, bool rim_light);
    void setMode(RenderMode mode) { mode_ = mode; }
    RenderMode mode() const { return mode_; }
    void toggleMode() {
        if (mode_ == RenderMode::PlayableArena) mode_ = RenderMode::Mesh3D;
        else if (mode_ == RenderMode::Mesh3D) mode_ = RenderMode::TextureGrid;
        else mode_ = RenderMode::PlayableArena;
    }

    // Performance test session (2-3 min profiling)
    void startPerfTest();
    void stopPerfTest();
    PerfStats perfStats() const { return perf_; }

    void render(const TouchInput& input, bool has_iso);
    void renderPlayableArena(const TouchInput& input, const GameWorld& world, bool has_iso);
    void renderGsDrawList(const GsHleContext& gs);
    size_t textureCount() const { return textures_.size(); }
    uint32_t meshTriangleCount() const { return mesh_tri_count_; }

private:
    GLuint compileShader(GLenum type, const char* src);
    GLuint createProgram(const char* vs_src, const char* fs_src);
    void drawColorQuad(float cx, float cy, float hw, float hh, float r, float g, float b, float a);
    void drawTexQuad(GLuint tex_id, float cx, float cy, float hw, float hh);
    void drawMesh3D();
    void drawFighterModel(const FighterState& f, const Mat4& vp, float base_scale, float tint_r, float tint_g, float tint_b);
    void drawArenaHud(const GameWorld& world);
    void applyTextureFilter();
    void updatePerfTiming();

    int width_ = 1280;
    int height_ = 720;
    RenderMode mode_ = RenderMode::Mesh3D;

    GLuint color_prog_ = 0;
    GLuint tex_prog_ = 0;
    GLuint quad_vao_ = 0;
    GLuint quad_vbo_ = 0;
    GLint color_u_rect_ = -1;
    GLint color_u_col_ = -1;
    GLint tex_u_rect_ = -1;
    GLint tex_u_samp_ = -1;

    GLuint mesh_prog_ = 0;
    GLuint mesh_vao_ = 0;
    GLuint mesh_vbo_ = 0;
    GLint mesh_u_mvp_ = -1;
    GLint mesh_u_use_tex_ = -1;
    GLint mesh_u_tint_ = -1;
    GLint mesh_u_rim_ = -1;
    GLint mesh_u_samp_ = -1;
    uint32_t mesh_vert_count_ = 0;
    uint32_t mesh_tri_count_ = 0;
    float mesh_cx_ = 0.0f, mesh_cy_ = 0.0f, mesh_cz_ = 0.0f;
    float mesh_radius_ = 100.0f;
    float mat_tint_[4]{1.0f, 1.0f, 1.0f, 1.0f};

    float cam_yaw_ = 0.35f;
    float cam_dist_scale_ = 2.15f;
    bool auto_rotate_ = true;

    // Configurable graphics settings
    float res_scale_ = 1.0f;
    int target_fps_ = 60;
    bool nearest_filter_ = false;
    bool rim_light_ = true;

    // Performance test state
    PerfStats perf_{};
    std::chrono::steady_clock::time_point last_frame_tp_{};
    std::chrono::steady_clock::time_point perf_start_tp_{};
    bool has_last_tp_ = false;

    std::vector<GlTextureSlot> textures_;
};

} // namespace dra2
