#include <cmath>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <chrono>
#include <android/log.h>
#include <GLES3/gl3.h>

#include <sweetloader/mod.hpp>
#include <sweetloader/hook.hpp>
#include <sweetloader/input.hpp>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "TACZ_FULL", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "TACZ_FULL", __VA_ARGS__)

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
};

struct GunProfile {
    float adsSpeed = 14.0f;
    float zoomMagnification = 1.35f;
    Vec3 sightOffset = {-0.240f, 0.115f, -0.140f};
    float verticalRecoil = 3.0f;
    float horizontalRecoil = 1.1f;
    float viewmodelKickZ = 0.060f;
    bool hasSniperScope = false;
};

struct TaczSystem {
    bool isHoldingGun = false;
    bool isAiming = false;
    bool isSprinting = false;
    std::string currentGunId = "";

    GunProfile defaultProfile;
    std::unordered_map<std::string, GunProfile> gunProfiles;
    GunProfile activeProfile;

    float adsProgress = 0.0f;
    float sprintProgress = 0.0f;
    float crosshairBloom = 0.0f;

    Vec3 camRecoilPos = {0.0f, 0.0f, 0.0f};
    Vec3 camRecoilVel = {0.0f, 0.0f, 0.0f};
    Vec3 vmRecoilPos = {0.0f, 0.0f, 0.0f};
    Vec3 vmRecoilVel = {0.0f, 0.0f, 0.0f};

    float reloadRollPos = 0.0f;
    float reloadRollVel = 0.0f;
    float totalTime = 0.0f;
    std::chrono::steady_clock::time_point lastFrame = std::chrono::steady_clock::now();
};

static TaczSystem g_Tacz;

inline float EaseOutCubic(float t) {
    float f = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - (f * f * f);
}

inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }

inline Vec3 LerpVec3(const Vec3& a, const Vec3& b, float t) {
    return {Lerp(a.x, b.x, t), Lerp(a.y, b.y, t), Lerp(a.z, b.z, t)};
}

void RegisterBuiltInPresets() {
    g_Tacz.defaultProfile = {14.0f, 1.35f, {-0.240f, 0.115f, -0.140f}, 3.0f, 1.1f, 0.060f, false};
    g_Tacz.gunProfiles["tacz:ak47"]     = {13.0f, 1.30f, {-0.245f, 0.122f, -0.150f}, 4.2f, 1.6f, 0.075f, false};
    g_Tacz.gunProfiles["tacz:m4a1"]     = {15.0f, 1.45f, {-0.238f, 0.110f, -0.135f}, 2.8f, 0.9f, 0.055f, false};
    g_Tacz.gunProfiles["tacz:ai_awp"]   = {9.5f,  4.50f, {-0.250f, 0.105f, -0.180f}, 7.5f, 2.0f, 0.110f, true};
}

void LoadGunConfigs() {
    RegisterBuiltInPresets();
    const std::string path = "/sdcard/games/com.mojang/tacz_camera_config.cfg";
    std::ifstream file(path);
    if (!file.is_open()) {
        std::ofstream out(path);
        if (out.is_open()) {
            out << "# gun_id|ads_speed|zoom|sight_x|sight_y|sight_z|pitch|yaw|kick_z|sniper\n";
            out << "default|14.0|1.35|-0.240|0.115|-0.140|3.0|1.1|0.060|0\n";
            out << "tacz:ak47|13.0|1.30|-0.245|0.122|-0.150|4.2|1.6|0.075|0\n";
            out << "tacz:m4a1|15.0|1.45|-0.238|0.110|-0.135|2.8|0.9|0.055|0\n";
            out << "tacz:ai_awp|9.5|4.50|-0.250|0.105|-0.180|7.5|2.0|0.110|1\n";
            out.close();
        }
        g_Tacz.activeProfile = g_Tacz.defaultProfile;
        return;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::stringstream ss(line);
        std::string token;
        std::vector<std::string> parts;
        while (std::getline(ss, token, '|')) parts.push_back(token);
        if (parts.size() >= 10) {
            try {
                GunProfile p = {
                    std::stof(parts[1]), std::stof(parts[2]),
                    {std::stof(parts[3]), std::stof(parts[4]), std::stof(parts[5])},
                    std::stof(parts[6]), std::stof(parts[7]), std::stof(parts[8]),
                    (std::stoi(parts[9]) != 0)
                };
                if (parts[0] == "default") g_Tacz.defaultProfile = p;
                else g_Tacz.gunProfiles[parts[0]] = p;
            } catch (...) {}
        }
    }
    g_Tacz.activeProfile = g_Tacz.defaultProfile;
}
void SelectActiveGun(const std::string& itemId) {
    if (itemId == g_Tacz.currentGunId) return;
    g_Tacz.currentGunId = itemId;
    if (itemId.find("tacz:") != std::string::npos || itemId.find("gun") != std::string::npos) {
        g_Tacz.isHoldingGun = true;
        auto it = g_Tacz.gunProfiles.find(itemId);
        g_Tacz.activeProfile = (it != g_Tacz.gunProfiles.end()) ? it->second : g_Tacz.defaultProfile;
    } else {
        g_Tacz.isHoldingGun = false;
        g_Tacz.isAiming = false;
    }
}

void OnWeaponFire() {
    float adsFactor = Lerp(1.0f, 0.62f, g_Tacz.adsProgress);
    float yawRand = ((std::rand() % 200) / 100.0f - 1.0f) * g_Tacz.activeProfile.horizontalRecoil;
    g_Tacz.camRecoilVel.x += g_Tacz.activeProfile.verticalRecoil * 12.5f * adsFactor;
    g_Tacz.camRecoilVel.y += yawRand * 10.5f * adsFactor;
    g_Tacz.camRecoilVel.z += yawRand * 16.0f;
    g_Tacz.vmRecoilVel.z += g_Tacz.activeProfile.viewmodelKickZ * 30.0f;
    g_Tacz.vmRecoilVel.y += 0.32f * adsFactor;
    g_Tacz.crosshairBloom = std::min(1.0f, g_Tacz.crosshairBloom + 0.35f);
}

void OnWeaponReloadOrBolt() {
    g_Tacz.reloadRollVel += 18.0f;
    g_Tacz.vmRecoilVel.y -= 0.42f;
}

void UpdateTaczFrame() {
    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - g_Tacz.lastFrame).count();
    g_Tacz.lastFrame = now;
    dt = std::clamp(dt, 0.0001f, 0.05f);
    g_Tacz.totalTime += dt;

    float targetAds = (g_Tacz.isHoldingGun && g_Tacz.isAiming) ? 1.0f : 0.0f;
    g_Tacz.adsProgress += (targetAds - g_Tacz.adsProgress) * (1.0f - std::exp(-g_Tacz.activeProfile.adsSpeed * dt));

    float targetSprint = (g_Tacz.isHoldingGun && g_Tacz.isSprinting && !g_Tacz.isAiming) ? 1.0f : 0.0f;
    g_Tacz.sprintProgress += (targetSprint - g_Tacz.sprintProgress) * (1.0f - std::exp(-10.0f * dt));

    g_Tacz.crosshairBloom = std::max(0.0f, g_Tacz.crosshairBloom - dt * 2.8f);

    Vec3 camForce = (g_Tacz.camRecoilPos * -190.0f) - (g_Tacz.camRecoilVel * 19.0f);
    g_Tacz.camRecoilVel += camForce * dt;
    g_Tacz.camRecoilPos += g_Tacz.camRecoilVel * dt;

    Vec3 vmForce = (g_Tacz.vmRecoilPos * -260.0f) - (g_Tacz.vmRecoilVel * 21.0f);
    g_Tacz.vmRecoilVel += vmForce * dt;
    g_Tacz.vmRecoilPos += g_Tacz.vmRecoilVel * dt;

    float rollForce = (-140.0f * g_Tacz.reloadRollPos) - (15.0f * g_Tacz.reloadRollVel);
    g_Tacz.reloadRollVel += rollForce * dt;
    g_Tacz.reloadRollPos += g_Tacz.reloadRollVel * dt;
}

static GLuint g_HudProgram = 0, g_HudVao = 0, g_HudVbo = 0;

void InitHudShader() {
    if (g_HudProgram != 0) return;
    const char* vsSrc = "#version 300 es\nlayout(location=0) in vec2 aPos;\nvoid main(){ gl_Position = vec4(aPos, 0.0, 1.0); }";
    const char* fsSrc = "#version 300 es\nprecision mediump float;\nuniform vec4 uColor;\nout vec4 fragColor;\nvoid main(){ fragColor = uColor; }";
    GLuint vs = glCreateShader(GL_VERTEX_SHADER); glShaderSource(vs, 1, &vsSrc, nullptr); glCompileShader(vs);
    GLuint fs = glCreateShader(GL_FRAGMENT_SHADER); glShaderSource(fs, 1, &fsSrc, nullptr); glCompileShader(fs);
    g_HudProgram = glCreateProgram(); glAttachShader(g_HudProgram, vs); glAttachShader(g_HudProgram, fs); glLinkProgram(g_HudProgram);
    glDeleteShader(vs); glDeleteShader(fs);
    glGenVertexArrays(1, &g_HudVao); glGenBuffers(1, &g_HudVbo);
}

void Draw2DQuadNDC(float x1, float y1, float x2, float y2, float r, float g, float b, float a) {
    float verts[12] = { x1, y1, x2, y1, x2, y2, x1, y1, x2, y2, x1, y2 };
    glBindVertexArray(g_HudVao);
    glBindBuffer(GL_ARRAY_BUFFER, g_HudVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glUniform4f(glGetUniformLocation(g_HudProgram, "uColor"), r, g, b, a);
    glDrawArrays(GL_TRIANGLES, 0, 6);
}

void RenderTaczHudOverlay() {
    if (!g_Tacz.isHoldingGun) return;
    GLint vp[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, vp);
    float sw = (float)vp[2], sh = (float)vp[3];
    if (sw <= 0.0f || sh <= 0.0f) return;

    InitHudShader();
    GLboolean depthOn = glIsEnabled(GL_DEPTH_TEST), blendOn = glIsEnabled(GL_BLEND);
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(g_HudProgram);

    float easedAds = EaseOutCubic(g_Tacz.adsProgress);
    float alpha = 1.0f - easedAds;
    if (alpha > 0.05f) {
        float gapPx = 12.0f + (g_Tacz.crosshairBloom * 28.0f) + (g_Tacz.sprintProgress * 18.0f);
        float gx = (gapPx / sw) * 2.0f, gy = (gapPx / sh) * 2.0f;
        float lx = (10.0f / sw) * 2.0f, ly = (10.0f / sh) * 2.0f;
        float tx = 2.0f / sw, ty = 2.0f / sh;
        Draw2DQuadNDC(-gx - lx, -ty, -gx, ty, 1.0f, 1.0f, 1.0f, alpha);
        Draw2DQuadNDC(gx, -ty, gx + lx, ty, 1.0f, 1.0f, 1.0f, alpha);
        Draw2DQuadNDC(-tx, gy, tx, gy + ly, 1.0f, 1.0f, 1.0f, alpha);
        Draw2DQuadNDC(-tx, -gy - ly, tx, -gy, 1.0f, 1.0f, 1.0f, alpha);
    }

    if (g_Tacz.activeProfile.hasSniperScope && g_Tacz.adsProgress > 0.85f) {
        float rx = 0.88f / (sw / sh);
        Draw2DQuadNDC(-1.0f, -1.0f, -rx, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        Draw2DQuadNDC(rx, -1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        Draw2DQuadNDC(-rx, -1.5f / sh, rx, 1.5f / sh, 0.0f, 0.0f, 0.0f, 0.85f);
        Draw2DQuadNDC(-1.5f / sw, -0.88f, 1.5f / sw, 0.88f, 0.0f, 0.0f, 0.0f, 0.85f);
        Draw2DQuadNDC(-3.0f / sw, -3.0f / sh, 3.0f / sw, 3.0f / sh, 1.0f, 0.1f, 0.1f, 0.95f);
    }
    if (depthOn) glEnable(GL_DEPTH_TEST);
    if (!blendOn) glDisable(GL_BLEND);
}

HOOK_SYMBOL("_ZN13LevelRenderer6getFovEfbf", float, LevelRenderer_getFov, void* self, float a, bool applyEffects, bool b) {
    UpdateTaczFrame();
    float baseFov = orig_LevelRenderer_getFov(self, a, applyEffects, b);
    if (g_Tacz.adsProgress > 0.001f) {
        return Lerp(baseFov, baseFov / g_Tacz.activeProfile.zoomMagnification, EaseOutCubic(g_Tacz.adsProgress));
    }
    return baseFov;
}

HOOK_SYMBOL("_ZN6Camera14setOrientationEfff", void, Camera_setOrientation, void* self, float pitch, float yaw, float roll) {
    if (g_Tacz.isHoldingGun) {
        pitch += g_Tacz.camRecoilPos.x;
        yaw   += g_Tacz.camRecoilPos.y;
        roll  += g_Tacz.camRecoilPos.z + g_Tacz.reloadRollPos;
    }
    orig_Camera_setOrientation(self, pitch, yaw, roll);
}

HOOK_SYMBOL("_ZN11LocalPlayer4turnERK4Vec2", void, LocalPlayer_turn, void* self, Vec2* deltaRot) {
    if (g_Tacz.adsProgress > 0.01f && deltaRot != nullptr) {
        float s = Lerp(1.0f, 1.0f / std::sqrt(g_Tacz.activeProfile.zoomMagnification), g_Tacz.adsProgress);
        Vec2 scaled = {deltaRot->x * s, deltaRot->y * s};
        orig_LocalPlayer_turn(self, &scaled);
        return;
    }
    orig_LocalPlayer_turn(self, deltaRot);
}

HOOK_SYMBOL("_ZN18ItemInHandRenderer16renderItemInHandER13BaseActorRenderContextRK9ItemStack",
            void, ItemInHandRenderer_render, void* self, void* renderCtx, void* itemStack) {
    if (g_Tacz.isHoldingGun) {
        float easedAds = EaseOutCubic(g_Tacz.adsProgress);
        float swayAmp = Lerp(0.0045f, 0.0007f, easedAds);
        Vec3 sway = { std::cos(g_Tacz.totalTime * 1.8f) * swayAmp, std::sin(g_Tacz.totalTime * 3.6f) * swayAmp, 0.0f };
        Vec3 sprint = { 0.06f * g_Tacz.sprintProgress, -0.05f * g_Tacz.sprintProgress, 0.02f * g_Tacz.sprintProgress };
        Vec3 trans = LerpVec3({0.0f, 0.0f, 0.0f}, g_Tacz.activeProfile.sightOffset, easedAds) + g_Tacz.vmRecoilPos + sway + sprint;
        glTranslatef(trans.x, trans.y, trans.z);
        if (g_Tacz.sprintProgress > 0.01f) glRotatef(-28.0f * g_Tacz.sprintProgress, 0.0f, 0.0f, 1.0f);
    }
    orig_ItemInHandRenderer_render(self, renderCtx, itemStack);
    RenderTaczHudOverlay();
}

HOOK_SYMBOL("_ZN11SoundEngine4playERKNSt6__ndk112basic_stringIcNS0_11char_traitsIcEENS0_9allocatorIcEEEERK4Vec3ff",
            void, SoundEngine_play, void* self, const std::string& soundName, const Vec3& pos, float volume, float pitch) {
    if (soundName.find("tacz") != std::string::npos) {
        if (soundName.find("shoot") != std::string::npos || soundName.find("fire") != std::string::npos) OnWeaponFire();
        else if (soundName.find("reload") != std::string::npos || soundName.find("bolt") != std::string::npos) OnWeaponReloadOrBolt();
    }
    orig_SoundEngine_play(self, soundName, pos, volume, pitch);
}

SWEETLOADER_MOD_INIT() {
    LOGI("TACZ Java Camera & Scope System v2.2 Initialized!");
    LoadGunConfigs();
    SweetInput::RegisterActionListener([](const SweetInput::Event& ev) {
        if (ev.action == SweetInput::Action::USE_ITEM) g_Tacz.isAiming = ev.isPressed;
        else if (ev.action == SweetInput::Action::SPRINT) g_Tacz.isSprinting = ev.isPressed;
    });
    SelectActiveGun("tacz:default");
}
