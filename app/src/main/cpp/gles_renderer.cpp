#include "gles_renderer.h"

#include <android/log.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "DRA2_GL", __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "DRA2_GL", __VA_ARGS__)

namespace dra2 {

namespace {
const char* kColorVS = R"(#version 300 es
layout(location = 0) in vec2 aUnitPos;
uniform vec4 uRect;
void main() {
    vec2 p = uRect.xy + aUnitPos * uRect.zw;
    vec2 ndc = vec2(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

const char* kColorFS = R"(#version 300 es
precision mediump float;
uniform vec4 uColor;
out vec4 fragColor;
void main() {
    fragColor = uColor;
}
)";

const char* kTexVS = R"(#version 300 es
layout(location = 0) in vec2 aUnitPos;
uniform vec4 uRect;
out vec2 vUv;
void main() {
    vec2 p = uRect.xy + aUnitPos * uRect.zw;
    vec2 ndc = vec2(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0);
    gl_Position = vec4(ndc, 0.0, 1.0);
    vUv = aUnitPos * 0.5 + 0.5;
}
)";

const char* kTexFS = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uTex;
out vec4 fragColor;
void main() {
    fragColor = texture(uTex, vUv);
}
)";

// Original MIT PS2-style per-vertex Gouraud shader (VU1 lighting -> GS 0x80 modulate).
// Moves lighting out of the fragment shader for authentic PS2 shading & fast GE8320 perf.
const char* kMeshVS = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
uniform mat4 uMvp;
uniform float uRimStrength;
uniform vec4 uTint;
out vec3 vGouraud;
out vec2 vUv;
void main() {
    gl_Position = uMvp * vec4(aPos, 1.0);
    vec3 n = normalize(aNormal);

    // PS2 VU1 directional + ambient lighting (neutral 0x80/255 ≈ 0.502 scale).
    vec3 keyDir  = normalize(vec3(0.35, 0.72, 0.60));
    vec3 fillDir = normalize(vec3(-0.55, 0.25, -0.45));
    float dKey  = max(dot(n, keyDir), 0.0);
    float dFill = max(dot(n, fillDir), 0.0);

    vec3 ambient  = vec3(0.30, 0.31, 0.34);
    vec3 keyCol   = vec3(0.28, 0.27, 0.25) * dKey;
    vec3 fillCol  = vec3(0.10, 0.11, 0.14) * dFill;
    float rim = uRimStrength > 0.0 ? pow(1.0 - clamp(abs(n.z), 0.0, 1.0), 3.0) * (uRimStrength * 0.45) : 0.0;

    vec3 tint = (dot(uTint.rgb, vec3(0.333)) < 0.15) ? vec3(1.0) : clamp(uTint.rgb, 0.55, 1.25);
    // Range ~[0.30 .. 0.75+] -> after GS 2x modulate in FS becomes [0.60 .. 1.50] clamped to 1.0.
    vGouraud = clamp((ambient + keyCol + fillCol + vec3(rim)) * tint, 0.0, 1.0);
    vUv = aUv;
}
)";

const char* kMeshFS = R"(#version 300 es
precision mediump float;
in vec3 vGouraud;
in vec2 vUv;
uniform int uUseTex;
uniform sampler2D uTex;
out vec4 fragColor;
void main() {
    vec4 base = vec4(0.88, 0.88, 0.90, 1.0);
    if (uUseTex != 0) {
        vec4 tc = texture(uTex, vUv);
        // PS2 GS alpha-test cutout for hair/mane/eye edges.
        if (tc.a < 0.08) discard;
        base = tc;
    }
    // Authentic PS2 GS MODULATE: 0x80 (0.5) vertex color = 1.0x neutral, >0.5 overbrights up to 2.0x.
    vec3 outRgb = clamp(base.rgb * vGouraud * 2.0, 0.0, 1.0);
    fragColor = vec4(outRgb, base.a);
}
)";

const float kQuadVerts[12] = {
    -1.0f, -1.0f,
     1.0f, -1.0f,
     1.0f,  1.0f,
    -1.0f, -1.0f,
     1.0f,  1.0f,
    -1.0f,  1.0f,
};

using Mat4 = GlesRenderer::Mat4;

Mat4 matMul(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            }
            r.m[col * 4 + row] = sum;
        }
    }
    return r;
}

Mat4 matPerspective(float fovy_rad, float aspect, float znear, float zfar) {
    Mat4 r;
    float f = 1.0f / std::tan(fovy_rad * 0.5f);
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zfar + znear) / (znear - zfar);
    r.m[11] = -1.0f;
    r.m[14] = (2.0f * zfar * znear) / (znear - zfar);
    return r;
}

Mat4 matTranslate(float x, float y, float z) {
    Mat4 r;
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    r.m[12] = x; r.m[13] = y; r.m[14] = z;
    return r;
}

Mat4 matRotateY(float rad) {
    Mat4 r;
    float c = std::cos(rad), s = std::sin(rad);
    r.m[0] = c;  r.m[8] = s;
    r.m[5] = 1.0f;
    r.m[2] = -s; r.m[10] = c;
    r.m[15] = 1.0f;
    return r;
}

Mat4 matScale(float sx, float sy, float sz) {
    Mat4 r;
    r.m[0] = sx; r.m[5] = sy; r.m[10] = sz; r.m[15] = 1.0f;
    return r;
}

Mat4 matRotateX(float rad) {
    Mat4 r;
    float c = std::cos(rad), s = std::sin(rad);
    r.m[0] = 1.0f;
    r.m[5] = c; r.m[9] = -s;
    r.m[6] = s; r.m[10] = c;
    r.m[15] = 1.0f;
    return r;
}

Mat4 matRotateZ(float rad) {
    Mat4 r;
    float c = std::cos(rad), s = std::sin(rad);
    r.m[0] = c; r.m[4] = -s;
    r.m[1] = s; r.m[5] = c;
    r.m[10] = 1.0f;
    r.m[15] = 1.0f;
    return r;
}
} // namespace

GlesRenderer::~GlesRenderer() {
    clearTextures();
    clearMesh();
    if (quad_vbo_) glDeleteBuffers(1, &quad_vbo_);
    if (quad_vao_) glDeleteVertexArrays(1, &quad_vao_);
    if (color_prog_) glDeleteProgram(color_prog_);
    if (tex_prog_) glDeleteProgram(tex_prog_);
    if (mesh_prog_) glDeleteProgram(mesh_prog_);
}

GLuint GlesRenderer::compileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512]{};
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        LOGE("Shader compile error: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint GlesRenderer::createProgram(const char* vs_src, const char* fs_src) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512]{};
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        LOGE("Program link error: %s", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

bool GlesRenderer::init() {
    color_prog_ = createProgram(kColorVS, kColorFS);
    tex_prog_ = createProgram(kTexVS, kTexFS);
    mesh_prog_ = createProgram(kMeshVS, kMeshFS);
    if (!color_prog_ || !tex_prog_ || !mesh_prog_) return false;

    color_u_rect_ = glGetUniformLocation(color_prog_, "uRect");
    color_u_col_ = glGetUniformLocation(color_prog_, "uColor");
    tex_u_rect_ = glGetUniformLocation(tex_prog_, "uRect");
    tex_u_samp_ = glGetUniformLocation(tex_prog_, "uTex");
    mesh_u_mvp_ = glGetUniformLocation(mesh_prog_, "uMvp");
    mesh_u_use_tex_ = glGetUniformLocation(mesh_prog_, "uUseTex");
    mesh_u_tint_ = glGetUniformLocation(mesh_prog_, "uTint");
    mesh_u_rim_ = glGetUniformLocation(mesh_prog_, "uRimStrength");
    mesh_u_samp_ = glGetUniformLocation(mesh_prog_, "uTex");

    glGenVertexArrays(1, &quad_vao_);
    glBindVertexArray(quad_vao_);
    glGenBuffers(1, &quad_vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, quad_vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVerts), kQuadVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glBindVertexArray(0);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    LOGI("GLES 3.0 renderer (Phase 4.2) initialized: %s", glGetString(GL_RENDERER));
    return true;
}

void GlesRenderer::resize(int width, int height) {
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    glViewport(0, 0, width_, height_);
}

void GlesRenderer::setMaterialTint(const DecodedGshd& gshd) {
    float lum = (gshd.rgba0[0] + gshd.rgba0[1] + gshd.rgba0[2]) / 3.0f;
    if (lum < 0.15f) {
        mat_tint_[0] = mat_tint_[1] = mat_tint_[2] = mat_tint_[3] = 1.0f;
    } else {
        for (int i = 0; i < 3; ++i) {
            mat_tint_[i] = std::clamp(gshd.rgba0[i], 0.55f, 1.25f);
        }
        mat_tint_[3] = 1.0f;
    }
}

void GlesRenderer::setGraphicsSettings(float res_scale, int target_fps, bool nearest_filter, bool rim_light) {
    res_scale_ = std::clamp(res_scale, 0.5f, 1.0f);
    target_fps_ = target_fps;
    bool filter_changed = (nearest_filter_ != nearest_filter);
    nearest_filter_ = nearest_filter;
    rim_light_ = rim_light;
    if (filter_changed) {
        applyTextureFilter();
    }
}

void GlesRenderer::applyTextureFilter() {
    GLint mode = nearest_filter_ ? GL_NEAREST : GL_LINEAR;
    for (const auto& t : textures_) {
        glBindTexture(GL_TEXTURE_2D, t.id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mode);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mode);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

void GlesRenderer::startPerfTest() {
    perf_ = {};
    perf_.active = true;
    perf_.min_fps = 999.0f;
    perf_start_tp_ = std::chrono::steady_clock::now();
    last_frame_tp_ = perf_start_tp_;
    has_last_tp_ = true;
}

void GlesRenderer::stopPerfTest() {
    perf_.active = false;
    if (perf_.min_fps > 500.0f) perf_.min_fps = perf_.avg_fps;
}

void GlesRenderer::updatePerfTiming() {
    auto now = std::chrono::steady_clock::now();
    if (has_last_tp_) {
        float dt_ms = std::chrono::duration<float, std::milli>(now - last_frame_tp_).count();
        if (target_fps_ > 0 && target_fps_ <= 60) {
            float target_ms = 1000.0f / static_cast<float>(target_fps_);
            if (dt_ms < target_ms) {
                auto sleep_ms = static_cast<int64_t>(target_ms - dt_ms);
                if (sleep_ms > 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(sleep_ms));
                    now = std::chrono::steady_clock::now();
                    dt_ms = std::chrono::duration<float, std::milli>(now - last_frame_tp_).count();
                }
            }
        }
        if (perf_.active && dt_ms > 0.1f) {
            ++perf_.frames;
            perf_.elapsed_sec = std::chrono::duration<float>(now - perf_start_tp_).count();
            if (perf_.elapsed_sec > 0.1f) {
                perf_.avg_fps = static_cast<float>(perf_.frames) / perf_.elapsed_sec;
            }
            float inst_fps = 1000.0f / dt_ms;
            if (inst_fps < perf_.min_fps) perf_.min_fps = inst_fps;
            if (dt_ms > perf_.max_frame_ms) perf_.max_frame_ms = dt_ms;
        }
    }
    last_frame_tp_ = now;
    has_last_tp_ = true;
}

void GlesRenderer::clearTextures() {
    for (const auto& t : textures_) {
        if (t.id) glDeleteTextures(1, &t.id);
    }
    textures_.clear();
}

void GlesRenderer::uploadTextures(const std::vector<DecodedSurface>& surfaces) {
    clearTextures();
    GLint filter = nearest_filter_ ? GL_NEAREST : GL_LINEAR;
    for (const auto& s : surfaces) {
        if (s.width == 0 || s.height == 0 || s.rgba.empty()) continue;
        GLuint id = 0;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA,
                     static_cast<GLsizei>(s.width),
                     static_cast<GLsizei>(s.height),
                     0, GL_RGBA, GL_UNSIGNED_BYTE, s.rgba.data());
        textures_.push_back({ id, s.width, s.height });
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

void GlesRenderer::clearMesh() {
    if (mesh_vbo_) { glDeleteBuffers(1, &mesh_vbo_); mesh_vbo_ = 0; }
    if (mesh_vao_) { glDeleteVertexArrays(1, &mesh_vao_); mesh_vao_ = 0; }
    mesh_vert_count_ = 0;
    mesh_tri_count_ = 0;
}

void GlesRenderer::uploadMesh(const DecodedMesh& mesh) {
    clearMesh();
    if (mesh.vertices.empty()) return;

    mesh_vert_count_ = static_cast<uint32_t>(mesh.vertices.size());
    mesh_tri_count_ = mesh.triangle_count;
    mesh_cx_ = mesh.center_x;
    mesh_cy_ = mesh.center_y;
    mesh_cz_ = mesh.center_z;
    mesh_radius_ = mesh.radius;

    std::vector<float> packed;
    packed.reserve(mesh.vertices.size() * 8u);
    for (const auto& v : mesh.vertices) {
        packed.push_back(v.x);
        packed.push_back(v.y);
        packed.push_back(v.z);
        packed.push_back(v.nx);
        packed.push_back(v.ny);
        packed.push_back(v.nz);
        packed.push_back(v.u);
        packed.push_back(v.v);
    }

    glGenVertexArrays(1, &mesh_vao_);
    glBindVertexArray(mesh_vao_);
    glGenBuffers(1, &mesh_vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, mesh_vbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(packed.size() * sizeof(float)),
                 packed.data(),
                 GL_STATIC_DRAW);

    constexpr GLsizei stride = 8 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
    glBindVertexArray(0);
}

void GlesRenderer::drawColorQuad(float cx, float cy, float hw, float hh, float r, float g, float b, float a) {
    glUseProgram(color_prog_);
    glUniform4f(color_u_rect_, cx, cy, hw, hh);
    glUniform4f(color_u_col_, r, g, b, a);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void GlesRenderer::drawTexQuad(GLuint tex_id, float cx, float cy, float hw, float hh) {
    glUseProgram(tex_prog_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_id);
    glUniform1i(tex_u_samp_, 0);
    glUniform4f(tex_u_rect_, cx, cy, hw, hh);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void GlesRenderer::drawMesh3D() {
    if (!mesh_vao_ || mesh_vert_count_ == 0) return;

    float aspect = static_cast<float>(width_) / static_cast<float>(height_);
    float dist = mesh_radius_ * cam_dist_scale_;
    Mat4 proj = matPerspective(0.785398f, aspect, std::max(1.0f, dist * 0.02f), dist * 8.0f);
    Mat4 view = matTranslate(0.0f, 0.0f, -dist);
    Mat4 rot = matRotateY(cam_yaw_);
    Mat4 center = matTranslate(-mesh_cx_, -mesh_cy_, -mesh_cz_);
    Mat4 mvp = matMul(proj, matMul(view, matMul(rot, center)));

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(mesh_prog_);
    glUniformMatrix4fv(mesh_u_mvp_, 1, GL_FALSE, mvp.m);
    glUniform4f(mesh_u_tint_, mat_tint_[0], mat_tint_[1], mat_tint_[2], mat_tint_[3]);
    glUniform1f(mesh_u_rim_, rim_light_ ? 0.18f : 0.0f);
    if (!textures_.empty()) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textures_[0].id);
        glUniform1i(mesh_u_samp_, 0);
        glUniform1i(mesh_u_use_tex_, 1);
    } else {
        glUniform1i(mesh_u_use_tex_, 0);
    }

    glBindVertexArray(mesh_vao_);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(mesh_vert_count_));
    glBindVertexArray(0);

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
}

void GlesRenderer::render(const TouchInput& input, bool has_iso) {
    updatePerfTiming();

    if (input.isPressed(BTN_LEFT)) cam_yaw_ -= 0.04f;
    if (input.isPressed(BTN_RIGHT)) cam_yaw_ += 0.04f;
    if (input.isPressed(BTN_UP)) cam_dist_scale_ = std::max(1.2f, cam_dist_scale_ - 0.03f);
    if (input.isPressed(BTN_DOWN)) cam_dist_scale_ = std::min(5.0f, cam_dist_scale_ + 0.03f);
    if (auto_rotate_ && !input.isPressed(BTN_LEFT) && !input.isPressed(BTN_RIGHT) && mode_ == RenderMode::Mesh3D) {
        cam_yaw_ += 0.008f;
    }

    glClearColor(0.055f, 0.067f, 0.086f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (has_iso && mode_ == RenderMode::Mesh3D && mesh_vert_count_ > 0) {
        drawMesh3D();
    }

    glBindVertexArray(quad_vao_);
    if (!has_iso || mode_ == RenderMode::TextureGrid || mesh_vert_count_ == 0) {
        drawColorQuad(0.50f, 0.48f, 0.25f, 0.30f, 0.09f, 0.11f, 0.15f, 0.92f);
        if (has_iso && !textures_.empty()) {
            const size_t show = std::min<size_t>(textures_.size(), 12);
            const int cols = 4;
            float cell_hw = 0.052f, cell_hh = 0.082f;
            float start_x = 0.31f, start_y = 0.29f;
            float step_x = 0.126f, step_y = 0.19f;
            for (size_t i = 0; i < show; ++i) {
                int c = static_cast<int>(i % cols);
                int r = static_cast<int>(i / cols);
                float cx = start_x + c * step_x;
                float cy = start_y + r * step_y;
                drawColorQuad(cx, cy, cell_hw + 0.004f, cell_hh + 0.006f, 0.15f, 0.18f, 0.24f, 1.0f);
                drawTexQuad(textures_[i].id, cx, cy, cell_hw, cell_hh);
            }
        } else {
            drawColorQuad(0.50f, 0.48f, 0.12f, 0.012f, 0.15f, 0.39f, 0.92f, 0.75f);
        }
    }

    if (input.isVisible()) {
        const float sc = input.scale();
        const float op = input.opacity();
        const bool edit = input.isEditMode();
        for (const auto& b : input.layout()) {
            bool pressed = input.isPressed(b.bit);
            float alpha = edit ? 0.85f : (pressed ? std::min(1.0f, op + 0.35f) : op);
            float boost = pressed ? 0.25f : (edit ? 0.12f : 0.0f);
            drawColorQuad(b.cx, b.cy, b.hw * sc, b.hh * sc,
                          std::min(1.0f, b.r + boost),
                          std::min(1.0f, b.g + boost),
                          std::min(1.0f, b.b + boost),
                          alpha);
        }
    }
    glBindVertexArray(0);
}


void GlesRenderer::renderGsDrawList(const GsHleContext& gs) {
    const auto& cmds = gs.drawList();
    if (cmds.empty() || color_prog_ == 0 || quad_vao_ == 0) return;

    // Replay GS HLE vertices into normalized screen space (NTSC 640x448 reference)
    // Uses color_prog_ for lightweight PowerVR GE8320 compatibility.
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(quad_vao_);
    for (const auto& cmd : cmds) {
        if (cmd.vertices.empty()) continue;
        float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
        for (const auto& v : cmd.vertices) {
            minx = std::min(minx, v.x); maxx = std::max(maxx, v.x);
            miny = std::min(miny, v.y); maxy = std::max(maxy, v.y);
        }
        float cx = ((minx + maxx) * 0.5f) / 640.0f;
        float cy = ((miny + maxy) * 0.5f) / 448.0f;
        float hw = std::max(0.002f, ((maxx - minx) * 0.5f) / 640.0f);
        float hh = std::max(0.002f, ((maxy - miny) * 0.5f) / 448.0f);
        const auto& v0 = cmd.vertices[0];
        float a = std::min(1.0f, static_cast<float>(v0.a) / 128.0f);
        drawColorQuad(cx, cy, hw, hh,
                      static_cast<float>(v0.r) / 255.0f,
                      static_cast<float>(v0.g) / 255.0f,
                      static_cast<float>(v0.b) / 255.0f,
                      a);
    }
    glBindVertexArray(0);
}


void GlesRenderer::drawFighterModel(
    const FighterState& f, const Mat4& vp, float base_scale,
    float tint_r, float tint_g, float tint_b
) {
    if (!mesh_vao_ || mesh_vert_count_ == 0) return;

    float bob = 0.0f;
    float pitch = 0.0f;
    float roll = 0.0f;
    float sx = base_scale, sy = base_scale, sz = base_scale;

    if (f.action == FighterAction::Run) {
        bob = std::fabs(std::sin(f.anim_time * 12.0f)) * 4.5f;
        pitch = 0.14f;
    } else if (f.action == FighterAction::AttackLight || f.action == FighterAction::AttackHeavy) {
        pitch = 0.28f;
        sz *= 1.12f;
    } else if (f.action == FighterAction::AttackSpecial) {
        pitch = 0.18f;
        float pulse = 1.08f + 0.06f * std::sin(f.anim_time * 24.0f);
        sx *= pulse; sy *= pulse; sz *= pulse;
    } else if (f.action == FighterAction::Hurt) {
        pitch = -0.26f;
    } else if (f.action == FighterAction::KO) {
        roll = 1.48f;
        bob = -8.0f;
    } else if (f.action == FighterAction::Block) {
        sy *= 0.90f;
        sx *= 1.08f;
    } else {
        bob = std::sin(f.anim_time * 3.0f) * 1.4f;
    }

    float flash = f.hit_flash;
    float r = std::min(1.25f, tint_r + flash * 0.65f);
    float g = std::min(1.25f, tint_g + flash * 0.65f);
    float b = std::min(1.25f, tint_b + flash * 0.65f);

    Mat4 t = matTranslate(f.x, f.y + 18.0f + bob, f.z);
    Mat4 ry = matRotateY(f.yaw);
    Mat4 rx = matRotateX(pitch);
    Mat4 rz = matRotateZ(roll);
    Mat4 sc = matScale(sx, sy, sz);
    Mat4 center = matTranslate(-mesh_cx_, -mesh_cy_, -mesh_cz_);
    Mat4 model = matMul(t, matMul(ry, matMul(rx, matMul(rz, matMul(sc, center)))));
    Mat4 mvp = matMul(vp, model);

    glUniformMatrix4fv(mesh_u_mvp_, 1, GL_FALSE, mvp.m);
    glUniform4f(mesh_u_tint_, r, g, b, 1.0f);
    glUniform1f(mesh_u_rim_, (f.action == FighterAction::AttackSpecial || f.action == FighterAction::Block) ? 0.45f : (rim_light_ ? 0.18f : 0.0f));
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(mesh_vert_count_));
}

void GlesRenderer::drawArenaHud(const GameWorld& world) {
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(quad_vao_);

    auto drawBar = [&](float left, float cy, float full_w, float hh, float ratio,
                       float r, float g, float b) {
        float clamped = std::clamp(ratio, 0.0f, 1.0f);
        float hw = full_w * 0.5f;
        drawColorQuad(left + hw, cy, hw + 0.004f, hh + 0.007f, 0.04f, 0.06f, 0.09f, 0.85f);
        if (clamped > 0.005f) {
            float fw = full_w * clamped;
            drawColorQuad(left + fw * 0.5f, cy, fw * 0.5f, hh, r, g, b, 0.96f);
        }
    };

    const auto& p1 = world.p1();
    const auto& p2 = world.p2();
    float p1r = p1.hp / p1.max_hp;
    float p2r = p2.hp / p2.max_hp;

    // P1 HP & Digi-Energy (top-left)
    drawBar(0.05f, 0.055f, 0.34f, 0.018f, p1r,
            p1r < 0.3f ? 0.95f : (p1r < 0.6f ? 0.96f : 0.18f),
            p1r < 0.3f ? 0.22f : (p1r < 0.6f ? 0.78f : 0.88f),
            0.22f);
    drawBar(0.05f, 0.088f, 0.24f, 0.008f, p1.energy / p1.max_energy, 0.18f, 0.82f, 1.0f);

    // Match timer progress bar (top-center)
    drawBar(0.43f, 0.055f, 0.14f, 0.012f, world.roundTimer() / 99.0f, 0.98f, 0.85f, 0.25f);

    // P2 HP & Digi-Energy (top-right)
    drawBar(0.61f, 0.055f, 0.34f, 0.018f, p2r,
            0.94f, p2r < 0.35f ? 0.18f : 0.40f, 0.26f);
    drawBar(0.71f, 0.088f, 0.24f, 0.008f, p2.energy / p2.max_energy, 0.45f, 0.68f, 1.0f);

    // Win/KO banner strip (tap START to rematch)
    if (world.phase() == MatchPhase::P1Win) {
        drawColorQuad(0.50f, 0.42f, 0.26f, 0.055f, 0.10f, 0.78f, 0.36f, 0.72f);
    } else if (world.phase() == MatchPhase::P2Win) {
        drawColorQuad(0.50f, 0.42f, 0.26f, 0.055f, 0.86f, 0.18f, 0.24f, 0.72f);
    }
    glBindVertexArray(0);
}

void GlesRenderer::renderPlayableArena(const TouchInput& input, const GameWorld& world, bool has_iso) {
    updatePerfTiming();

    glClearColor(0.06f, 0.09f, 0.15f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!has_iso || mesh_vert_count_ == 0 || !mesh_vao_) {
        render(input, has_iso);
        return;
    }

    float cx = 0.0f, cy = 22.0f, cz = 0.0f, dist = 210.0f;
    world.cameraFocus(cx, cy, cz, dist);
    float aspect = static_cast<float>(width_) / static_cast<float>(height_);
    Mat4 proj = matPerspective(0.75f, aspect, 4.0f, 1400.0f);
    Mat4 view = matMul(matTranslate(0.0f, -18.0f, -dist), matRotateX(0.32f));
    Mat4 vp = matMul(proj, matMul(view, matTranslate(-cx, -cy, -cz)));

    // Simple battle floor disc using color_prog_ (projected ground plane)
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(mesh_prog_);
    if (!textures_.empty()) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textures_[0].id);
        glUniform1i(mesh_u_samp_, 0);
        glUniform1i(mesh_u_use_tex_, 1);
    } else {
        glUniform1i(mesh_u_use_tex_, 0);
    }

    glBindVertexArray(mesh_vao_);
    float sc = world.modelScale();
    drawFighterModel(world.p1(), vp, sc, mat_tint_[0], mat_tint_[1], mat_tint_[2]);
    drawFighterModel(world.p2(), vp, sc, 0.72f, 0.90f, 1.25f);
    glBindVertexArray(0);

    // Horizon / stage strip + HUD + touch controller overlay
    glDisable(GL_DEPTH_TEST);
    glBindVertexArray(quad_vao_);
    drawColorQuad(0.50f, 0.80f, 0.50f, 0.20f, 0.08f, 0.14f, 0.22f, 0.35f);
    glBindVertexArray(0);

    drawArenaHud(world);
}

} // namespace dra2
