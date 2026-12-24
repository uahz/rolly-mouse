#pragma once

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include <string>
#include <algorithm>
#include <chrono>

static constexpr float PI_F = 3.14159265358979323846f;
static constexpr float TAU_F = 6.28318530717958647692f;

// Core physical dimensions tuned to the original video proportions
static constexpr float WHEEL_R = 0.72f;
static constexpr float WHEEL_W = 0.66f;
static constexpr float GRAVITY = 24.0f;
static constexpr float FIXED_DT = 1.0f / 120.0f;

inline float Clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline float Lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float SmoothStepf(float a, float b, float x) {
    float t = Clampf((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
inline float ExpDampf(float cur, float target, float lambda, float dt) {
    return target + (cur - target) * std::exp(-lambda * dt);
}
inline Vector3 V3Lerp(Vector3 a, Vector3 b, float t) { return Vector3Lerp(a, b, t); }
inline Vector3 V3ClampLen(Vector3 v, float maxLen) {
    float l = Vector3Length(v);
    return (l > maxLen && l > 1e-6f) ? Vector3Scale(v, maxLen / l) : v;
}
inline float WrapAngle(float a) {
    while (a > PI_F) a -= TAU_F;
    while (a < -PI_F) a += TAU_F;
    return a;
}
inline float DampAngle(float cur, float target, float lambda, float dt) {
    float d = WrapAngle(target - cur);
    return cur + d * (1.0f - std::exp(-lambda * dt));
}

// Exact analytic spring-damper step (unconditionally stable for any dt, never explodes)
struct Spring1D {
    float x = 0.0f;
    float v = 0.0f;
    void Step(float target, float omega, float zeta, float dt) {
        if (dt <= 0.0f) return;
        if (zeta < 0.999f) {
            zeta = std::max(0.05f, zeta);
            float wd = omega * std::sqrt(1.0f - zeta * zeta);
            float e = std::exp(-zeta * omega * dt);
            float c = std::cos(wd * dt);
            float s = std::sin(wd * dt);
            float d0 = x - target;
            float v0 = v;
            float c1 = d0;
            float c2 = (v0 + zeta * omega * d0) / wd;
            x = target + e * (c1 * c + c2 * s);
            v = e * (-zeta * omega * (c1 * c + c2 * s) + wd * (-c1 * s + c2 * c));
        } else {
            float e = std::exp(-omega * dt);
            float d0 = x - target;
            float v0 = v;
            x = target + (d0 + (v0 + omega * d0) * dt) * e;
            v = (v0 - omega * (v0 + omega * d0) * dt) * e;
        }
    }
};

// Deterministic RNG
struct Rng {
    uint32_t s = 123456789u;
    explicit Rng(uint32_t seed = 123456789u) : s(seed ? seed : 1u) {}
    uint32_t NextU() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float NextF() { return (NextU() & 0x00FFFFFFu) / float(0x1000000u); }
    float Range(float a, float b) { return a + (b - a) * NextF(); }
};

// Hash-based value noise (wrap-friendly)
inline uint32_t Hash2u(int x, int y, uint32_t seed = 0u) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
inline float Hash2f(int x, int y, uint32_t seed = 0u) {
    return (Hash2u(x, y, seed) & 0x00FFFFFFu) / float(0x1000000u);
}
inline float VNoiseWrap(float x, float y, int px, int py, uint32_t seed = 0u) {
    int ix = (int)std::floor(x), iy = (int)std::floor(y);
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    int x0 = ((ix % px) + px) % px, x1 = (x0 + 1) % px;
    int y0 = ((iy % py) + py) % py, y1 = (y0 + 1) % py;
    float a = Hash2f(x0, y0, seed), b = Hash2f(x1, y0, seed);
    float c = Hash2f(x0, y1, seed), d = Hash2f(x1, y1, seed);
    return Lerpf(Lerpf(a, b, fx), Lerpf(c, d, fx), fy);
}
inline float FbmWrap(float x, float y, int px, int py, int oct, uint32_t seed = 0u) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    int fx = px, fy = py;
    for (int i = 0; i < oct; ++i) {
        sum += amp * VNoiseWrap(x * (float)fx / px, y * (float)fy / py, fx, fy, seed + i * 17u);
        norm += amp;
        amp *= 0.5f;
        fx *= 2; fy *= 2;
    }
    return sum / norm;
}

inline Color CColor(int r, int g, int b, int a = 255) { return Color{ (unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)a }; }
inline Color ColorMul(Color a, Color b) {
    return Color{ (unsigned char)(a.r * b.r / 255), (unsigned char)(a.g * b.g / 255),
                  (unsigned char)(a.b * b.b / 255), (unsigned char)(a.a * b.a / 255) };
}
inline Color ColorScaleF(Color c, float k) {
    return CColor((int)Clampf(c.r * k, 0, 255), (int)Clampf(c.g * k, 0, 255), (int)Clampf(c.b * k, 0, 255), c.a);
}
inline Color ColorAlphaF(Color c, float a) {
    return CColor(c.r, c.g, c.b, (int)Clampf(a * 255.0f, 0, 255));
}

// Palette sampled from original video frames
namespace Pal {
    const Color Fur         = CColor(238, 232, 223);
    const Color FurBelly    = CColor(244, 239, 232);
    const Color InnerEar    = CColor(235, 156, 160);
    const Color PawPink     = CColor(243, 142, 154);
    const Color TailPink    = CColor(234, 148, 156);
    const Color NosePink    = CColor(226, 98, 110);
    const Color EyeAmber    = CColor(176, 116, 38);
    const Color EyeDark     = CColor(24, 18, 16);
    const Color ScarfRed    = CColor(198, 22, 32);
    const Color RedPaint    = CColor(192, 28, 32);
    const Color CreamPaint  = CColor(232, 224, 210);
    const Color BlueFrame   = CColor(44, 92, 140);
    const Color BlueStripe  = CColor(24, 96, 156);
    const Color YellowPaint = CColor(232, 174, 36);
    const Color Gold        = CColor(224, 170, 48);
    const Color Brass       = CColor(212, 156, 44);
    const Color RopeTan     = CColor(176, 142, 94);
    const Color DarkWood    = CColor(86, 48, 30);
    const Color PostBrown   = CColor(80, 42, 26);
    const Color SkirtBrown  = CColor(88, 45, 27);
    const Color BridgeRedWood = CColor(128, 66, 40);
    const Color SkyTop      = CColor(122, 164, 210);
    const Color Horizon     = CColor(238, 226, 206);
}

inline Vector3 TransformDir(Vector3 v, Matrix m) {
    return Vector3Normalize(Vector3{m.m0*v.x + m.m4*v.y + m.m8*v.z, m.m1*v.x + m.m5*v.y + m.m9*v.z, m.m2*v.x + m.m6*v.y + m.m10*v.z});
}
