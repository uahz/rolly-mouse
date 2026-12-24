#include "ui.h"
#include "font_data.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace {
const Color C_WOOD_DARK = {58, 35, 22, 255};
const Color C_WOOD_MID = {108, 66, 38, 255};
const Color C_CARAMEL = {150, 88, 42, 255};
const Color C_CREAM = {251, 244, 230, 255};
const Color C_CREAM_DIM = {232, 220, 198, 255};
const Color C_GOLD = {244, 185, 40, 255};
const Color C_RED = {206, 36, 40, 255};
const Color C_GREEN = {84, 176, 92, 255};
const Color C_SKY = {88, 146, 204, 255};

std::string SaveFilePath() {
#ifdef _WIN32
    const char* app = std::getenv("APPDATA");
    std::string dir = std::string(app ? app : ".") + "\\RollyMouse";
    _mkdir(dir.c_str());
    return dir + "\\save.dat";
#else
    const char* home = std::getenv("HOME");
    std::string d1 = std::string(home ? home : ".") + "/.config";
    mkdir(d1.c_str(), 0755);
    std::string dir = d1 + "/rollymouse";
    mkdir(dir.c_str(), 0755);
    return dir + "/save.dat";
#endif
}

void DrawCircleOutlineSoft(Vector2 c, float r, Color col) {
    DrawCircleLinesV(c, r, col);
}

bool PointIn(Rectangle r, Vector2 p) {
    return p.x >= r.x && p.x <= r.x + r.width && p.y >= r.y && p.y <= r.y + r.height;
}

void DrawSoftPanel(Rectangle r, float roundness, Color bg, Color border, float borderW = 2.0f) {
    Rectangle sh = {r.x + 4, r.y + 8, r.width, r.height};
    DrawRectangleRounded(sh, roundness, 12, Color{(unsigned char)(0), (unsigned char)(0), (unsigned char)(0), (unsigned char)(55)});
    DrawRectangleRounded(r, roundness, 12, bg);
    if (border.a > 0) DrawRectangleRoundedLinesEx(r, roundness, 12, borderW, border);
}

Color LerpColorC(Color a, Color b, float t) {
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return Color{(unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t),
                 (unsigned char)(a.b + (b.b - a.b) * t), (unsigned char)(a.a + (b.a - a.a) * t)};
}

void DrawStarIcon(Vector2 c, float r, bool filled, Color fillC, Color edgeC, float lineW = 2.0f) {
    Vector2 pts[10];
    for (int i = 0; i < 10; ++i) {
        float a = -PI * 0.5f + i * (PI / 5.0f);
        float rr = (i % 2 == 0) ? r : (r * 0.46f);
        pts[i] = {c.x + std::cos(a) * rr, c.y + std::sin(a) * rr};
    }
    (void)filled;
    for (int i = 0; i < 10; ++i) {
        int j = (i + 1) % 10;
        DrawTriangle(c, pts[i], pts[j], fillC);
        DrawTriangle(c, pts[j], pts[i], fillC);
    }
    for (int i = 0; i < 10; ++i) DrawLineEx(pts[i], pts[(i + 1) % 10], lineW, edgeC);
}

void DrawLockIcon(Vector2 c, float s, Color col) {
    DrawRing({c.x, c.y - s * 0.20f}, s * 0.32f, s * 0.50f, 180.0f, 360.0f, 18, col);
    DrawRectangleRounded({c.x - s * 0.62f, c.y - s * 0.20f, s * 1.24f, s * 0.96f}, 0.24f, 8, col);
    DrawCircleV({c.x, c.y + s * 0.20f}, s * 0.13f, Color{(unsigned char)60, (unsigned char)42, (unsigned char)30, (unsigned char)220});
}
} // namespace

namespace {
struct LegacySavePrefix {
    float bestTime[4];
    int bestStars[4];
    int bestRings[4];
    bool assistStability;
    int shadowQuality;
    bool muted;
    float masterVol;
    int camStyle;
};

void SanitizeSave(SaveData& d) {
    d.campUnlocked |= 1u; // 1-1 always unlocked
    for (int i = 0; i < CAMPAIGN_TOTAL_SUBS; ++i) {
        int& cs = d.CampStarRef(i);
        float& cbt = d.CampBestTimeRef(i);
        int& cbc = d.CampBestCollectRef(i);
        if (cs < 0) cs = 0;
        if (cs > 3) cs = 3;
        if (cbt <= 0.0f || cbt > 1e6f) cbt = -1.0f; // legacy save tail reads as 0 -> normalize to -1
        if (cbc < 0 || cbc > 9999) cbc = 0;
    }
    for (int m = 0; m < 6; ++m) {
        float& bt = d.BestTimeRef(m);
        if (bt <= 0.0f || bt > 1e6f) bt = -1.0f;
        if (d.BestStarsRef(m) < 0) d.BestStarsRef(m) = 0;
        if (d.BestRingsRef(m) < 0) d.BestRingsRef(m) = 0;
    }
    if (d.masterVol < 0.0f || d.masterVol > 2.0f) d.masterVol = 0.65f;
    if (d.camStyle != 0 && d.camStyle != 1) d.camStyle = 0;
    if (d.graphicsQuality < 0 || d.graphicsQuality > 2) d.graphicsQuality = 2;
}
} // namespace

void SaveData::SaveToDisk() const {
    std::string p = SaveFilePath();
    FILE* f = fopen(p.c_str(), "wb");
    if (!f) return;
    unsigned int magic = 0x524F4C59u;
    unsigned int sz = (unsigned int)sizeof(SaveData);
    fwrite(&magic, sizeof(magic), 1, f);
    fwrite(&sz, sizeof(sz), 1, f);
    fwrite(this, sizeof(SaveData), 1, f);
    fclose(f);
}

SaveData SaveData::LoadFromDisk() {
    SaveData d;
    std::string p = SaveFilePath();
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return d;
    unsigned int magic = 0, sz = 0;
    if (fread(&magic, sizeof(magic), 1, f) == 1 && magic == 0x524F4C59u) {
        if (fread(&sz, sizeof(sz), 1, f) == 1) {
            if (sz >= 56 && sz <= (unsigned int)sizeof(SaveData) + 256) {
                unsigned char buf[sizeof(SaveData)];
                memset(buf, 0, sizeof(buf));
                size_t want = sz < sizeof(SaveData) ? sz : sizeof(SaveData);
                if (fread(buf, 1, want, f) == want) {
                    memcpy(&d, buf, want);
                }
            } else {
                // Legacy format without size header: 4 bytes just read belong to legacy struct prefix
                fseek(f, -4L, SEEK_CUR);
                size_t want = sizeof(LegacySavePrefix);
                if (want > sizeof(d)) want = sizeof(d);
                size_t gotBytes = fread(&d, 1, want, f);
                (void)gotBytes;
            }
        }
    }
    fclose(f);
    SanitizeSave(d);
    return d;
}

void UIManager::Init() {
    font = LoadFontFromMemory(".ttf", EMBEDDED_FONT_DATA, EMBEDDED_FONT_SIZE, 40,
                              const_cast<int*>(EMBEDDED_FONT_CODEPOINTS), EMBEDDED_FONT_CP_COUNT);
    ok = (font.texture.id != 0 && font.glyphs != nullptr);
    if (ok) SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
}

void UIManager::Unload() {
    if (ok) UnloadFont(font);
    font = Font{0};
    ok = false;
}

float UIManager::Measure(const char* s, float size, float spacing) const {
    if (!ok) return (float)strlen(s) * size * 0.5f;
    return MeasureTextEx(font, s, size, spacing).x;
}

void UIManager::Text(const char* s, Vector2 p, float size, Color c, bool shadow) const {
    if (!ok) return;
    if (shadow) DrawTextEx(font, s, {p.x + 2.0f, p.y + 2.5f}, size, 1.0f, Color{(unsigned char)(20), (unsigned char)(14), (unsigned char)(10), (unsigned char)((unsigned char)(c.a * 0.62f))});
    DrawTextEx(font, s, p, size, 1.0f, c);
}

void UIManager::TextCenter(const char* s, float cx, float y, float size, Color c, bool shadow) const {
    float w = Measure(s, size);
    Text(s, {cx - w * 0.5f, y}, size, c, shadow);
}

void UIManager::TextRight(const char* s, float rightX, float y, float size, Color c, bool shadow) const {
    float w = Measure(s, size);
    Text(s, {rightX - w, y}, size, c, shadow);
}

void UIManager::PushToast(const std::string& s, Color c) {
    toasts.push_back({s, c, 0.0f, 2.3f});
    if (toasts.size() > 5) toasts.erase(toasts.begin());
}

void UIManager::UpdateAndDrawToasts(float dt, int W, int H) {
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;
    for (size_t i = 0; i < toasts.size();) {
        toasts[i].t += dt;
        if (toasts[i].t >= toasts[i].life) toasts.erase(toasts.begin() + i);
        else ++i;
    }
    float y = H * 0.20f;
    for (size_t i = 0; i < toasts.size(); ++i) {
        auto& t = toasts[i];
        float aIn = SmoothStepf(0.0f, 0.18f, t.t);
        float aOut = 1.0f - SmoothStepf(t.life - 0.45f, t.life, t.t);
        float a = aIn * aOut;
        float fs = 26.0f * sc;
        float w = Measure(t.text.c_str(), fs) + 48.0f * sc;
        float cx = W * 0.5f;
        Rectangle r = {cx - w * 0.5f, y + i * 50.0f * sc, w, 40.0f * sc};
        DrawRectangleRounded(r, 0.5f, 10, Color{(unsigned char)(42), (unsigned char)(28), (unsigned char)(18), (unsigned char)((unsigned char)(155 * a))});
        Color cc = t.color; cc.a = (unsigned char)(255 * a);
        TextCenter(t.text.c_str(), cx, r.y + 6.0f * sc, fs, cc, true);
    }
}

void UIManager::DrawBottomKeycaps(const Player& p, const PlayerInput& in, float dt, int W, int H) {
    float sc = (float)H / 1080.0f;
    if (sc < 0.5f) sc = 0.5f;

    bool wD = in.w;
    bool sD = in.s || p.animBrake > 0.05f;
    bool adD = in.a || in.d;
    bool spD = in.spaceHeld || p.charging;
    bool camD = IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT);
    bool anyHeld = wD || sD || adD || spD || camD;

    bool act[5] = {wD, sD, adD, spD, camD};
    for (int i = 0; i < 5; ++i) {
        float target = act[i] ? 1.0f : (anyHeld ? 0.075f : 0.88f);
        groupAlpha[i] = ExpDampf(groupAlpha[i], target, 13.0f, dt);
    }

    const char* keys[5] = {"W", "S", "A D", "Space", "< >"};
    const char* labels[5] = {"go", "brake", "steer", "hold, let go to hop", "camera"};
    float fsKey = 18.0f * sc;
    float fsLbl = 20.0f * sc;
    float keyH = 28.0f * sc;
    float minCapW = 33.0f * sc;
    float capW[5], lblW[5], totW[5];
    for (int i = 0; i < 5; ++i) {
        capW[i] = std::max(minCapW, Measure(keys[i], fsKey) + 18.0f * sc);
        lblW[i] = Measure(labels[i], fsLbl);
        totW[i] = capW[i] + 12.0f * sc + lblW[i];
    }

    // Visibility weights drive smooth reflow toward center (exactly like f_25 showing only S centered)
    float visW[5], sumTotal = 0.0f;
    for (int i = 0; i < 5; ++i) {
        float a = groupAlpha[i];
        visW[i] = SmoothStepf(0.12f, 0.72f, a);
    }
    float groupGap = 26.0f * sc;
    float used = 0.0f, usedW = 0.0f;
    for (int i = 0; i < 5; ++i) {
        if (visW[i] > 0.002f) {
            used += totW[i] * visW[i];
            if (usedW > 0.0f) usedW += groupGap * visW[i];
            usedW += 0.0f;
        }
    }
    (void)sumTotal; (void)used;

    // Sequential layout of visible-weight groups, then centered
    float rawX[5] = {0, 0, 0, 0, 0};
    float cursor = 0.0f;
    bool firstVis = true;
    for (int i = 0; i < 5; ++i) {
        if (visW[i] <= 0.002f) { rawX[i] = cursor; continue; }
        if (!firstVis) cursor += groupGap * visW[i];
        firstVis = false;
        rawX[i] = cursor;
        cursor += totW[i];
    }
    float rowSpan = cursor;
    float startX = (float)W * 0.5f - rowSpan * 0.5f;

    float yMid = H * 0.943f;
    for (int i = 0; i < 5; ++i) {
        float tx = startX + rawX[i];
        if (!groupInit) groupX[i] = tx;
        else groupX[i] = ExpDampf(groupX[i], tx, 18.0f, dt);

        float a = groupAlpha[i];
        if (a < 0.02f) continue;
        Color capCol = {250, 247, 239, (unsigned char)(255 * a)};
        Color lipCol = {182, 172, 154, (unsigned char)(230 * a)};
        Color txtDark = {44, 39, 34, (unsigned char)(255 * a)};

        float kx = groupX[i];
        float ky = yMid - keyH * 0.5f;
        // subtle keycap bottom lip
        DrawRectangleRounded({kx, ky + 2.0f * sc, capW[i], keyH}, 0.26f, 8, lipCol);
        DrawRectangleRounded({kx, ky, capW[i], keyH}, 0.26f, 8, capCol);
        TextCenter(keys[i], kx + capW[i] * 0.5f, ky + (keyH - fsKey) * 0.5f - 1.0f * sc, fsKey, txtDark, false);

        float lx = kx + capW[i] + 12.0f * sc;
        Color lblCol = {255, 250, 240, (unsigned char)(255 * a)};
        Text(labels[i], {lx, yMid - fsLbl * 0.5f - 2.0f * sc}, fsLbl, lblCol, true);
    }
    groupInit = true;

    // Mouse on foot helper (small unobtrusive pill above keycaps)
    if (p.state == Player::FOOT) {
        const char* tip = "脱轮了！靠近奶酪轮自动爬回 · 或按 E 爬回 · R 回检查点";
        float fs = 20.0f * sc;
        float tw = Measure(tip, fs) + 36.0f * sc;
        Rectangle r = {W * 0.5f - tw * 0.5f, yMid - 64.0f * sc, tw, 38.0f * sc};
        DrawRectangleRounded(r, 0.5f, 10, Color{(unsigned char)(35), (unsigned char)(24), (unsigned char)(16), (unsigned char)(150)});
        TextCenter(tip, W * 0.5f, r.y + 6.0f * sc, fs, Color{(unsigned char)(255), (unsigned char)(240), (unsigned char)(210), (unsigned char)(255)}, false);
    }
}

void UIManager::DrawChargePie(const Camera3D& cam, const Player& p, int W, int H, float dt, bool forceShow, float forcePower) {
    float target = (p.charging || forceShow) ? 1.0f : 0.0f;
    discAlpha = ExpDampf(discAlpha, target, target > 0.5f ? 32.0f : 40.0f, dt);
    if (discAlpha < 0.01f) return;

    float sc = (float)H / 1080.0f;
    if (sc < 0.5f) sc = 0.5f;

    Vector3 mc;
    if (p.state == Player::FOOT) mc = {p.footPos.x, p.footPos.y + 0.45f, p.footPos.z};
    else mc = {p.renderMouseAnchor.x, p.renderMouseAnchor.y + 0.30f, p.renderMouseAnchor.z};

    Vector2 sp = GetWorldToScreen(mc, cam);
    Vector2 cPos = {sp.x + 122.0f * sc, sp.y - 6.0f * sc};
    if (cPos.x < 60.0f * sc) cPos.x = 60.0f * sc;
    if (cPos.x > W - 60.0f * sc) cPos.x = W - 60.0f * sc;
    if (cPos.y < 60.0f * sc) cPos.y = 60.0f * sc;
    if (cPos.y > H - 120.0f * sc) cPos.y = H - 120.0f * sc;

    float power = (forcePower >= 0.0f) ? forcePower : p.ChargePower01();
    power = Clampf(power, 0.0f, 1.0f);
    float sweep = std::max(6.0f, power * 360.0f);

    float rBg = 43.0f * sc;
    float rSec = 34.0f * sc;

    // Semi-transparent dark neutral disc (blends gray over white bar, brown over red bar — matches original!)
    DrawCircleV(cPos, rBg, Color{(unsigned char)(48), (unsigned char)(44), (unsigned char)(42), (unsigned char)((unsigned char)(138 * discAlpha))});
    // Golden-yellow cheese sector sweeping clockwise from 12 o'clock
    DrawCircleSector(cPos, rSec, -90.0f, -90.0f + sweep, 48, Color{(unsigned char)(247), (unsigned char)(206), (unsigned char)(82), (unsigned char)((unsigned char)(255 * discAlpha))});
    // Crust ring along curved edge of wedge
    DrawRing(cPos, rSec - 4.2f * sc, rSec, -90.0f, -90.0f + sweep, 48, Color{(unsigned char)(220), (unsigned char)(152), (unsigned char)(44), (unsigned char)((unsigned char)(240 * discAlpha))});

    // Cheese hole dots appear as sector grows past their angle (1 dot narrow -> 3 dots wide, like original!)
    struct Hole { float deg, rho, r; };
    Hole hs[3] = {{-54.0f, 0.48f, 0.135f}, {14.0f, 0.62f, 0.115f}, {96.0f, 0.50f, 0.125f}};
    for (auto& h : hs) {
        bool inside = (sweep >= 359.5f) || (h.deg >= -90.0f && h.deg <= -90.0f + sweep);
        if (!inside) continue;
        float rad = h.deg * DEG2RAD;
        Vector2 hp = {cPos.x + std::cos(rad) * rSec * h.rho, cPos.y + std::sin(rad) * rSec * h.rho};
        DrawCircleV(hp, rSec * h.r, Color{(unsigned char)(198), (unsigned char)(140), (unsigned char)(54), (unsigned char)((unsigned char)(215 * discAlpha))});
    }
}

void UIManager::DrawModeHud(const Player& p, const Level& lv, float runTime, int W, int H) {
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;

    // Top-left translucent dark pill: mode name, timer, collectibles & progress to finish
    Rectangle r = {22.0f * sc, 20.0f * sc, 330.0f * sc, 104.0f * sc};
    DrawRectangleRounded(r, 0.18f, 10, Color{(unsigned char)(30), (unsigned char)(22), (unsigned char)(16), (unsigned char)(132)});
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%s", ModeTitle(lv.mode));
    Text(buf, {r.x + 18.0f * sc, r.y + 10.0f * sc}, 21.0f * sc, C_CREAM, false);

    int mins = (int)(runTime / 60.0f);
    float secs = runTime - mins * 60.0f;
    std::snprintf(buf, sizeof(buf), "%02d:%05.2f", mins, secs);
    Text(buf, {r.x + 18.0f * sc, r.y + 40.0f * sc}, 28.0f * sc, C_GOLD, false);

    std::snprintf(buf, sizeof(buf), "奶酪星 %d   星环 %d", p.starsCollected, p.ringsPassed);
    Text(buf, {r.x + 158.0f * sc, r.y + 48.0f * sc}, 17.0f * sc, C_CREAM_DIM, false);

    // Progress bar from start z (~2) to finish z
    float span = std::max(1.0f, lv.startPos.z - lv.finishZ);
    float prog = Clampf((lv.startPos.z - p.pos.z) / span, 0.0f, 1.0f);
    float bx = r.x + 18.0f * sc, by = r.y + 86.0f * sc, bw = r.width - 36.0f * sc;
    DrawRectangleRounded({bx, by, bw, 7.0f * sc}, 0.5f, 6, Color{(unsigned char)(255), (unsigned char)(255), (unsigned char)(255), (unsigned char)(55)});
    if (prog > 0.01f) DrawRectangleRounded({bx, by, bw * prog, 7.0f * sc}, 0.5f, 6, C_GOLD);

    // Ability pills (air dash indicator) on top-right
    Rectangle ar = {(float)W - 250.0f * sc, 20.0f * sc, 228.0f * sc, 64.0f * sc};
    DrawRectangleRounded(ar, 0.24f, 10, Color{(unsigned char)(30), (unsigned char)(22), (unsigned char)(16), (unsigned char)(118)});
    bool canAir = p.airDashAvailable || p.onGround;
    Color ac = canAir ? Color{(unsigned char)(120), (unsigned char)(226), (unsigned char)(255), (unsigned char)(255)} : Color{(unsigned char)(150), (unsigned char)(145), (unsigned char)(140), (unsigned char)(255)};
    TextCenter(p.airDashAvailable || p.onGround ? "Shift 冲刺 可用" : "Shift 冲刺 已用(穿环/吃星刷新)", ar.x + ar.width * 0.5f, ar.y + 8.0f * sc, 17.0f * sc, ac, false);
    std::snprintf(buf, sizeof(buf), "检查点 %d/%d", p.lastCheckpointIdx, std::max(0, (int)lv.checkpoints.size() - 1));
    TextCenter(buf, ar.x + ar.width * 0.5f, ar.y + 33.0f * sc, 15.0f * sc, C_CREAM_DIM, false);

    // Controls mini line above keycaps
    TextCenter("W 前进  S 刹车  A D 转向  鼠标转视角(中键切鼠标)  空格蓄力跳/空中按住滑翔  Shift 冲刺  E 爬回轮  R 检查点", W * 0.5f, H * 0.895f, 15.5f * sc, Color{(unsigned char)(255), (unsigned char)(246), (unsigned char)(228), (unsigned char)(190)}, true);
}

void UIManager::DrawPausedDim(int W, int H, float alpha) {
    DrawRectangle(0, 0, W, H, Color{(unsigned char)(18), (unsigned char)(12), (unsigned char)(8), (unsigned char)((unsigned char)(150 * alpha))});
}

MenuResult UIManager::DrawMainMenu(float t, const SaveData& save, int selMode, bool kbActive, int W, int H) {
    MenuResult res;
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;
    Vector2 mp = GetMousePosition();
    bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);

    // Left soft gradient shade so cards read clearly over live 3D background, keeping right side clean
    int shadeW = (int)(W * 0.62f);
    for (int i = 0; i < 24; ++i) {
        float u0 = (float)i / 24.0f;
        int x0 = (int)((long long)i * shadeW / 24);
        int x1 = (int)((long long)(i + 1) * shadeW / 24);
        int a = (int)(126.0f * (1.0f - u0) * (1.0f - u0));
        DrawRectangle(x0, 0, (x1 - x0) + 1, H, Color{(unsigned char)(20), (unsigned char)(13), (unsigned char)(8), (unsigned char)(a)});
    }

    float leftX = W * 0.045f;
    float ty = H * 0.032f;
    Rectangle badge = {leftX, ty, 320.0f * sc, 26.0f * sc};
    DrawRectangleRounded(badge, 0.5f, 10, Color{(unsigned char)(206), (unsigned char)(36), (unsigned char)(40), (unsigned char)(230)});
    TextCenter("原生电脑版 · C++ 引擎 · v3.2 大版本", badge.x + badge.width * 0.5f, badge.y + 4.5f * sc, 14.5f * sc, C_CREAM, false);

    Text("奶酪轮上的小鼠", {leftX, ty + 29.0f * sc}, 44.0f * sc, C_CREAM, true);
    Text("ROLLY MOUSE  ·  8 章 32 关 + 6 大独立玩法", {leftX + 2.0f * sc, ty + 79.0f * sc}, 14.5f * sc, C_GOLD, true);

    // 7 mode cards: index 0 = World Campaign (8 worlds x 4 sub-levels = 32), 1..6 = standalone modes 0..5
    float cardX = leftX;
    float cardW = 592.0f * sc;
    float cardH = 84.0f * sc;
    float cardGap = 7.0f * sc;
    float cy0 = ty + 104.0f * sc;
    selMode = std::max(0, std::min(6, selMode));

    for (int m = 0; m < 7; ++m) {
        int orig = m - 1; // -1 for campaign, 0..5 for standalone modes
        float y = cy0 + m * (cardH + cardGap);
        Rectangle r = {cardX, y, cardW, cardH};
        bool hov = PointIn(r, mp);
        bool sel = (selMode == m);
        float lift = (hov || sel) ? -2.0f * sc : 0.0f;
        r.y += lift;

        Color bg = (sel || hov) ? Color{(unsigned char)(251), (unsigned char)(244), (unsigned char)(230), (unsigned char)(247)} : Color{(unsigned char)(40), (unsigned char)(27), (unsigned char)(18), (unsigned char)(214)};
        Color border = sel ? C_GOLD : (hov ? Color{(unsigned char)(255), (unsigned char)(220), (unsigned char)(120), (unsigned char)(230)} : Color{(unsigned char)(255), (unsigned char)(235), (unsigned char)(200), (unsigned char)(70)});
        DrawSoftPanel(r, 0.16f, bg, border, sel ? 3.0f * sc : 1.8f * sc);

        float ex = r.x + 30.0f * sc, ey = r.y + cardH * 0.5f;
        Color emblemBg = (m == 0) ? C_RED : (orig == 0 ? C_RED : (orig == 1 ? C_SKY : (orig == 2 ? C_GOLD : (orig == 3 ? Color{(unsigned char)(230), (unsigned char)(108), (unsigned char)(48), (unsigned char)(255)} : (orig == 4 ? Color{(unsigned char)(44), (unsigned char)(176), (unsigned char)(156), (unsigned char)(255)} : Color{(unsigned char)(152), (unsigned char)(64), (unsigned char)(210), (unsigned char)(255)})))));
        DrawCircleV({ex, ey}, 20.0f * sc, emblemBg);
        if (m == 0) {
            DrawStarIcon({ex, ey}, 13.5f * sc, true, C_GOLD, C_CREAM, 1.5f * sc);
        } else if (orig == 0) {
            DrawCircleV({ex, ey}, 13.5f * sc, C_GOLD);
            DrawCircleV({ex, ey}, 9.0f * sc, C_CARAMEL);
            DrawCircleV({ex + 4.5f * sc, ey - 3.0f * sc}, 2.4f * sc, C_CREAM);
        } else if (orig == 1) {
            DrawStarIcon({ex, ey}, 12.5f * sc, true, C_GOLD, C_WOOD_DARK, 1.3f * sc);
        } else if (orig == 2) {
            DrawRing({ex, ey}, 8.0f * sc, 13.5f * sc, 0, 360, 28, C_CREAM);
        } else if (orig == 3) {
            DrawCircleV({ex, ey + 2.5f * sc}, 10.0f * sc, C_CREAM);
            DrawCircleV({ex, ey + 5.0f * sc}, 8.8f * sc, emblemBg);
        } else if (orig == 4) {
            // Clock emblem for Time Attack
            DrawCircleV({ex, ey}, 13.0f * sc, C_CREAM);
            DrawCircleV({ex, ey}, 10.8f * sc, emblemBg);
            DrawLineEx({ex, ey}, {ex, ey - 7.5f * sc}, 2.4f * sc, C_CREAM);
            DrawLineEx({ex, ey}, {ex + 5.5f * sc, ey + 2.0f * sc}, 2.4f * sc, C_CREAM);
        } else {
            // Giant chasing cheese wheel emblem
            DrawCircleV({ex, ey}, 14.0f * sc, C_GOLD);
            DrawCircleV({ex, ey}, 11.5f * sc, C_CARAMEL);
            DrawCircleV({ex - 3.0f * sc, ey - 3.0f * sc}, 2.6f * sc, C_GOLD);
            DrawCircleV({ex + 4.0f * sc, ey + 3.0f * sc}, 2.2f * sc, C_GOLD);
            DrawCircleV({ex + 3.0f * sc, ey - 4.5f * sc}, 1.8f * sc, C_GOLD);
        }

        Color titleC = (sel || hov) ? C_WOOD_DARK : C_CREAM;
        Color subC = (sel || hov) ? C_CARAMEL : C_GOLD;
        Color descC = (sel || hov) ? Color{(unsigned char)(86), (unsigned char)(66), (unsigned char)(50), (unsigned char)(255)} : C_CREAM_DIM;
        float tx = ex + 27.0f * sc;

        if (m == 0) {
            Text("世界闯关模式", {tx, r.y + 6.0f * sc}, 19.5f * sc, titleC, false);
            Rectangle tag = {tx + 126.0f * sc, r.y + 8.0f * sc, 44.0f * sc, 20.0f * sc};
            DrawRectangleRounded(tag, 0.4f, 8, C_RED);
            TextCenter("32关", tag.x + tag.width * 0.5f, tag.y + 2.0f * sc, 12.5f * sc, C_CREAM, false);
            Text("8 大关卡 × 4 小关卡  |  共 32 个独立小关卡 · 96 星", {tx, r.y + 29.0f * sc}, 13.0f * sc, subC, false);
            Text("冰面 · 崩塌平台 · 加速带 · 护盾 · 滑翔翼 + 经典机关全面提速", {tx, r.y + 47.0f * sc}, 12.2f * sc, descC, false);
            Text("逐关解锁自动存档 · 三星挑战 · 支持鼠标转视角", {tx, r.y + 63.0f * sc}, 12.0f * sc, descC, false);
            char sb[64];
            std::snprintf(sb, sizeof(sb), "星数 %d/96", save.TotalCampStars());
            TextRight(sb, r.x + r.width - 14.0f * sc, r.y + 9.0f * sc, 14.0f * sc, (sel || hov) ? C_RED : C_GOLD, false);
            if (hov && click) { res.action = 5; res.modeArg = 0; }
        } else {
            Text(ModeTitle(orig), {tx, r.y + 6.0f * sc}, 19.5f * sc, titleC, false);
            Text(ModeSubtitle(orig), {tx, r.y + 29.0f * sc}, 13.0f * sc, subC, false);
            Text(ModeDesc1(orig), {tx, r.y + 47.0f * sc}, 12.2f * sc, descC, false);
            Text(ModeDesc2(orig), {tx, r.y + 63.0f * sc}, 12.0f * sc, descC, false);
            if (save.BestTimeRef(orig) > 0.0f) {
                char bt[64];
                std::snprintf(bt, sizeof(bt), "最佳 %.2fs", save.BestTimeRef(orig));
                TextRight(bt, r.x + r.width - 14.0f * sc, r.y + 9.0f * sc, 13.5f * sc, (sel || hov) ? C_RED : C_GOLD, false);
            }
            if (hov && click) { res.action = 1; res.modeArg = orig; }
        }
    }

    // Bottom action bar under 7 cards
    float btnY = cy0 + 7.0f * (cardH + cardGap) + 8.0f * sc;
    Rectangle startR = {leftX, btnY, 280.0f * sc, 52.0f * sc};
    bool shov = PointIn(startR, mp);
    DrawSoftPanel(startR, 0.28f, shov ? Color{(unsigned char)(232), (unsigned char)(52), (unsigned char)(54), (unsigned char)(255)} : C_RED, C_GOLD, 2.5f * sc);
    TextCenter(selMode == 0 ? "进入闯关选关 [Enter]" : "开始游戏  [Enter]", startR.x + startR.width * 0.5f, startR.y + 13.0f * sc, 22.0f * sc, C_CREAM, false);
    if (shov && click) { res.action = (selMode == 0) ? 5 : 1; res.modeArg = (selMode == 0) ? 0 : (selMode - 1); }

    // Quick toggles beside start button (compact 2x2 block)
    Rectangle aR = {leftX + 294.0f * sc, btnY, 118.0f * sc, 24.0f * sc};
    Rectangle sR = {leftX + 420.0f * sc, btnY, 104.0f * sc, 24.0f * sc};
    DrawRectangleRounded(aR, 0.3f, 8, save.assistStability ? Color{(unsigned char)(42), (unsigned char)(126), (unsigned char)(62), (unsigned char)(245)} : Color{(unsigned char)(78), (unsigned char)(66), (unsigned char)(56), (unsigned char)(245)});
    TextCenter(save.assistStability ? "防摔辅助 开" : "防摔辅助 关", aR.x + aR.width * 0.5f, aR.y + 3.5f * sc, 14.0f * sc, C_CREAM, false);
    DrawRectangleRounded(sR, 0.3f, 8, save.shadowQuality > 0 ? Color{(unsigned char)(36), (unsigned char)(98), (unsigned char)(170), (unsigned char)(245)} : Color{(unsigned char)(78), (unsigned char)(66), (unsigned char)(56), (unsigned char)(245)});
    TextCenter(save.shadowQuality > 0 ? "软阴影 高" : "软阴影 关", sR.x + sR.width * 0.5f, sR.y + 3.5f * sc, 14.0f * sc, C_CREAM, false);

    Rectangle qR = {leftX + 294.0f * sc, btnY + 28.0f * sc, 230.0f * sc, 24.0f * sc};
    bool qhov = PointIn(qR, mp);
    DrawRectangleRounded(qR, 0.3f, 8, qhov ? Color{(unsigned char)(150), (unsigned char)(44), (unsigned char)(44), (unsigned char)(245)} : Color{(unsigned char)(52), (unsigned char)(38), (unsigned char)(28), (unsigned char)(240)});
    TextCenter("退出游戏", qR.x + qR.width * 0.5f, qR.y + 4.0f * sc, 13.5f * sc, C_CREAM, false);

    if (PointIn(aR, mp) && click) { res.action = 10; res.modeArg = 0; }
    if (PointIn(sR, mp) && click) { res.action = 11; res.modeArg = 0; }
    if (PointIn(qR, mp) && click) { res.action = 4; res.modeArg = 0; }

    // Bottom-left controls footer (mention mouse look + MMB mouse mode switch + ESC pause)
    Text("鼠标转动视角（按鼠标中键切换视角/光标模式） · W 前进 · S 纯刹车 · A/D 转向 · 空格蓄力跳 · Shift 冲刺 · ESC 暂停",
         {leftX, (float)H - 34.0f * sc}, 14.5f * sc, Color{(unsigned char)(255), (unsigned char)(244), (unsigned char)(225), (unsigned char)(220)}, true);

    (void)t; (void)kbActive;
    return res;
}

PauseResult UIManager::DrawPauseMenu(const SaveData& save, bool kbActive, int kbSel, int W, int H, bool campaign) {
    PauseResult res;
    DrawPausedDim(W, H, 1.0f);
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;

    Rectangle card = {W * 0.5f - 260.0f * sc, H * 0.5f - 285.0f * sc, 520.0f * sc, 570.0f * sc};
    DrawSoftPanel(card, 0.08f, C_CREAM, C_CARAMEL, 3.0f * sc);
    TextCenter("已暂停", W * 0.5f, card.y + 28.0f * sc, 40.0f * sc, C_WOOD_DARK, false);
    TextCenter("ESC 或 P 继续游戏 · 鼠标中键切换视角/光标", W * 0.5f, card.y + 82.0f * sc, 16.5f * sc, C_CARAMEL, false);

    const char* labels[7] = {
        "继续游戏",
        "重新开始本关",
        save.assistStability ? "防摔辅助：开启（撞击不易脱轮）" : "防摔辅助：关闭（硬核原版手感）",
        save.shadowQuality > 0 ? "软阴影质量：高 (2048 PCF)" : "软阴影质量：关闭（更省性能）",
        save.muted ? "音效：静音中 (M)" : "音效：开启 (M)",
        campaign ? "返回选关界面" : "返回主菜单",
        "退出游戏"
    };
    int codes[7] = {1, 2, 4, 5, 6, 3, 7};
    Vector2 mp = GetMousePosition();
    bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);

    for (int i = 0; i < 7; ++i) {
        Rectangle r = {card.x + 42.0f * sc, card.y + (120.0f + i * 62.0f) * sc, card.width - 84.0f * sc, 50.0f * sc};
        bool hov = PointIn(r, mp);
        bool sel = (kbActive && kbSel == i) || hov;
        DrawRectangleRounded(r, 0.25f, 10, sel ? C_RED : Color{(unsigned char)(232), (unsigned char)(220), (unsigned char)(198), (unsigned char)(255)});
        TextCenter(labels[i], r.x + r.width * 0.5f, r.y + 11.0f * sc, 20.0f * sc, sel ? C_CREAM : C_WOOD_DARK, false);
        if (hov && click) res.action = codes[i];
    }
    (void)kbSel;
    return res;
}

PauseResult UIManager::DrawWinScreen(const Player& p, float runTime, int mode, const SaveData& save, bool newRecord, int kbSel, int W, int H) {
    PauseResult res;
    DrawPausedDim(W, H, 0.82f);
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;

    Rectangle card = {W * 0.5f - 320.0f * sc, H * 0.5f - 300.0f * sc, 640.0f * sc, 600.0f * sc};
    DrawSoftPanel(card, 0.07f, C_CREAM, C_GOLD, 4.0f * sc);

    TextCenter("冲线成功！", W * 0.5f, card.y + 26.0f * sc, 46.0f * sc, C_RED, false);
    TextCenter(ModeTitle(mode), W * 0.5f, card.y + 90.0f * sc, 22.0f * sc, C_WOOD_MID, false);

    if (newRecord) {
        Rectangle nb = {W * 0.5f - 90.0f * sc, card.y + 126.0f * sc, 180.0f * sc, 32.0f * sc};
        DrawRectangleRounded(nb, 0.5f, 10, C_GOLD);
        TextCenter("★ 新纪录 ★", W * 0.5f, nb.y + 5.0f * sc, 19.0f * sc, C_WOOD_DARK, false);
    }

    char buf[96];
    std::snprintf(buf, sizeof(buf), "%.2f 秒", runTime);
    TextCenter("通关用时", W * 0.5f, card.y + 172.0f * sc, 19.0f * sc, C_CARAMEL, false);
    TextCenter(buf, W * 0.5f, card.y + 198.0f * sc, 54.0f * sc, C_WOOD_DARK, false);

    if (save.BestTimeRef(mode) > 0.0f) {
        std::snprintf(buf, sizeof(buf), "本地最佳：%.2f 秒", save.BestTimeRef(mode));
        TextCenter(buf, W * 0.5f, card.y + 268.0f * sc, 19.0f * sc, C_CARAMEL, false);
    }

    std::snprintf(buf, sizeof(buf), "奶酪星  %d      穿星环  %d", p.starsCollected, p.ringsPassed);
    TextCenter(buf, W * 0.5f, card.y + 310.0f * sc, 22.0f * sc, C_WOOD_DARK, false);
    std::snprintf(buf, sizeof(buf), "起跳 %d 次     摔倒 %d 次     冲刺 %d 次", p.jumps, p.falls, p.dashesUsed);
    TextCenter(buf, W * 0.5f, card.y + 346.0f * sc, 18.0f * sc, Color{(unsigned char)(110), (unsigned char)(88), (unsigned char)(68), (unsigned char)(255)}, false);

    Vector2 mp = GetMousePosition();
    bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    for (int i = 0; i < 3; ++i) {
        Rectangle r = {card.x + 70.0f * sc, card.y + (402.0f + i * 62.0f) * sc, card.width - 140.0f * sc, 50.0f * sc};
        bool hov = PointIn(r, mp);
        bool sel = (kbSel == i) || hov;
        const char* lbl = (i == 0) ? "再来一局 [Enter]" : (i == 1 ? "切换到下一个玩法" : "返回主菜单");
        DrawRectangleRounded(r, 0.25f, 10, sel ? C_RED : Color{(unsigned char)(232), (unsigned char)(220), (unsigned char)(198), (unsigned char)(255)});
        TextCenter(lbl, r.x + r.width * 0.5f, r.y + 11.0f * sc, 21.0f * sc, sel ? C_CREAM : C_WOOD_DARK, false);
        if (hov && click) res.action = (i == 0) ? 1 : (i == 1 ? 2 : 3);
    }
    (void)p;
    return res;
}

MenuResult UIManager::DrawCampaignSelect(const SaveData& save, int world, int sub, float t, int W, int H) {
    MenuResult res;
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;
    Vector2 mp = GetMousePosition();
    bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    world = std::max(0, std::min(CAMPAIGN_WORLD_COUNT - 1, world));
    sub = std::max(0, std::min(CAMPAIGN_SUBS_PER_WORLD - 1, sub));

    DrawRectangle(0, 0, W, H, Color{(unsigned char)(14), (unsigned char)(10), (unsigned char)(8), (unsigned char)(154)});
    int shadeH = (int)(H * 0.22f);
    for (int i = 0; i < 16; ++i) {
        int y0 = (int)((long long)i * shadeH / 16);
        int y1 = (int)((long long)(i + 1) * shadeH / 16);
        DrawRectangle(0, y0, W, (y1 - y0) + 1, Color{(unsigned char)(14), (unsigned char)(10), (unsigned char)(8), (unsigned char)(60 + (16 - i) * 4)});
    }

    float marginX = W * 0.04f;
    float gap = 14.0f * sc;
    float contentW = W - 2.0f * marginX;
    float colW = (contentW - 3.0f * gap) * 0.25f;

    // Header
    Rectangle pill = {marginX, 16.0f * sc, 208.0f * sc, 25.0f * sc};
    DrawRectangleRounded(pill, 0.5f, 10, C_RED);
    TextCenter("原生电脑版 · 8 章 32 关", pill.x + pill.width * 0.5f, pill.y + 3.5f * sc, 14.0f * sc, C_CREAM, false);
    Text("世界闯关 · 选择关卡", {marginX, 45.0f * sc}, 32.0f * sc, C_CREAM, true);

    char buf[256];
    DrawStarIcon({W - marginX - 232.0f * sc, 38.0f * sc}, 15.0f * sc, true, C_GOLD, C_CARAMEL, 1.4f * sc);
    std::snprintf(buf, sizeof(buf), "总星 %d / 96", save.TotalCampStars());
    Text(buf, {W - marginX - 210.0f * sc, 22.0f * sc}, 22.0f * sc, C_GOLD, true);
    std::snprintf(buf, sizeof(buf), "已解锁 %d / 32 小关", save.UnlockedCampCount());
    Text(buf, {W - marginX - 232.0f * sc, 53.0f * sc}, 15.0f * sc, C_CREAM_DIM, true);

    // Section 1: 8 world tabs (2 rows x 4 columns)
    Text("1. 选择大关卡（共 8 章，↑/↓ 或点击切换；←/→ 切换小关）", {marginX, 84.0f * sc}, 15.5f * sc, C_CREAM_DIM, true);
    float wy0 = 106.0f * sc, wh = 80.0f * sc, rowGap = 8.0f * sc;
    for (int i = 0; i < CAMPAIGN_WORLD_COUNT; ++i) {
        int row = i / 4, col = i % 4;
        Rectangle r = {marginX + col * (colW + gap), wy0 + row * (wh + rowGap), colW, wh};
        bool hov = PointIn(r, mp);
        bool sel = (i == world);
        if (sel) r.y -= 2.0f * sc;
        const auto& wd = CAMPAIGN_WORLDS[i];
        Color bg = sel ? Color{(unsigned char)(251), (unsigned char)(244), (unsigned char)(230), (unsigned char)(248)} : (hov ? Color{(unsigned char)(66), (unsigned char)(46), (unsigned char)(30), (unsigned char)(235)} : Color{(unsigned char)(40), (unsigned char)(28), (unsigned char)(18), (unsigned char)(224)});
        DrawSoftPanel(r, 0.12f, bg, sel ? C_GOLD : Color{(unsigned char)(255), (unsigned char)(235), (unsigned char)(200), (unsigned char)(80)}, sel ? 3.0f * sc : 1.8f * sc);
        DrawRectangleRounded({r.x + 4.0f * sc, r.y + 4.0f * sc, r.width - 8.0f * sc, 5.5f * sc}, 0.4f, 6, wd.themeColor);

        Color cMain = sel ? C_WOOD_DARK : C_CREAM;
        Color cSub = sel ? C_CARAMEL : C_GOLD;
        Color cDim = sel ? Color{(unsigned char)(96), (unsigned char)(76), (unsigned char)(56), (unsigned char)(255)} : C_CREAM_DIM;

        std::snprintf(buf, sizeof(buf), "第 %d 章", i + 1);
        Text(buf, {r.x + 14.0f * sc, r.y + 12.0f * sc}, 13.5f * sc, cSub, false);
        Text(wd.name, {r.x + 14.0f * sc, r.y + 28.0f * sc}, 20.5f * sc, cMain, false);

        DrawStarIcon({r.x + 21.0f * sc, r.y + 65.0f * sc}, 9.0f * sc, true, C_GOLD, C_CARAMEL, 1.2f * sc);
        std::snprintf(buf, sizeof(buf), "%d / 12", save.WorldCampStars(i));
        Text(buf, {r.x + 34.0f * sc, r.y + 55.0f * sc}, 15.0f * sc, sel ? C_WOOD_MID : C_GOLD, false);
        Text("4 小关", {r.x + r.width - 64.0f * sc, r.y + 56.0f * sc}, 13.0f * sc, cDim, false);

        if (!save.IsCampUnlocked(i, 0)) {
            DrawLockIcon({r.x + r.width - 24.0f * sc, r.y + 23.0f * sc}, 12.5f * sc, sel ? C_CARAMEL : Color{(unsigned char)(190), (unsigned char)(170), (unsigned char)(145), (unsigned char)(255)});
        }
        if (hov && click && !res.action) { res.action = 4; res.modeArg = i; }
    }

    // World mechanic description banner
    Rectangle ban = {marginX, 290.0f * sc, contentW, 44.0f * sc};
    DrawRectangleRounded(ban, 0.22f, 10, Color{(unsigned char)(32), (unsigned char)(22), (unsigned char)(15), (unsigned char)(228)});
    DrawRectangleRounded({ban.x, ban.y, 8.0f * sc, ban.height}, 0.3f, 8, CAMPAIGN_WORLDS[world].themeColor);
    std::string banText = std::string(CAMPAIGN_WORLDS[world].name) + "：" + CAMPAIGN_WORLDS[world].desc;
    Text(banText.c_str(), {ban.x + 20.0f * sc, ban.y + 12.0f * sc}, 15.8f * sc, C_CREAM, false);
    int clearedInW = 0;
    for (int s = 0; s < 4; ++s) if (save.CampBestTimeRef(world * 4 + s) > 0.0f) clearedInW++;
    std::snprintf(buf, sizeof(buf), "本章通关进度 %d / 4", clearedInW);
    TextRight(buf, ban.x + ban.width - 20.0f * sc, ban.y + 12.0f * sc, 16.0f * sc, C_GOLD, false);

    // Section 2: 4 sub-level cards
    Text("2. 选择小关卡  (← / → 切换，点击已选卡片可直接开始 · 已提升机关速度与关卡难度)", {marginX, 342.0f * sc}, 15.5f * sc, C_CREAM_DIM, true);
    float sy = 366.0f * sc, sh = 448.0f * sc;
    for (int s = 0; s < 4; ++s) {
        int idx = world * 4 + s;
        const auto& cd = CAMPAIGN_SUBS[world][s];
        bool unlocked = save.IsCampUnlocked(world, s);
        float bestT = save.CampBestTimeRef(idx);
        int bestCollect = save.CampBestCollectRef(idx);
        bool st0 = (bestT > 0.0f);
        bool st1 = (bestT > 0.0f && bestT <= cd.goldTime);
        bool st2 = (bestCollect >= cd.starGoal);
        int litStars = (st0 ? 1 : 0) + (st1 ? 1 : 0) + (st2 ? 1 : 0);

        Rectangle r = {marginX + s * (colW + gap), sy, colW, sh};
        bool hov = PointIn(r, mp);
        bool sel = (s == sub);
        if (sel) r.y -= 4.0f * sc;

        Color bg = sel ? Color{(unsigned char)(251), (unsigned char)(244), (unsigned char)(230), (unsigned char)(249)} : (hov ? Color{(unsigned char)(62), (unsigned char)(43), (unsigned char)(28), (unsigned char)(238)} : Color{(unsigned char)(38), (unsigned char)(26), (unsigned char)(18), (unsigned char)(230)});
        DrawSoftPanel(r, 0.06f, bg, sel ? C_GOLD : Color{(unsigned char)(255), (unsigned char)(235), (unsigned char)(200), (unsigned char)(70)}, sel ? 3.4f * sc : 1.8f * sc);
        DrawRectangleRounded({r.x + 4.0f * sc, r.y + 4.0f * sc, r.width - 8.0f * sc, 5.5f * sc}, 0.4f, 6, CAMPAIGN_WORLDS[world].themeColor);

        Color cMain = sel ? C_WOOD_DARK : C_CREAM;
        Color cDim = sel ? Color{(unsigned char)(88), (unsigned char)(68), (unsigned char)(50), (unsigned char)(255)} : C_CREAM_DIM;

        Text(CampaignSubCode(world, s), {r.x + 18.0f * sc, r.y + 13.0f * sc}, 32.0f * sc, sel ? C_RED : C_GOLD, false);
        if (!unlocked) {
            DrawLockIcon({r.x + r.width - 28.0f * sc, r.y + 32.0f * sc}, 18.0f * sc, sel ? C_CARAMEL : C_CREAM_DIM);
        }
        Text(cd.name, {r.x + 18.0f * sc, r.y + 53.0f * sc}, 23.0f * sc, cMain, false);
        Text(cd.desc, {r.x + 18.0f * sc, r.y + 84.0f * sc}, 13.0f * sc, cDim, false);

        DrawLineEx({r.x + 18.0f * sc, r.y + 108.0f * sc}, {r.x + r.width - 18.0f * sc, r.y + 108.0f * sc}, 1.4f * sc, sel ? Color{(unsigned char)(200), (unsigned char)(180), (unsigned char)(150), (unsigned char)(255)} : Color{(unsigned char)(120), (unsigned char)(98), (unsigned char)(76), (unsigned char)(160)});

        // Difficulty dots (1..10 scale: 5 dots each = 2 points) + numeric readout
        Text("难度", {r.x + 18.0f * sc, r.y + 116.0f * sc}, 15.0f * sc, cDim, false);
        for (int k = 0; k < 5; ++k) {
            int threshold = k * 2 + 2;
            Color dc = (cd.difficulty >= threshold) ? C_GOLD : ((cd.difficulty == threshold - 1) ? Color{(unsigned char)(246), (unsigned char)(206), (unsigned char)(104), (unsigned char)(255)} : (sel ? Color{(unsigned char)(212), (unsigned char)(198), (unsigned char)(176), (unsigned char)(255)} : Color{(unsigned char)(88), (unsigned char)(72), (unsigned char)(56), (unsigned char)(255)}));
            DrawCircleV({r.x + 70.0f * sc + k * 20.0f * sc, r.y + 125.0f * sc}, 6.5f * sc, dc);
        }
        std::snprintf(buf, sizeof(buf), "%d/10", cd.difficulty);
        TextRight(buf, r.x + r.width - 18.0f * sc, r.y + 116.0f * sc, 15.0f * sc, (sel ? C_RED : C_GOLD), false);

        bool conds[3] = {st0, st1, st2};
        Color starOffFill = sel ? Color{(unsigned char)(216), (unsigned char)(204), (unsigned char)(184), (unsigned char)(255)} : Color{(unsigned char)(92), (unsigned char)(76), (unsigned char)(60), (unsigned char)(255)};
        for (int k = 0; k < 3; ++k) {
            float yy = r.y + (148.0f + k * 38.0f) * sc;
            DrawStarIcon({r.x + 30.0f * sc, yy + 11.0f * sc}, 12.0f * sc, conds[k], conds[k] ? C_GOLD : starOffFill, conds[k] ? C_CARAMEL : (sel ? Color{(unsigned char)(178), (unsigned char)(162), (unsigned char)(138), (unsigned char)(255)} : Color{(unsigned char)(128), (unsigned char)(108), (unsigned char)(88), (unsigned char)(255)}), 1.5f * sc);
            char rowBuf[96];
            if (k == 0) std::snprintf(rowBuf, sizeof(rowBuf), "冲过终点门通关");
            else if (k == 1) std::snprintf(rowBuf, sizeof(rowBuf), "用时 ≤ %.0f 秒", cd.goldTime);
            else std::snprintf(rowBuf, sizeof(rowBuf), "奶酪星 ≥ %d 颗", cd.starGoal);
            Text(rowBuf, {r.x + 50.0f * sc, yy}, 16.5f * sc, conds[k] ? (sel ? C_WOOD_DARK : C_CREAM) : cDim, false);
            if (conds[k]) TextRight("达成", r.x + r.width - 16.0f * sc, yy, 13.5f * sc, sel ? C_RED : C_GOLD, false);
        }

        // Mechanic tags row (shows which v3.2 mechanics appear on this sub-level)
        float tagY = r.y + 268.0f * sc;
        std::vector<std::string> tags;
        if (world == 4 || world >= 4) { if (world == 4 || world == 7) tags.push_back("冰面"); }
        if (world == 5 || world == 7 || (world == 4 && s >= 1)) tags.push_back("崩塌砖");
        if (world >= 4) tags.push_back("加速带");
        if (world >= 4) tags.push_back("护盾");
        bool hasGliderHint = (s == 2 && world >= 4) || (world >= 6 && (s == 0 || s == 1 || s == 3)) || (world == 5 && s == 2) || (world == 7 && s >= 1);
        if (hasGliderHint) tags.push_back("滑翔翼");
        float tgx = r.x + 18.0f * sc;
        for (size_t ti = 0; ti < tags.size() && ti < 4; ++ti) {
            float tw = Measure(tags[ti].c_str(), 12.0f * sc) + 16.0f * sc;
            if (tgx + tw > r.x + r.width - 14.0f * sc) break;
            DrawRectangleRounded({tgx, tagY, tw, 22.0f * sc}, 0.35f, 8, sel ? Color{(unsigned char)(236), (unsigned char)(214), (unsigned char)(170), (unsigned char)(255)} : Color{(unsigned char)(72), (unsigned char)(52), (unsigned char)(34), (unsigned char)(255)});
            TextCenter(tags[ti].c_str(), tgx + tw * 0.5f, tagY + 3.5f * sc, 12.0f * sc, sel ? C_CARAMEL : C_GOLD, false);
            tgx += tw + 6.0f * sc;
        }

        float by = r.y + sh - 88.0f * sc;
        if (unlocked) {
            if (bestT > 0.0f) {
                std::snprintf(buf, sizeof(buf), "最佳 %.2fs · 星 %d/3", bestT, litStars);
                Text(buf, {r.x + 18.0f * sc, by}, 14.5f * sc, cDim, false);
            } else {
                Text("尚未通关 · 等你首胜", {r.x + 18.0f * sc, by}, 14.5f * sc, cDim, false);
            }
            Rectangle btn = {r.x + 16.0f * sc, r.y + sh - 58.0f * sc, r.width - 32.0f * sc, 44.0f * sc};
            bool bHov = PointIn(btn, mp);
            Color bBg = sel ? (bHov ? Color{(unsigned char)(232), (unsigned char)(52), (unsigned char)(54), (unsigned char)(255)} : C_RED) : (bHov ? Color{(unsigned char)(140), (unsigned char)(96), (unsigned char)(52), (unsigned char)(255)} : Color{(unsigned char)(100), (unsigned char)(70), (unsigned char)(42), (unsigned char)(255)});
            DrawRectangleRounded(btn, 0.25f, 10, bBg);
            TextCenter(sel ? "立即开始 [Enter]" : "点击选择此小关", btn.x + btn.width * 0.5f, btn.y + 10.0f * sc, 18.0f * sc, C_CREAM, false);
            if ((hov || bHov) && click && !res.action) {
                if (sel) { res.action = 1; res.modeArg = world * 4 + sub; }
                else { res.action = 5; res.modeArg = world * 4 + s; }
            }
        } else {
            Rectangle lb = {r.x + 16.0f * sc, r.y + sh - 70.0f * sc, r.width - 32.0f * sc, 54.0f * sc};
            DrawRectangleRounded(lb, 0.2f, 10, sel ? Color{(unsigned char)(226), (unsigned char)(214), (unsigned char)(196), (unsigned char)(255)} : Color{(unsigned char)(62), (unsigned char)(50), (unsigned char)(40), (unsigned char)(255)});
            DrawLockIcon({lb.x + 22.0f * sc, lb.y + 25.0f * sc}, 11.5f * sc, C_CARAMEL);
            Text(s > 0 ? "通关前一小关解锁" : "通关上一章末关解锁", {lb.x + 40.0f * sc, lb.y + 6.0f * sc}, 14.5f * sc, sel ? C_WOOD_DARK : C_CREAM, false);
            Text("或按 U 开启自由解锁", {lb.x + 40.0f * sc, lb.y + 28.0f * sc}, 12.5f * sc, sel ? C_CARAMEL : C_GOLD, false);
            if (hov && click && !res.action) { res.action = 5; res.modeArg = world * 4 + s; }
        }
    }

    // Bottom action bar
    float botY = 830.0f * sc, botH = 58.0f * sc;
    bool curUnlocked = save.IsCampUnlocked(world, sub);
    Rectangle sBtn = {marginX, botY, 360.0f * sc, botH};
    bool sHov = PointIn(sBtn, mp);
    DrawSoftPanel(sBtn, 0.24f, curUnlocked ? (sHov ? Color{(unsigned char)(232), (unsigned char)(52), (unsigned char)(54), (unsigned char)(255)} : C_RED) : Color{(unsigned char)(96), (unsigned char)(88), (unsigned char)(80), (unsigned char)(230)}, C_GOLD, 2.2f * sc);
    if (curUnlocked) std::snprintf(buf, sizeof(buf), "开始 %d-%d  [Enter]", world + 1, sub + 1);
    else std::snprintf(buf, sizeof(buf), "%d-%d 未解锁（按 U）", world + 1, sub + 1);
    TextCenter(buf, sBtn.x + sBtn.width * 0.5f, sBtn.y + 16.0f * sc, 22.0f * sc, C_CREAM, false);
    if (sHov && click && !res.action) {
        if (curUnlocked) { res.action = 1; res.modeArg = world * 4 + sub; }
        else { res.action = 3; }
    }

    Rectangle uBtn = {marginX + 378.0f * sc, botY, 346.0f * sc, botH};
    bool uHov = PointIn(uBtn, mp);
    DrawSoftPanel(uBtn, 0.24f, save.campAllUnlocked ? Color{(unsigned char)(74), (unsigned char)(152), (unsigned char)(88), (unsigned char)(245)} : Color{(unsigned char)(64), (unsigned char)(50), (unsigned char)(38), (unsigned char)(235)}, save.campAllUnlocked ? C_GOLD : Color{(unsigned char)(180), (unsigned char)(160), (unsigned char)(130), (unsigned char)(200)}, 2.0f * sc);
    TextCenter(save.campAllUnlocked ? "自由解锁全部：开启 [U]" : "自由解锁全部：关闭 [U]", uBtn.x + uBtn.width * 0.5f, uBtn.y + 17.0f * sc, 19.0f * sc, C_CREAM, false);
    if (uHov && click && !res.action) res.action = 3;

    Rectangle bBtn = {W - marginX - 260.0f * sc, botY, 260.0f * sc, botH};
    bool bHov = PointIn(bBtn, mp);
    DrawSoftPanel(bBtn, 0.24f, bHov ? Color{(unsigned char)(92), (unsigned char)(66), (unsigned char)(44), (unsigned char)(245)} : Color{(unsigned char)(50), (unsigned char)(36), (unsigned char)(24), (unsigned char)(235)}, C_CREAM_DIM, 2.0f * sc);
    TextCenter("返回主菜单 [Esc]", bBtn.x + bBtn.width * 0.5f, bBtn.y + 17.0f * sc, 21.0f * sc, C_CREAM, false);
    if (bHov && click && !res.action) res.action = 2;

    Text("键位：W 前进 · S 纯刹车 · A/D 转向 · 鼠标转视角（中键切模式） · 空格蓄力跳 · Shift 冲刺 · ESC 暂停",
         {marginX, (float)H - 28.0f * sc}, 14.0f * sc, Color{(unsigned char)(255), (unsigned char)(244), (unsigned char)(225), (unsigned char)(215)}, true);
    (void)t;
    return res;
}

void UIManager::DrawCampaignHud(const Level& lv, const Player& p, float runTime, int W, int H) {
    if (!lv.IsCampaign()) return;
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;
    int w = lv.campaignWorld, s = lv.campaignSub;
    const auto& wd = CAMPAIGN_WORLDS[w];
    const auto& cd = CAMPAIGN_SUBS[w][s];

    Rectangle card = {18.0f * sc, 16.0f * sc, 336.0f * sc, 152.0f * sc};
    DrawRectangleRounded(card, 0.10f, 12, Color{(unsigned char)(26), (unsigned char)(17), (unsigned char)(11), (unsigned char)(185)});
    DrawRectangleRounded({card.x, card.y, 6.0f * sc, card.height}, 0.3f, 8, wd.themeColor);

    char buf[128];
    std::snprintf(buf, sizeof(buf), "%d-%d  %s", w + 1, s + 1, cd.name);
    Text(buf, {card.x + 18.0f * sc, card.y + 12.0f * sc}, 24.0f * sc, C_CREAM, false);
    std::snprintf(buf, sizeof(buf), "第%d章 %s", w + 1, wd.name);
    TextRight(buf, card.x + card.width - 14.0f * sc, card.y + 18.0f * sc, 15.0f * sc, Color{255, 218, 128, 255}, true);

    bool inGold = (runTime <= cd.goldTime);
    std::snprintf(buf, sizeof(buf), "用时 %.1fs", runTime);
    Text(buf, {card.x + 18.0f * sc, card.y + 48.0f * sc}, 21.0f * sc, inGold ? C_CREAM : Color{(unsigned char)(255), (unsigned char)(176), (unsigned char)(120), (unsigned char)(255)}, false);
    std::snprintf(buf, sizeof(buf), "金牌 ≤%.0fs", cd.goldTime);
    TextRight(buf, card.x + card.width - 16.0f * sc, card.y + 52.0f * sc, 17.0f * sc, inGold ? Color{152, 245, 166, 255} : Color{255, 198, 140, 255}, true);

    bool gotStarGoal = (p.starsCollected >= cd.starGoal);
    std::snprintf(buf, sizeof(buf), "奶酪星 %d / %d", p.starsCollected, cd.starGoal);
    Text(buf, {card.x + 18.0f * sc, card.y + 80.0f * sc}, 20.0f * sc, gotStarGoal ? C_GOLD : C_CREAM, false);
    DrawStarIcon({card.x + card.width - 24.0f * sc, card.y + 92.0f * sc}, 12.0f * sc, gotStarGoal, gotStarGoal ? C_GOLD : Color{(unsigned char)(110), (unsigned char)(96), (unsigned char)(80), (unsigned char)(255)}, gotStarGoal ? C_CARAMEL : C_CREAM_DIM, 1.5f * sc);

    int totalCps = std::max(0, (int)lv.checkpoints.size() - 1);
    int curCp = std::min(totalCps, std::max(0, p.lastCheckpointIdx));
    std::snprintf(buf, sizeof(buf), "中途检查点 %d / %d · R 重生", curCp, totalCps);
    Text(buf, {card.x + 18.0f * sc, card.y + 114.0f * sc}, 16.0f * sc, C_CREAM_DIM, false);

    // Top-center course progress bar
    float bw = 380.0f * sc, bh = 16.0f * sc;
    float bx = W * 0.5f - bw * 0.5f, by = 40.0f * sc;
    float spanZ = std::max(1.0f, lv.startPos.z - lv.finishZ);
    float prog = Clampf((lv.startPos.z - p.pos.z) / spanZ, 0.0f, 1.0f);
    TextCenter("小关进度", W * 0.5f, by - 22.0f * sc, 14.0f * sc, C_CREAM, true);
    DrawRectangleRounded({bx - 3, by - 3, bw + 6, bh + 6}, 0.5f, 10, Color{(unsigned char)(24), (unsigned char)(16), (unsigned char)(10), (unsigned char)(185)});
    DrawRectangleRounded({bx, by, bw, bh}, 0.5f, 10, Color{(unsigned char)(80), (unsigned char)(64), (unsigned char)(50), (unsigned char)(255)});
    if (prog > 0.01f) DrawRectangleRounded({bx, by, bw * prog, bh}, 0.5f, 10, C_GOLD);
    // Checkpoint ticks along progress bar
    for (size_t ci = 1; ci < lv.checkpoints.size(); ++ci) {
        float ct = Clampf((lv.startPos.z - lv.checkpoints[ci].triggerZ) / spanZ, 0.0f, 1.0f);
        DrawRectangleRec({bx + bw * ct - 1.0f * sc, by - 3.0f * sc, 2.5f * sc, bh + 6.0f * sc}, (ci <= (size_t)curCp) ? C_GOLD : C_CREAM);
    }
    DrawCircleV({bx + bw * prog, by + bh * 0.5f}, 10.0f * sc, C_RED);
    DrawCircleV({bx + bw * prog, by + bh * 0.5f}, 6.0f * sc, C_CREAM);
    // Mini checkerboard flag at right end
    float fx0 = bx + bw + 12.0f * sc;
    for (int r = 0; r < 2; ++r) for (int c = 0; c < 2; ++c) {
        Color cc = ((r + c) % 2 == 0) ? C_CREAM : C_WOOD_DARK;
        DrawRectangle((int)(fx0 + c * 7.0f * sc), (int)(by - 2.0f * sc + r * 7.0f * sc), (int)(7.5f * sc) + 1, (int)(7.5f * sc) + 1, cc);
    }
}

void UIManager::DrawPlayExtras(const Player& p, bool showFps, int fps, int quality, int W, int H) {
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;
    if (sc > 1.8f) sc = 1.8f;

    // Bottom-right FPS badge (clear of top cards, top progress bar, top-right ability pill, and bottom-center keycaps)
    if (showFps) {
        Rectangle fr = {(float)W - 132.0f * sc, (float)H - 44.0f * sc, 112.0f * sc, 32.0f * sc};
        DrawRectangleRounded(fr, 0.35f, 8, Color{24, 18, 14, 168});
        Color dot = (fps >= 100) ? Color{110, 228, 120, 255} : ((fps >= 55) ? C_GOLD : Color{245, 100, 88, 255});
        DrawCircleV({fr.x + 15.0f * sc, fr.y + 16.0f * sc}, 5.0f * sc, dot);
        char fb[32];
        std::snprintf(fb, sizeof(fb), "%d FPS", std::max(1, fps));
        Text(fb, {fr.x + 27.0f * sc, fr.y + 6.0f * sc}, 17.0f * sc, C_CREAM, false);
    }
    (void)quality;

    // Bottom-left stunt & Cheese Rush status widget (above nothing, left of bottom-center keycaps)
    Rectangle r = {22.0f * sc, (float)H - 102.0f * sc, 254.0f * sc, 80.0f * sc};
    DrawRectangleRounded(r, 0.16f, 10, Color{28, 20, 14, 138});
    char b[96];
    std::snprintf(b, sizeof(b), "Q 空中后空翻");
    Text(b, {r.x + 14.0f * sc, r.y + 9.0f * sc}, 16.0f * sc, C_CREAM, false);
    if (p.tricksDone > 0) {
        std::snprintf(b, sizeof(b), "特技 ×%d", p.tricksDone);
        TextRight(b, r.x + r.width - 14.0f * sc, r.y + 10.0f * sc, 15.0f * sc, C_GOLD, false);
    } else {
        TextRight("空中按 Q", r.x + r.width - 14.0f * sc, r.y + 10.0f * sc, 14.0f * sc, C_CREAM_DIM, false);
    }

    float barX = r.x + 14.0f * sc, barY = r.y + 44.0f * sc, barW = r.width - 28.0f * sc, barH = 10.0f * sc;
    DrawRectangleRounded({barX, barY, barW, barH}, 0.5f, 6, Color{58, 44, 30, 200});
    if (p.rushTimer > 0.0f) {
        float u = Clampf(p.rushTimer / 4.5f, 0.0f, 1.0f);
        DrawRectangleRounded({barX, barY, barW * u, barH}, 0.5f, 6, C_GOLD);
        std::snprintf(b, sizeof(b), "奶酪狂热冲刺中！ %.1fs", p.rushTimer);
        Text(b, {barX, barY + 13.0f * sc}, 14.0f * sc, C_GOLD, false);
    } else if (p.rushMeter >= 99.9f) {
        DrawRectangleRounded({barX, barY, barW, barH}, 0.5f, 6, C_GOLD);
        Text("按 F 释放奶酪狂热冲刺！", {barX, barY + 13.0f * sc}, 14.5f * sc, C_GOLD, false);
    } else {
        DrawRectangleRounded({barX, barY, barW * Clampf(p.rushMeter / 100.0f, 0.0f, 1.0f), barH}, 0.5f, 6, Color{235, 165, 45, 255});
        std::snprintf(b, sizeof(b), "奶酪狂热 %d%%（集星充能）", (int)std::lround(p.rushMeter));
        Text(b, {barX, barY + 13.0f * sc}, 14.0f * sc, C_CREAM_DIM, false);
    }
}


void UIManager::DrawSpecialModeHud(int mode, float timeBank, float pursuitDist, const Player& pl, int W, int H) {
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;
    if (mode == 4) {
        // Time Attack: big countdown bank bar just below top-center progress area (centered, clear of corner cards)
        bool danger = timeBank < 8.0f;
        bool blink = danger && ((int)(timeBank * 5.0f) % 2 == 0);
        Color mainC = danger ? (blink ? Color{255, 96, 72, 255} : Color{255, 150, 70, 255}) : Color{96, 240, 210, 255};
        float bw = 320.0f * sc, bh = 58.0f * sc;
        float bx = W * 0.5f - bw * 0.5f, by = 66.0f * sc;
        DrawRectangleRounded({bx, by, bw, bh}, 0.24f, 10, Color{24, 18, 14, 196});
        DrawRectangleRoundedLinesEx({bx, by, bw, bh}, 0.24f, 10, 2.0f * sc, mainC);
        char tb[64];
        std::snprintf(tb, sizeof(tb), "剩余秒表  %.1f 秒", std::max(0.0f, timeBank));
        TextCenter(tb, W * 0.5f, by + 6.0f * sc, 22.0f * sc, mainC, false);
        float u = Clampf(timeBank / 30.0f, 0.0f, 1.0f);
        DrawRectangleRounded({bx + 14.0f * sc, by + 37.0f * sc, (bw - 28.0f * sc) * u, 10.0f * sc}, 0.5f, 6, mainC);
        TextCenter("检查点 +5s · 星环 +2.5s · 奶酪星 +0.6s", W * 0.5f, by + 51.0f * sc, 12.0f * sc, C_CREAM, true);
    } else if (mode == 5) {
        // Pursuit: giant wheel distance & proximity warning bar centered under top progress bar
        bool danger = pursuitDist < 20.0f;
        Color mainC = danger ? Color{255, 96, 72, 255} : Color{255, 204, 92, 255};
        float bw = 340.0f * sc, bh = 56.0f * sc;
        float bx = W * 0.5f - bw * 0.5f, by = 66.0f * sc;
        DrawRectangleRounded({bx, by, bw, bh}, 0.24f, 10, Color{24, 16, 12, 202});
        DrawRectangleRoundedLinesEx({bx, by, bw, bh}, 0.24f, 10, 2.0f * sc, mainC);
        char pb[96];
        if (pursuitDist <= 0.0f) std::snprintf(pb, sizeof(pb), "巨轮贴脸了！快加速冲刺！");
        else std::snprintf(pb, sizeof(pb), "巨型滚轮距离  %.1f 米", pursuitDist);
        TextCenter(pb, W * 0.5f, by + 5.0f * sc, 20.0f * sc, mainC, false);
        float u = Clampf(pursuitDist / 70.0f, 0.0f, 1.0f);
        DrawRectangleRounded({bx + 14.0f * sc, by + 34.0f * sc, (bw - 28.0f * sc) * u, 10.0f * sc}, 0.5f, 6, mainC);
        TextCenter(pursuitDist < 25.0f ? "危险！加速带或转向甩开它（护盾可挡一次碾压）" : "不要停下！保持速度甩开身后巨型芝士轮", W * 0.5f, by + 47.0f * sc, 12.0f * sc, C_CREAM, true);
    }
    (void)pl;
}

void UIManager::DrawGearAndMouseBadge(const Player& p, bool mouseLookMode, int W, int H) {
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;

    // Top-right mouse mode pill right beneath the Shift/Checkpoint ability pill (ar.y + 64 = 84*sc)
    Rectangle mr = {(float)W - 250.0f * sc, 92.0f * sc, 228.0f * sc, 34.0f * sc};
    DrawRectangleRounded(mr, 0.35f, 10, Color{(unsigned char)(30), (unsigned char)(22), (unsigned char)(16), (unsigned char)(140)});
    Color dotC = mouseLookMode ? Color{110, 232, 255, 255} : C_GOLD;
    DrawCircleV({mr.x + 15.0f * sc, mr.y + 17.0f * sc}, 5.5f * sc, dotC);
    Text(mouseLookMode ? "鼠标视角模式 [中键切]" : "自由光标模式 [中键切]", {mr.x + 28.0f * sc, mr.y + 7.0f * sc}, 14.5f * sc, C_CREAM, false);

    // Gear & surface status stack below left top card (left card ends ~124px classic, 168px campaign)
    float gy = 176.0f * sc;
    auto drawChip = [&](Color accent, const char* txt, float chipW) {
        Rectangle cr = {22.0f * sc, gy, chipW * sc, 32.0f * sc};
        DrawRectangleRounded(cr, 0.3f, 10, Color{(unsigned char)(26), (unsigned char)(20), (unsigned char)(16), (unsigned char)(162)});
        DrawRectangleRounded({cr.x, cr.y, 6.0f * sc, cr.height}, 0.4f, 6, accent);
        Text(txt, {cr.x + 14.0f * sc, cr.y + 7.0f * sc}, 14.5f * sc, C_CREAM, false);
        gy += 38.0f * sc;
    };

    if (p.onIceSurface) {
        drawChip(Color{120, 228, 255, 255}, "冰面打滑中 · S 键纯刹车稳停", 250.0f);
    }
    if (p.shieldCharges > 0 || p.shieldCooldown > 0.0f) {
        char sb[64];
        if (p.shieldCharges > 0) std::snprintf(sb, sizeof(sb), "奶酪护盾 ×%d（抵挡撞击）", p.shieldCharges);
        else std::snprintf(sb, sizeof(sb), "护盾冷却中 %.1fs", p.shieldCooldown);
        drawChip(p.shieldCharges > 0 ? Color{110, 226, 255, 255} : Color{170, 170, 170, 255}, sb, 256.0f);
    }
    if (p.hasGlider) {
        float bw = 246.0f * sc;
        Rectangle gr = {22.0f * sc, gy, bw, 46.0f * sc};
        DrawRectangleRounded(gr, 0.22f, 10, Color{(unsigned char)(26), (unsigned char)(20), (unsigned char)(16), (unsigned char)(168)});
        Text(p.gliderActive ? "滑翔翼展开中！飞越峡谷" : "滑翔翼就绪 · 空中按住 Space 展开", {gr.x + 12.0f * sc, gr.y + 6.0f * sc}, 13.5f * sc, p.gliderActive ? C_GOLD : C_CREAM, false);
        DrawRectangleRounded({gr.x + 12.0f * sc, gr.y + 28.0f * sc, bw - 24.0f * sc, 9.0f * sc}, 0.5f, 6, Color{64, 52, 38, 255});
        Color fc = p.gliderFuel > 25.0f ? Color{255, 204, 76, 255} : Color{255, 120, 90, 255};
        DrawRectangleRounded({gr.x + 12.0f * sc, gr.y + 28.0f * sc, (bw - 24.0f * sc) * Clampf(p.gliderFuel / 100.0f, 0.0f, 1.0f), 9.0f * sc}, 0.5f, 6, fc);
        gy += 50.0f * sc;
    }
}

PauseResult UIManager::DrawCampaignWinScreen(const Player& p, float runTime, int world, int sub, bool newRecord, const char* unlockMsg, int kbSel, float winAnimT, int W, int H) {
    PauseResult res;
    DrawPausedDim(W, H, 0.80f);
    float sc = (float)H / 1080.0f;
    if (sc < 0.55f) sc = 0.55f;
    world = std::max(0, std::min(CAMPAIGN_WORLD_COUNT - 1, world));
    sub = std::max(0, std::min(3, sub));
    const auto& wd = CAMPAIGN_WORLDS[world];
    const auto& cd = CAMPAIGN_SUBS[world][sub];

    Rectangle card = {W * 0.5f - 360.0f * sc, H * 0.5f - 345.0f * sc, 720.0f * sc, 690.0f * sc};
    DrawSoftPanel(card, 0.06f, C_CREAM, C_GOLD, 4.0f * sc);

    TextCenter((world == CAMPAIGN_WORLD_COUNT - 1 && sub == 3) ? "奶酪王加冕！！" : (sub == 3 ? "大章通关！！" : "小关卡通关！"), W * 0.5f, card.y + 22.0f * sc, (world == CAMPAIGN_WORLD_COUNT - 1 && sub == 3) ? 40.0f * sc : 44.0f * sc, C_RED, false);
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%d-%d  %s   ·   第%d章 %s", world + 1, sub + 1, cd.name, world + 1, wd.name);
    TextCenter(buf, W * 0.5f, card.y + 82.0f * sc, 21.0f * sc, C_WOOD_MID, false);

    bool st[3] = {true, runTime <= cd.goldTime, p.starsCollected >= cd.starGoal};
    const char* stNames[3] = {"冲线通关", "金牌限时", "奶酪收集"};
    for (int i = 0; i < 3; ++i) {
        float t0 = 0.18f + i * 0.28f;
        float u = Clampf((winAnimT - t0) / 0.32f, 0.0f, 1.0f);
        float e = (u <= 0.0f) ? 0.0f : (1.0f + 2.4f * std::pow(u - 1.0f, 3) + 1.4f * std::pow(u - 1.0f, 2));
        if (e < 0.0f) e = 0.0f;
        float cx = W * 0.5f + (i - 1) * 142.0f * sc;
        float cy = card.y + 192.0f * sc;
        float rr = 44.0f * sc * e;
        if (u > 0.0f) {
            if (st[i]) DrawStarIcon({cx, cy}, rr, true, C_GOLD, C_CARAMEL, 3.0f * sc);
            else DrawStarIcon({cx, cy}, rr, false, Color{(unsigned char)(222), (unsigned char)(210), (unsigned char)(190), (unsigned char)(255)}, Color{(unsigned char)(176), (unsigned char)(160), (unsigned char)(138), (unsigned char)(255)}, 2.6f * sc);
        } else {
            DrawStarIcon({cx, cy}, 44.0f * sc, false, Color{(unsigned char)(234), (unsigned char)(224), (unsigned char)(206), (unsigned char)(255)}, Color{(unsigned char)(206), (unsigned char)(192), (unsigned char)(168), (unsigned char)(255)}, 1.6f * sc);
        }
        TextCenter(stNames[i], cx, card.y + 244.0f * sc, 17.0f * sc, st[i] ? C_WOOD_DARK : C_CARAMEL, false);
    }

    std::snprintf(buf, sizeof(buf), "%.2f 秒", runTime);
    TextCenter(buf, W * 0.5f, card.y + 276.0f * sc, 46.0f * sc, C_WOOD_DARK, false);
    if (newRecord) {
        Rectangle nb = {W * 0.5f + 100.0f * sc, card.y + 286.0f * sc, 136.0f * sc, 32.0f * sc};
        DrawRectangleRounded(nb, 0.5f, 10, C_GOLD);
        TextCenter("新纪录！", nb.x + nb.width * 0.5f, nb.y + 5.0f * sc, 18.0f * sc, C_WOOD_DARK, false);
    }

    std::snprintf(buf, sizeof(buf), "限时目标 ≤ %.0fs（%s）   ·   奶酪星 %d / %d（%s）",
                  cd.goldTime, runTime <= cd.goldTime ? "达成" : "未达成",
                  p.starsCollected, cd.starGoal, p.starsCollected >= cd.starGoal ? "达成" : "未达成");
    TextCenter(buf, W * 0.5f, card.y + 340.0f * sc, 18.0f * sc, C_WOOD_MID, false);

    if (unlockMsg && unlockMsg[0] != '\0') {
        Rectangle ub = {card.x + 60.0f * sc, card.y + 378.0f * sc, card.width - 120.0f * sc, 44.0f * sc};
        DrawRectangleRounded(ub, 0.28f, 10, Color{(unsigned char)(230), (unsigned char)(192), (unsigned char)(92), (unsigned char)(255)});
        TextCenter(unlockMsg, ub.x + ub.width * 0.5f, ub.y + 10.0f * sc, 18.0f * sc, C_WOOD_DARK, false);
    } else {
        TextCenter("继续挑战限时与收集星，可点亮全部三星评价", W * 0.5f, card.y + 389.0f * sc, 17.0f * sc, C_CARAMEL, false);
    }

    Vector2 mp = GetMousePosition();
    bool click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    const char* labels[3];
    char l0[96];
    if (sub < 3) std::snprintf(l0, sizeof(l0), "下一小关：%d-%d %s [Enter]", world + 1, sub + 2, CAMPAIGN_SUBS[world][sub + 1].name);
    else if (world < CAMPAIGN_WORLD_COUNT - 1) std::snprintf(l0, sizeof(l0), "进入下一章：第%d章 %s [Enter]", world + 2, CAMPAIGN_WORLDS[world + 1].name);
    else std::snprintf(l0, sizeof(l0), "32 关全制霸！返回选关 [Enter]");
    labels[0] = l0;
    labels[1] = "重玩本小关  [R]";
    labels[2] = "返回选关界面  [Esc]";

    for (int i = 0; i < 3; ++i) {
        Rectangle r = {card.x + 80.0f * sc, card.y + (444.0f + i * 68.0f) * sc, card.width - 160.0f * sc, 54.0f * sc};
        bool hov = PointIn(r, mp);
        bool sel = (kbSel == i) || hov;
        DrawRectangleRounded(r, 0.25f, 10, sel ? C_RED : Color{(unsigned char)(232), (unsigned char)(220), (unsigned char)(198), (unsigned char)(255)});
        TextCenter(labels[i], r.x + r.width * 0.5f, r.y + 13.0f * sc, 21.0f * sc, sel ? C_CREAM : C_WOOD_DARK, false);
        if (hov && click) res.action = (i == 0) ? 1 : (i == 1 ? 2 : 3);
    }
    return res;
}

const char* UIManager::ModeTitle(int m) {
    switch (m) {
        case 0: return "云端原味 1:1";
        case 1: return "云端进化 Remix";
        case 2: return "星环特技赛";
        case 3: return "厨房狂想 · 黄昏炉火";
        case 4: return "限时秒表狂飙";
        case 5: return "巨轮追逐大逃亡";
    }
    return "云端原味 1:1";
}

const char* UIManager::ModeSubtitle(int m) {
    switch (m) {
        case 0: return "1:1 还原原视频  |  纯净原味赛道与光影";
        case 1: return "原味骨架 × 机关扩展  |  奶酪星 / 弹跳垫 / 冲刺";
        case 2: return "高空星环航路  |  空中冲刺穿环续航计时挑战";
        case 3: return "黄昏暖橙炉火  |  蒸汽弹跳 + 滚酪 + 加速带与护盾";
        case 4: return "倒计时秒表狂飙  |  加速带网络 + 冰面近道 + 崩塌天桥";
        case 5: return "巨型芝士轮紧追身后  |  极限生存竞速大逃亡";
    }
    return "";
}

const char* UIManager::ModeDesc1(int m) {
    switch (m) {
        case 0: return "红白方塔门、红球路桩、黄/蓝白/五条纹栏、坡道与黄腰线浮台";
        case 1: return "新增摆锤红球、旋转扫杆、滑动图标块、弹跳奶酪垫与空中冲刺";
        case 2: return "28 座金色星环串成高空赛道，穿环补充空中冲刺并弹升前进";
        case 3: return "蜜桃紫夕阳云海，蒸汽喷口送上高空，加速带助你冲过滚轮阵";
        case 4: return "初始 26 秒秒表余额：过检查点 +5s、穿星环 +2.5s、吃星 +0.6s";
        case 5: return "直径 5 米巨型芝士轮从身后加速追赶，触碰即被碾压脱轮！";
    }
    return "";
}

const char* UIManager::ModeDesc2(int m) {
    switch (m) {
        case 0: return "无任何额外机关干扰，适合观赏模型与练习原版手感（含原创终点）";
        case 1: return "完美落地触发小加速，奶酪星立即刷新空中冲刺次数";
        case 2: return "4 座高空浮岛作为中途检查点，挑战最快穿环通关时间";
        case 3: return "蒸汽、滚轮、护盾与加速交织，鼠标转视角观察滚轮动向更轻松";
        case 4: return "主线稳、左侧冰面近道快、右侧崩塌天桥险，秒表归零即失败！";
        case 5: return "用加速带、护盾挡碾压、P5 滑翔翼空中逃生，冲线即胜利";
    }
    return "";
}
