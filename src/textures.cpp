#include "textures.h"
#include "baked_res.h"
#include <cstring>

namespace {

inline float Sqr(float x) { return x * x; }

// Anti-aliased blend at pixel (x,y) using coverage alpha
struct Canvas {
    int w, h;
    std::vector<Color> px;
    Canvas(int W, int H) : w(W), h(H), px(W * H, CColor(255, 255, 255)) {}
    inline void Blend(int x, int y, Color c, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.001f) return;
        a = Clampf(a, 0.0f, 1.0f);
        Color& d = px[y * w + x];
        float da = a;
        d.r = (unsigned char)Clampf(c.r * da + d.r * (1.0f - da) + 0.5f, 0, 255);
        d.g = (unsigned char)Clampf(c.g * da + d.g * (1.0f - da) + 0.5f, 0, 255);
        d.b = (unsigned char)Clampf(c.b * da + d.b * (1.0f - da) + 0.5f, 0, 255);
        d.a = 255;
    }
    // Fill circle with soft antialiased edge; optional per-pixel color shading callback via lambda
    template <typename ColFn>
    void CircleAA(float cx, float cy, float r, float softness, ColFn colFn, float alphaMul = 1.0f) {
        int x0 = std::max(0, (int)std::floor(cx - r - softness - 2));
        int x1 = std::min(w - 1, (int)std::ceil(cx + r + softness + 2));
        int y0 = std::max(0, (int)std::floor(cy - r - softness - 2));
        int y1 = std::min(h - 1, (int)std::ceil(cy + r + softness + 2));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                float dx = (x + 0.5f) - cx, dy = (y + 0.5f) - cy;
                float d = std::sqrt(dx * dx + dy * dy);
                float cov = Clampf((r - d) / softness + 0.5f, 0.0f, 1.0f) * alphaMul;
                if (cov > 0.002f) Blend(x, y, colFn(dx, dy, d / std::max(0.001f, r)), cov);
            }
        }
    }
    void Circle(float cx, float cy, float r, Color c, float alphaMul = 1.0f) {
        CircleAA(cx, cy, r, 1.2f, [c](float, float, float) { return c; }, alphaMul);
    }
    // Ellipse with rotation
    void EllipseAA(float cx, float cy, float rx, float ry, float rot, Color c, float alphaMul = 1.0f) {
        float cr = std::cos(rot), sr = std::sin(rot);
        float br = std::max(rx, ry) + 2.0f;
        int x0 = std::max(0, (int)std::floor(cx - br)), x1 = std::min(w - 1, (int)std::ceil(cx + br));
        int y0 = std::max(0, (int)std::floor(cy - br)), y1 = std::min(h - 1, (int)std::ceil(cy + br));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                float dx = (x + 0.5f) - cx, dy = (y + 0.5f) - cy;
                float lx = dx * cr + dy * sr, ly = -dx * sr + dy * cr;
                float d = std::sqrt(Sqr(lx / rx) + Sqr(ly / ry));
                float cov = Clampf((1.0f - d) * std::min(rx, ry) * 0.6f + 0.5f, 0.0f, 1.0f) * alphaMul;
                if (cov > 0.002f) Blend(x, y, c, cov);
            }
        }
    }
    // Ring (outline) circle
    void RingAA(float cx, float cy, float R, float stroke, Color c) {
        float outer = R + stroke * 0.5f + 2.0f;
        int x0 = std::max(0, (int)std::floor(cx - outer)), x1 = std::min(w - 1, (int)std::ceil(cx + outer));
        int y0 = std::max(0, (int)std::floor(cy - outer)), y1 = std::min(h - 1, (int)std::ceil(cy + outer));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                float dx = (x + 0.5f) - cx, dy = (y + 0.5f) - cy;
                float d = std::abs(std::sqrt(dx * dx + dy * dy) - R);
                float cov = Clampf((stroke * 0.5f - d) + 0.5f, 0.0f, 1.0f);
                if (cov > 0.002f) Blend(x, y, c, cov);
            }
        }
    }
    // Thick rounded segment (capsule)
    void CapsuleAA(float ax, float ay, float bx, float by, float r, Color c) {
        int x0 = std::max(0, (int)std::floor(std::min(ax, bx) - r - 2));
        int x1 = std::min(w - 1, (int)std::ceil(std::max(ax, bx) + r + 2));
        int y0 = std::max(0, (int)std::floor(std::min(ay, by) - r - 2));
        int y1 = std::min(h - 1, (int)std::ceil(std::max(ay, by) + r + 2));
        float vx = bx - ax, vy = by - ay;
        float vv = vx * vx + vy * vy;
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                float px = (x + 0.5f) - ax, py = (y + 0.5f) - ay;
                float t = (vv > 1e-6f) ? Clampf((px * vx + py * vy) / vv, 0.0f, 1.0f) : 0.0f;
                float dx = px - t * vx, dy = py - t * vy;
                float d = std::sqrt(dx * dx + dy * dy);
                float cov = Clampf((r - d) + 0.5f, 0.0f, 1.0f);
                if (cov > 0.002f) Blend(x, y, c, cov);
            }
        }
    }
    // Polyline made of capsules (round joints)
    void PolylineAA(const std::vector<Vector2>& pts, float r, Color c) {
        for (size_t i = 0; i + 1 < pts.size(); ++i) CapsuleAA(pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y, r, c);
    }
    void RectAA(float x0, float y0, float x1, float y1, Color c) {
        for (int y = std::max(0, (int)y0); y < std::min(h, (int)y1); ++y)
            for (int x = std::max(0, (int)x0); x < std::min(w, (int)x1); ++x) Blend(x, y, c, 1.0f);
    }
    // Fill convex polygon by half-plane SDF
    void ConvexPolyAA(const std::vector<Vector2>& pts, Color c) {
        float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
        for (auto& p : pts) { minx = std::min(minx, p.x); miny = std::min(miny, p.y); maxx = std::max(maxx, p.x); maxy = std::max(maxy, p.y); }
        for (int y = std::max(0, (int)miny - 2); y < std::min(h, (int)maxy + 3); ++y) {
            for (int x = std::max(0, (int)minx - 2); x < std::min(w, (int)maxx + 3); ++x) {
                float px = x + 0.5f, py = y + 0.5f;
                float minDist = 1e9f;
                bool inside = true;
                for (size_t i = 0; i < pts.size(); ++i) {
                    Vector2 a = pts[i], b = pts[(i + 1) % pts.size()];
                    float ex = b.x - a.x, ey = b.y - a.y;
                    float cross = ex * (py - a.y) - ey * (px - a.x);
                    if (cross > 0.0f) inside = false;
                    float len = std::sqrt(ex * ex + ey * ey) + 1e-6f;
                    minDist = std::min(minDist, -cross / len);
                }
                float cov = inside ? Clampf(minDist + 0.5f, 0.0f, 1.0f) : 0.0f;
                if (cov > 0.002f) Blend(x, y, c, cov);
            }
        }
    }
};

// Draw a rounded ROLLY glyph in box (ox, oy, gw, gh)
void DrawGlyph(Canvas& cv, char ch, float ox, float oy, float gw, float gh, float strokeR, Color c) {
    auto P = [&](float u, float v) -> Vector2 { return Vector2{ ox + u * gw, oy + (1.0f - v) * gh }; };
    if (ch == 'R') {
        cv.PolylineAA({ P(0.14f, 0.04f), P(0.14f, 0.96f) }, strokeR, c);
        cv.PolylineAA({ P(0.14f, 0.94f), P(0.52f, 0.94f), P(0.80f, 0.80f), P(0.80f, 0.62f), P(0.52f, 0.48f), P(0.14f, 0.48f) }, strokeR, c);
        cv.PolylineAA({ P(0.46f, 0.48f), P(0.86f, 0.04f) }, strokeR, c);
    } else if (ch == 'O') {
        cv.RingAA(ox + gw * 0.5f, oy + gh * 0.5f, std::min(gw, gh) * 0.40f, strokeR * 2.0f, c);
    } else if (ch == 'L') {
        cv.PolylineAA({ P(0.20f, 0.96f), P(0.20f, 0.08f), P(0.86f, 0.08f) }, strokeR, c);
    } else if (ch == 'Y') {
        cv.PolylineAA({ P(0.10f, 0.96f), P(0.48f, 0.50f), P(0.86f, 0.96f) }, strokeR, c);
        cv.PolylineAA({ P(0.48f, 0.50f), P(0.48f, 0.06f) }, strokeR, c);
    }
}

// Cute mouse emblem on dark badge (solid golden mouse head + brown facial cutouts)
void DrawBadgeMouse(Canvas& cv, float cx, float cy, float s, Color goldCol, Color darkCol) {
    cv.Circle(cx - s * 0.48f, cy - s * 0.46f, s * 0.33f, goldCol);
    cv.Circle(cx + s * 0.48f, cy - s * 0.46f, s * 0.33f, goldCol);
    cv.Circle(cx, cy + s * 0.14f, s * 0.62f, goldCol);
    cv.EllipseAA(cx - s * 0.48f, cy - s * 0.44f, s * 0.15f, s * 0.17f, 0.2f, darkCol);
    cv.EllipseAA(cx + s * 0.48f, cy - s * 0.44f, s * 0.15f, s * 0.17f, -0.2f, darkCol);
    cv.EllipseAA(cx - s * 0.22f, cy + s * 0.04f, s * 0.075f, s * 0.10f, 0.0f, darkCol);
    cv.EllipseAA(cx + s * 0.22f, cy + s * 0.04f, s * 0.075f, s * 0.10f, 0.0f, darkCol);
    cv.EllipseAA(cx, cy + s * 0.30f, s * 0.09f, s * 0.07f, 0.0f, darkCol);
    cv.RingAA(cx, cy + s * 0.44f, s * 0.15f, s * 0.045f, darkCol);
}

// Outline mouse logo for ROLLY band (cream outline)
void DrawOutlineMouse(Canvas& cv, float cx, float cy, float s, Color col) {
    float sw = s * 0.085f;
    cv.RingAA(cx - s * 0.46f, cy - s * 0.44f, s * 0.25f, sw, col);
    cv.RingAA(cx + s * 0.46f, cy - s * 0.44f, s * 0.25f, sw, col);
    // Head outline broken subtly under ears? Full head circle overlaps ear bottoms like original sketch logo
    cv.RingAA(cx, cy + s * 0.16f, s * 0.50f, sw, col);
    // Clear inner overlap of ear circles inside head slightly by painting brown inner patch?
    // Keep cute overlapping cartoon outline; add nose and whisker-smile:
    cv.Circle(cx, cy + s * 0.18f, s * 0.07f, col);
    cv.PolylineAA({ {cx - s * 0.16f, cy + s * 0.32f}, {cx, cy + s * 0.40f}, {cx + s * 0.16f, cy + s * 0.32f} }, sw * 0.6f, col);
}

Texture2D GenPlankTex() {
    const int W = 1024, H = 1024;
    Canvas cv(W, H);
    const int rows = 8;
    const int rowH = H / rows; // 128 px -> plank width = 1.0m when scale = 8m per V tile
    Rng rng(77);
    for (int y = 0; y < H; ++y) {
        int row = y / rowH;
        float vLocal = (y % rowH) / float(rowH); // 0..1 within plank
        float tone = 0.90f + 0.20f * Hash2f(row, 3, 91); // per-plank brightness variance
        float warmShift = Hash2f(row, 9, 33) - 0.5f;
        for (int x = 0; x < W; ++x) {
            float u = x / float(W);
            // Wood grain rings warped along plank length (U)
            float warp = FbmWrap(u * 8.0f, vLocal * 3.0f + row * 5.3f, 8, 24, 3, 11u + row);
            float ringCoord = vLocal * 17.0f + warp * 5.5f + row * 1.7f;
            float grain = std::sin(ringCoord * TAU_F * 0.5f) * 0.5f + 0.5f;
            float streak = VNoiseWrap(u * 96.0f, vLocal * 40.0f + row * 13.0f, 96, 320, 51u + row);
            float pore = VNoiseWrap(u * 256.0f, vLocal * 80.0f, 256, 640, 123u + row);
            float g = tone * (0.90f + 0.10f * grain + 0.09f * (streak - 0.5f) + 0.05f * (pore - 0.5f));
            // Subtle darker heartwood patches
            float patch = FbmWrap(u * 4.0f, vLocal * 2.0f, 4, 16, 2, 9u + row);
            g *= 0.95f + 0.10f * patch;

            // Seam at row boundary (V = k * rowH) -> crisp dark gap + tiny bevel highlight
            float edgeDistPx = std::min(y % rowH, rowH - (y % rowH)) + 0.5f;
            if (edgeDistPx < 3.4f) {
                float t = edgeDistPx / 3.4f;
                g *= Lerpf(0.36f, 1.0f, t);
            } else if (edgeDistPx < 5.5f) {
                g *= 1.04f; // tiny bevel catch-light
            }

            Color c = CColor((int)Clampf(198 * g + warmShift * 14, 0, 255),
                             (int)Clampf(146 * g + warmShift * 6, 0, 255),
                             (int)Clampf(98 * g, 0, 255));
            cv.px[y * W + x] = c;
        }
    }

    // Cross butt joints & paired nail dots (wrap-safe across U)
    for (int row = 0; row < rows; ++row) {
        float yMid = row * rowH + rowH * 0.5f;
        for (int j = 0; j < 2; ++j) {
            float jx = (row * 347.0f + j * 512.0f) - 80.0f;
            jx = std::fmod(jx + W, (float)W);
            // Draw joint line at jx (and wrap copies)
            for (int rep = -1; rep <= 1; ++rep) {
                float jxr = jx + rep * W;
                if (jxr < -10 || jxr > W + 10) continue;
                cv.CapsuleAA(jxr, row * rowH + 2.0f, jxr, (row + 1) * rowH - 2.0f, 1.7f, CColor(78, 48, 28));
                cv.CapsuleAA(jxr + 2.6f, row * rowH + 4.0f, jxr + 2.6f, (row + 1) * rowH - 4.0f, 1.1f, CColor(224, 174, 120));
                // Nail pairs on both sides of butt joint
                for (float side : {-12.0f, 12.0f}) {
                    for (float dy : {-38.0f, 38.0f}) {
                        cv.Circle(jxr + side, yMid + dy, 3.0f, CColor(112, 74, 44), 0.85f);
                        cv.Circle(jxr + side - 0.6f, yMid + dy - 0.6f, 1.7f, CColor(66, 42, 24), 0.85f);
                    }
                }
            }
        }
    }
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_REPEAT);
}

Texture2D GenDarkWoodTex() {
    const int W = 512, H = 512;
    Canvas cv(W, H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float u = x / float(W), v = y / float(H);
            float warp = FbmWrap(u * 6.0f, v * 6.0f, 6, 6, 3, 301u);
            float grain = std::sin((v * 34.0f + warp * 6.0f) * TAU_F * 0.5f) * 0.5f + 0.5f;
            float fine = VNoiseWrap(u * 40.0f, v * 220.0f, 40, 220, 307u);
            float g = 0.86f + 0.18f * grain + 0.12f * (fine - 0.5f);
            cv.px[y * W + x] = CColor((int)Clampf(98 * g, 0, 255), (int)Clampf(58 * g, 0, 255), (int)Clampf(36 * g, 0, 255));
        }
    }
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_REPEAT);
}

Texture2D GenRedPaintTex() {
    const int W = 512, H = 512;
    Canvas cv(W, H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float u = x / float(W), v = y / float(H);
            float n = FbmWrap(u * 12.0f, v * 12.0f, 12, 12, 3, 401u);
            float streak = VNoiseWrap(u * 120.0f, v * 8.0f, 120, 8, 409u);
            float g = 0.92f + 0.10f * n + 0.05f * (streak - 0.5f);
            cv.px[y * W + x] = CColor((int)Clampf(196 * g, 0, 255), (int)Clampf(28 * g, 0, 255), (int)Clampf(32 * g, 0, 255));
        }
    }
    Rng rng(411);
    // Light wood chips showing through red paint (authentic in f_14!)
    for (int i = 0; i < 70; ++i) {
        float cx = rng.Range(0, W), cy = rng.Range(0, H);
        float rx = rng.Range(2.0f, 9.0f), ry = rng.Range(1.2f, 4.0f);
        cv.EllipseAA(cx, cy, rx, ry, rng.Range(0, PI_F), CColor(206, 180, 146), rng.Range(0.55f, 0.9f));
        if (i % 3 == 0) cv.EllipseAA(cx + 0.8f, cy + 0.8f, rx * 0.5f, ry * 0.6f, 0, CColor(150, 112, 76), 0.5f);
    }
    for (int i = 0; i < 45; ++i) {
        float cx = rng.Range(0, W), cy = rng.Range(0, H);
        cv.Circle(cx, cy, rng.Range(1.0f, 2.8f), CColor(126, 18, 22), 0.65f);
    }
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_REPEAT);
}

Texture2D GenNeutralPaintTex() {
    const int W = 512, H = 512;
    Canvas cv(W, H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float u = x / float(W), v = y / float(H);
            float n = FbmWrap(u * 10.0f, v * 10.0f, 10, 10, 3, 501u);
            float g = (0.95f + 0.06f * (n - 0.5f)) * 255.0f;
            cv.px[y * W + x] = CColor((int)g, (int)g, (int)g);
        }
    }
    Rng rng(511);
    for (int i = 0; i < 50; ++i) {
        float cx = rng.Range(0, W), cy = rng.Range(0, H);
        cv.EllipseAA(cx, cy, rng.Range(1.8f, 6.5f), rng.Range(1.0f, 2.8f), rng.Range(0, PI_F), CColor(168, 160, 148), rng.Range(0.35f, 0.65f));
    }
    for (int i = 0; i < 35; ++i) {
        float cx = rng.Range(0, W), cy = rng.Range(0, H);
        cv.Circle(cx, cy, rng.Range(0.9f, 2.0f), CColor(140, 134, 124), 0.45f);
    }
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_REPEAT);
}

Texture2D GenRindTex() {
    const int W = 512, H = 512;
    Canvas cv(W, H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float u = x / float(W), v = y / float(H);
            float m = FbmWrap(u * 14.0f, v * 14.0f, 14, 14, 3, 601u);
            float curd = VNoiseWrap(u * 140.0f, v * 140.0f, 140, 140, 607u);
            float g = 0.90f + 0.12f * m + 0.08f * (curd - 0.5f);
            cv.px[y * W + x] = CColor((int)Clampf(226 * g, 0, 255), (int)Clampf(164 * g, 0, 255), (int)Clampf(46 * g, 0, 255));
        }
    }
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_REPEAT);
}

Texture2D GenCheeseFaceTex() {
    const int W = 1024, H = 1024;
    Canvas cv(W, H);
    // Warm mottled Swiss cheddar base
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float u = x / float(W), v = y / float(H);
            float dx = x - W * 0.5f, dy = y - H * 0.5f;
            float rNorm = std::sqrt(dx * dx + dy * dy) / (W * 0.5f);
            float m = FbmWrap(u * 10.0f, v * 10.0f, 10, 10, 4, 701u);
            float curd = VNoiseWrap(u * 120.0f, v * 120.0f, 120, 120, 709u);
            float g = 0.90f + 0.13f * m + 0.06f * (curd - 0.5f);
            // Slightly deeper golden rim at outer edge of cheese face
            g *= 1.0f - 0.12f * SmoothStepf(0.80f, 1.0f, rNorm);
            cv.px[y * W + x] = CColor((int)Clampf(226 * g, 0, 255), (int)Clampf(162 * g, 0, 255), (int)Clampf(44 * g, 0, 255));
        }
    }
    Rng rng(719);
    std::vector<Vector3> holes; // x, y, r
    for (int tries = 0; tries < 2500 && (int)holes.size() < 78; ++tries) {
        float ang = rng.Range(0, TAU_F);
        float rr = std::sqrt(rng.NextF()) * 425.0f;
        float cx = 512.0f + std::cos(ang) * rr;
        float cy = 512.0f + std::sin(ang) * rr;
        float r = (rng.NextF() < 0.30f) ? rng.Range(28.0f, 44.0f) : rng.Range(10.0f, 27.0f);
        if (std::sqrt(Sqr(cx - 512) + Sqr(cy - 512)) < 152.0f + r) continue;
        bool ok = true;
        for (auto& h : holes) {
            float d = std::sqrt(Sqr(cx - h.x) + Sqr(cy - h.y));
            if (d < (r + h.z) * 0.78f + 4.0f) { ok = false; break; }
        }
        if (!ok) continue;
        holes.push_back({cx, cy, r});
        // Outer golden lip highlight (bottom-right) + shadow lip (top-left)
        cv.CircleAA(cx + 2.5f, cy + 3.0f, r * 1.04f, 2.5f, [](float, float, float t) {
            float b = 1.0f - 0.08f * t;
            return ColorScaleF(CColor(232, 172, 50), b);
        }, 0.75f);
        // Concave interior: darker towards top-left inner wall, glowing golden bottom-right wall
        cv.CircleAA(cx, cy, r, 2.0f, [](float dx, float dy, float rn) {
            float shade = Clampf(0.45f + 0.42f * (-dx - dy) / 120.0f + 0.45f * rn * rn, 0.22f, 1.0f);
            // Deep cavity center dark caramel brown, edge warm golden
            float core = SmoothStepf(0.0f, 1.0f, rn);
            Color inner = Color{ (unsigned char)Lerp(112, 188, core), (unsigned char)Lerp(62, 118, core), (unsigned char)Lerp(14, 28, core), 255 };
            return ColorScaleF(inner, shade);
        });
    }
    // Center round dark-brown badge stamp with golden mouse emblem (f_20)
    float cx = 512.0f, cy = 512.0f;
    cv.Circle(cx - 4, cy - 4, 128.0f, CColor(238, 182, 62), 0.6f);
    cv.Circle(cx + 3, cy + 4, 128.0f, CColor(172, 112, 26), 0.6f);
    cv.CircleAA(cx, cy, 118.0f, 2.5f, [](float, float, float t) {
        return ColorScaleF(CColor(82, 38, 20), 1.05f - 0.15f * (1.0f - t));
    });
    DrawBadgeMouse(cv, cx, cy + 2.0f, 118.0f, CColor(230, 176, 66), CColor(82, 38, 20));
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_CLAMP);
}

Texture2D GenCheeseBandTex() {
    const int W = 2048, H = 512;
    Canvas cv(W, H);
    for (int y = 0; y < H; ++y) {
        float v = y / float(H);
        float sheen = 0.88f + 0.22f * std::sin(Clampf((v - 0.05f) / 0.9f, 0.0f, 1.0f) * PI_F);
        for (int x = 0; x < W; ++x) {
            float grain = FbmWrap(x / float(W) * 32.0f, v * 4.0f, 32, 4, 2, 801u);
            float g = sheen * (0.96f + 0.06f * (grain - 0.5f));
            cv.px[y * W + x] = CColor((int)Clampf(92 * g, 0, 255), (int)Clampf(44 * g, 0, 255), (int)Clampf(26 * g, 0, 255));
        }
    }
    // 4 quadrants of 512px width: [ROLLY] [mouse outline] [ROLLY] [mouse outline]
    Color cream = CColor(242, 218, 156);
    for (int q = 0; q < 4; ++q) {
        float qx = q * 512.0f;
        if (q % 2 == 0) {
            // ROLLY centered in quadrant: width ~420, height ~132, stroke 15
            float gw = 68.0f, gh = 126.0f, gap = 15.0f;
            float totalW = 5 * gw + 4 * gap;
            float sx = qx + (512.0f - totalW) * 0.5f;
            float sy = (512.0f - gh) * 0.5f;
            const char* word = "ROLLY";
            for (int i = 0; i < 5; ++i) DrawGlyph(cv, word[i], sx + i * (gw + gap), sy, gw, gh, 14.5f, cream);
        } else {
            DrawOutlineMouse(cv, qx + 256.0f, 258.0f, 132.0f, CColor(238, 212, 146));
        }
    }
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_REPEAT);
}

void DrawMouseIconOnPanel(Canvas& cv, float cx, float cy, float scale) {
    Color red = CColor(198, 30, 38);
    Color cream = CColor(242, 234, 216);
    // Ears then head
    cv.Circle(cx - scale * 0.78f, cy - scale * 0.72f, scale * 0.52f, red);
    cv.Circle(cx + scale * 0.78f, cy - scale * 0.72f, scale * 0.52f, red);
    cv.Circle(cx, cy + scale * 0.16f, scale * 0.92f, red);
    // Inner ear cutouts
    cv.Circle(cx - scale * 0.76f, cy - scale * 0.70f, scale * 0.27f, cream);
    cv.Circle(cx + scale * 0.76f, cy - scale * 0.70f, scale * 0.27f, cream);
    // Face features: two eyes and oval snout
    cv.EllipseAA(cx - scale * 0.28f, cy - scale * 0.02f, scale * 0.095f, scale * 0.13f, 0, cream);
    cv.EllipseAA(cx + scale * 0.28f, cy - scale * 0.02f, scale * 0.095f, scale * 0.13f, 0, cream);
    cv.EllipseAA(cx, cy + scale * 0.42f, scale * 0.33f, scale * 0.24f, 0, cream);
    cv.Circle(cx, cy + scale * 0.33f, scale * 0.085f, red);
}

void DrawCheeseWedgeIconOnPanel(Canvas& cv, float cx, float cy, float scale) {
    // Classic triangular cheese wedge pointing left with curved back on right (like f_6 right block)
    // Wedge body
    std::vector<Vector2> body = {
        Vector2{ cx - scale * 1.05f, cy + scale * 0.58f },
        Vector2{ cx + scale * 0.88f, cy - scale * 0.62f },
        Vector2{ cx + scale * 1.06f, cy + scale * 0.58f }
    };
    // Curved back sampled arc on right side: replace hypotenuse-right edge with arc
    std::vector<Vector2> poly;
    poly.push_back(body[0]);
    poly.push_back(Vector2{ cx + scale * 0.74f, cy - scale * 0.62f });
    for (int i = 0; i <= 12; ++i) {
        float a = -PI_F * 0.5f + (i / 12.0f) * (PI_F * 0.5f);
        poly.push_back(Vector2{ cx + scale * 0.74f + std::cos(a) * scale * 0.36f, cy - scale * 0.22f + std::sin(a) * scale * 0.40f });
    }
    poly.push_back(Vector2{ cx + scale * 1.10f, cy + scale * 0.58f });

    // Soft drop shadow on panel
    Canvas shadowTmp(1, 1); (void)shadowTmp;
    std::vector<Vector2> sh;
    for (auto& p : poly) sh.push_back(Vector2{ p.x + scale * 0.05f, p.y + scale * 0.07f });
    cv.ConvexPolyAA(sh, CColor(198, 182, 152));

    cv.ConvexPolyAA(poly, CColor(228, 156, 34));
    // Top lighter facet: triangle from tip to top ridge line slightly inset
    std::vector<Vector2> topFacet = {
        Vector2{ cx - scale * 0.98f, cy + scale * 0.34f },
        Vector2{ cx + scale * 0.74f, cy - scale * 0.62f },
        Vector2{ cx + scale * 0.88f, cy + scale * 0.02f }
    };
    cv.ConvexPolyAA(topFacet, CColor(246, 192, 66));
    // Holes on front face & top facet
    cv.Circle(cx + scale * 0.25f, cy + scale * 0.28f, scale * 0.13f, CColor(186, 114, 22));
    cv.Circle(cx - scale * 0.30f, cy + scale * 0.40f, scale * 0.095f, CColor(192, 122, 26));
    cv.Circle(cx + scale * 0.70f, cy + scale * 0.38f, scale * 0.10f, CColor(182, 110, 20));
    cv.Circle(cx + scale * 0.32f, cy - scale * 0.04f, scale * 0.10f, CColor(204, 136, 28));
    cv.Circle(cx - scale * 0.04f, cy + scale * 0.18f, scale * 0.075f, CColor(206, 138, 30));
    // Little highlights inside holes (concave)
    cv.Circle(cx + scale * 0.28f, cy + scale * 0.25f, scale * 0.045f, CColor(216, 146, 38), 0.6f);
}

void DrawIconPanelBase(Canvas& cv, int ox, int oy, int size) {
    // Outer blue painted frame
    cv.RectAA((float)ox, (float)oy, (float)(ox + size), (float)(oy + size), CColor(38, 82, 128));
    // Subtle wood frame grain streaks on blue border
    Rng rng(ox + 911);
    for (int i = 0; i < 80; ++i) {
        int rx = ox + (int)rng.Range(0, size), ry = oy + (int)rng.Range(0, size);
        cv.CapsuleAA((float)rx, (float)ry, (float)(rx + rng.Range(10, 40)), (float)ry, 1.2f, CColor(52, 98, 146));
    }
    // Outer dark edge & inner light bevel
    cv.RectAA((float)ox, (float)oy, (float)(ox + size), (float)(oy + 7), CColor(28, 62, 102));
    cv.RectAA((float)ox, (float)(oy + size - 7), (float)(ox + size), (float)(oy + size), CColor(28, 62, 102));
    int m = 42;
    cv.RectAA((float)(ox + m - 7), (float)(oy + m - 7), (float)(ox + size - m + 7), (float)(oy + size - m + 7), CColor(98, 146, 190));
    // Cream inner panel with soft inner shadow along frame edge
    for (int y = oy + m; y < oy + size - m; ++y) {
        for (int x = ox + m; x < ox + size - m; ++x) {
            float d = std::min(std::min(x - (ox + m), (ox + size - m) - x), std::min(y - (oy + m), (oy + size - m) - y));
            float sh = 0.86f + 0.14f * Clampf(d / 14.0f, 0.0f, 1.0f);
            float n = 0.98f + 0.04f * (Hash2f(x, y, 55) - 0.5f);
            float g = sh * n;
            cv.px[y * cv.w + x] = CColor((int)Clampf(244 * g, 0, 255), (int)Clampf(235 * g, 0, 255), (int)Clampf(214 * g, 0, 255));
        }
    }
}

Texture2D GenIconAtlasTex() {
    const int W = 1024, H = 512;
    Canvas cv(W, H);
    DrawIconPanelBase(cv, 0, 0, 512);
    DrawIconPanelBase(cv, 512, 0, 512);
    DrawMouseIconOnPanel(cv, 256.0f, 268.0f, 120.0f);
    DrawCheeseWedgeIconOnPanel(cv, 512.0f + 256.0f, 260.0f, 112.0f);
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_CLAMP);
}

Texture2D GenRopeTex() {
    const int W = 128, H = 128;
    Canvas cv(W, H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float u = x / float(W), v = y / float(H);
            float strand = std::sin((u * 4.0f + v * 6.0f) * TAU_F) * 0.5f + 0.5f;
            float fine = VNoiseWrap(u * 24.0f, v * 24.0f, 24, 24, 901u);
            float g = 0.80f + 0.24f * strand + 0.10f * (fine - 0.5f);
            cv.px[y * W + x] = CColor((int)Clampf(186 * g, 0, 255), (int)Clampf(152 * g, 0, 255), (int)Clampf(104 * g, 0, 255));
        }
    }
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_REPEAT);
}

Texture2D GenScarfTex() {
    const int W = 128, H = 256;
    Canvas cv(W, H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float knit = std::sin(x * TAU_F / 6.0f + ((y % 8) < 4 ? 0.0f : 2.2f)) * 0.5f + 0.5f;
            float row = ((y / 4) % 2 == 0) ? 1.0f : 0.92f;
            float g = (0.88f + 0.16f * knit) * row;
            cv.px[y * W + x] = CColor((int)Clampf(206 * g, 0, 255), (int)Clampf(24 * g, 0, 255), (int)Clampf(34 * g, 0, 255));
        }
    }
    // Three cream-white stripes near tail end (tail V goes 0 root -> 1 tip; flip in UV mapping so stripes at high y)
    Color white = CColor(246, 240, 230);
    cv.RectAA(0, 156, W, 174, white);
    cv.RectAA(0, 192, W, 210, white);
    cv.RectAA(0, 228, W, 246, white);
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_CLAMP);
}

Texture2D GenGlowTex() {
    const int W = 128, H = 128;
    Canvas cv(W, H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float dx = (x - 63.5f) / 64.0f, dy = (y - 63.5f) / 64.0f;
            float r = std::sqrt(dx * dx + dy * dy);
            float a = std::pow(Clampf(1.0f - r, 0.0f, 1.0f), 2.4f);
            cv.px[y * W + x] = CColor(255, 244, 210, (int)(a * 255.0f));
        }
    }
    return MakeTextureFromPixels(cv.px, W, H, TEXTURE_WRAP_CLAMP);
}

Texture2D GenWhiteTex() {
    std::vector<Color> px(16, CColor(255, 255, 255));
    return MakeTextureFromPixels(px, 4, 4, TEXTURE_WRAP_REPEAT);
}

} // namespace

Texture2D MakeTextureFromPixels(const std::vector<Color>& px, int w, int h, int wrapMode) {
    Image img = {0};
    img.data = (void*)px.data();
    img.width = w;
    img.height = h;
    img.mipmaps = 1;
    img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    Texture2D tex = LoadTextureFromImage(img);
    GenTextureMipmaps(&tex);
    SetTextureFilter(tex, TEXTURE_FILTER_ANISOTROPIC_16X);
    SetTextureWrap(tex, wrapMode);
    return tex;
}

static Texture2D LoadBakedPng(const char* name, int wrapMode, int filterMode) {
    int cnt = 0;
    const BakedResEntry* list = GetBakedResources(cnt);
    for (int i = 0; i < cnt; ++i) {
        if (std::strcmp(list[i].name, name) == 0 && list[i].data != nullptr) {
            Image img = LoadImageFromMemory(".png", list[i].data, (int)list[i].size);
            if (img.data != nullptr) {
                Texture2D t = LoadTextureFromImage(img);
                UnloadImage(img);
                GenTextureMipmaps(&t);
                SetTextureFilter(t, filterMode);
                SetTextureWrap(t, wrapMode);
                return t;
            }
        }
    }
    return {0};
}

void TexLib::LoadAll() {
    white = GenWhiteTex();
    paintRed = GenRedPaintTex();
    paint = GenNeutralPaintTex();
    rope = GenRopeTex();
    scarf = GenScarfTex();
    glow = GenGlowTex();

    // Commercial baked albedo textures (fallback to procedural generators if missing)
    plank = LoadBakedPng("plank", TEXTURE_WRAP_REPEAT, TEXTURE_FILTER_ANISOTROPIC_16X);
    if (!plank.id) plank = GenPlankTex();
    darkWood = LoadBakedPng("dark_wood", TEXTURE_WRAP_REPEAT, TEXTURE_FILTER_ANISOTROPIC_16X);
    if (!darkWood.id) darkWood = GenDarkWoodTex();
    rind = LoadBakedPng("rind", TEXTURE_WRAP_REPEAT, TEXTURE_FILTER_ANISOTROPIC_16X);
    if (!rind.id) rind = GenRindTex();
    cheeseFace = LoadBakedPng("cheese_face", TEXTURE_WRAP_CLAMP, TEXTURE_FILTER_ANISOTROPIC_16X);
    if (!cheeseFace.id) cheeseFace = GenCheeseFaceTex();
    cheeseBand = LoadBakedPng("cheese_band", TEXTURE_WRAP_REPEAT, TEXTURE_FILTER_ANISOTROPIC_16X);
    if (!cheeseBand.id) cheeseBand = GenCheeseBandTex();
    iconAtlas = LoadBakedPng("icons", TEXTURE_WRAP_CLAMP, TEXTURE_FILTER_ANISOTROPIC_16X);
    if (!iconAtlas.id) iconAtlas = GenIconAtlasTex();
    fur = LoadBakedPng("fur", TEXTURE_WRAP_REPEAT, TEXTURE_FILTER_ANISOTROPIC_16X);
    if (!fur.id) fur = GenWhiteTex();

    // Matching tangent-space normal maps
    cheeseFaceN = LoadBakedPng("cheese_face_n", TEXTURE_WRAP_CLAMP, TEXTURE_FILTER_ANISOTROPIC_16X);
    cheeseBandN = LoadBakedPng("cheese_band_n", TEXTURE_WRAP_REPEAT, TEXTURE_FILTER_ANISOTROPIC_16X);
    plankN = LoadBakedPng("plank_n", TEXTURE_WRAP_REPEAT, TEXTURE_FILTER_ANISOTROPIC_16X);
    rindN = LoadBakedPng("rind_n", TEXTURE_WRAP_REPEAT, TEXTURE_FILTER_ANISOTROPIC_16X);
    iconN = LoadBakedPng("icons_n", TEXTURE_WRAP_CLAMP, TEXTURE_FILTER_ANISOTROPIC_16X);
    furN = LoadBakedPng("fur_n", TEXTURE_WRAP_REPEAT, TEXTURE_FILTER_ANISOTROPIC_16X);

    SetAnisoAndFilter();
}

void TexLib::SetAnisoAndFilter() {
    Texture2D arr[] = { plank, darkWood, paintRed, paint, rind, cheeseFace, cheeseBand, iconAtlas, rope, scarf,
                        fur, cheeseFaceN, cheeseBandN, plankN, rindN, iconN, furN };
    for (auto& t : arr) {
        if (t.id == 0) continue;
        SetTextureFilter(t, TEXTURE_FILTER_ANISOTROPIC_16X);
        rlTextureParameters(t.id, 0x84FE, 16); // GL_TEXTURE_MAX_ANISOTROPY_EXT
    }
}

void TexLib::UnloadAll() {
    Texture2D* arr[] = { &white, &plank, &darkWood, &paintRed, &paint, &rind, &cheeseFace, &cheeseBand,
                         &iconAtlas, &rope, &scarf, &glow, &fur, &cheeseFaceN, &cheeseBandN, &plankN,
                         &rindN, &iconN, &furN };
    for (auto* p : arr) {
        if (p->id > 0) UnloadTexture(*p);
        *p = Texture2D{0};
    }
}
