#pragma once
#include "raylib.h"
#include "player.h"
#include "level.h"
#include <string>
#include <vector>

struct SaveData {
    float bestTime[4] = {-1.0f, -1.0f, -1.0f, -1.0f}; // best clear seconds per mode (-1 = none)
    int bestStars[4] = {0, 0, 0, 0};
    int bestRings[4] = {0, 0, 0, 0};
    bool assistStability = true;
    int shadowQuality = 1;   // 0 = Off (fast), 1 = High (2048 soft PCF)
    bool muted = false;
    float masterVol = 0.65f;
    int camStyle = 0;        // 0 = Original low chase (1:1), 1 = Slightly higher/wider overview

    // World campaign progress (appended at end so legacy prefix fields keep offsets)
    unsigned int campUnlocked = 1u; // bitmask of unlocked sub-levels (bit w*4+s); default 1-1 unlocked
    int campStars[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    float campBestTime[16] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
    int campBestCollect[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    bool campAllUnlocked = false;   // U toggle: unlock all 32 sub-levels freely
    bool showFps = true;            // F3 toggle: corner FPS badge
    int graphicsQuality = 2;        // F2 cycle: 2=极致 1=均衡 0=流畅 (0 disables shadow pass)

    // === v3.2 extension: strictly appended at tail so every legacy byte offset is unchanged ===
    int campStarsExt[16] = {0};
    float campBestTimeExt[16] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
    int campBestCollectExt[16] = {0};
    float bestTimeExtra[2] = {-1.0f, -1.0f}; // mode 4 (限时) & mode 5 (巨轮追逐) best clear seconds
    int bestStarsExtra[2] = {0, 0};
    int bestRingsExtra[2] = {0, 0};

    int& CampStarRef(int idx) { return idx < 16 ? campStars[idx] : campStarsExt[idx - 16]; }
    int CampStarRef(int idx) const { return idx < 16 ? campStars[idx] : campStarsExt[idx - 16]; }
    float& CampBestTimeRef(int idx) { return idx < 16 ? campBestTime[idx] : campBestTimeExt[idx - 16]; }
    float CampBestTimeRef(int idx) const { return idx < 16 ? campBestTime[idx] : campBestTimeExt[idx - 16]; }
    int& CampBestCollectRef(int idx) { return idx < 16 ? campBestCollect[idx] : campBestCollectExt[idx - 16]; }
    int CampBestCollectRef(int idx) const { return idx < 16 ? campBestCollect[idx] : campBestCollectExt[idx - 16]; }
    float& BestTimeRef(int m) { return m < 4 ? bestTime[m] : bestTimeExtra[m - 4]; }
    float BestTimeRef(int m) const { return m < 4 ? bestTime[m] : bestTimeExtra[m - 4]; }
    int& BestStarsRef(int m) { return m < 4 ? bestStars[m] : bestStarsExtra[m - 4]; }
    int BestStarsRef(int m) const { return m < 4 ? bestStars[m] : bestStarsExtra[m - 4]; }
    int& BestRingsRef(int m) { return m < 4 ? bestRings[m] : bestRingsExtra[m - 4]; }
    int BestRingsRef(int m) const { return m < 4 ? bestRings[m] : bestRingsExtra[m - 4]; }

    bool IsCampUnlocked(int w, int s) const {
        if (w < 0 || w >= CAMPAIGN_WORLD_COUNT || s < 0 || s >= 4) return false;
        if (campAllUnlocked) return true;
        return (campUnlocked & (1u << (w * 4 + s))) != 0;
    }
    int TotalCampStars() const {
        int t = 0;
        for (int i = 0; i < CAMPAIGN_TOTAL_SUBS; ++i) {
            int v = CampStarRef(i);
            t += (v < 0 ? 0 : (v > 3 ? 3 : v));
        }
        return t;
    }
    int WorldCampStars(int w) const {
        if (w < 0 || w >= CAMPAIGN_WORLD_COUNT) return 0;
        int t = 0;
        for (int s = 0; s < 4; ++s) {
            int v = CampStarRef(w * 4 + s);
            t += (v < 0 ? 0 : (v > 3 ? 3 : v));
        }
        return t;
    }
    int UnlockedCampCount() const {
        int c = 0;
        for (int w = 0; w < CAMPAIGN_WORLD_COUNT; ++w) for (int s = 0; s < 4; ++s) if (IsCampUnlocked(w, s)) ++c;
        return c;
    }

    void SaveToDisk() const;
    static SaveData LoadFromDisk();
};

struct MenuResult { int action = 0; int modeArg = 0; }; // action: 0 none, 1 start mode, 4 quit
struct PauseResult { int action = 0; }; // 1 resume, 2 restart, 3 main menu, 4 toggle assist, 5 cycle shadow, 6 toggle mute

struct ToastMsg { std::string text; Color color; float t = 0.0f; float life = 2.2f; };

class UIManager {
public:
    Font font = {0};
    bool ok = false;
    std::vector<ToastMsg> toasts;

    float groupAlpha[5] = {0.85f, 0.85f, 0.85f, 0.85f, 0.85f};
    float groupX[5] = {0, 0, 0, 0, 0};
    bool groupInit = false;
    float discAlpha = 0.0f;

    void Init();
    void Unload();

    float Measure(const char* s, float size, float spacing = 1.0f) const;
    void Text(const char* s, Vector2 p, float size, Color c, bool shadow = true) const;
    void TextCenter(const char* s, float cx, float y, float size, Color c, bool shadow = true) const;
    void TextRight(const char* s, float rightX, float y, float size, Color c, bool shadow = true) const;

    void PushToast(const std::string& s, Color c);
    void UpdateAndDrawToasts(float dt, int W, int H);

    // 1:1 original bottom keycaps (with contextual highlight/reflow like f_0.5 -> f_25) + cheese sector charge pie
    void DrawBottomKeycaps(const Player& p, const PlayerInput& in, float dt, int W, int H);
    void DrawChargePie(const Camera3D& cam, const Player& p, int W, int H, float dt, bool forceShow = false, float forcePower = -1.0f);

    // Top HUD for non-classic modes (keeps classic pure like original video)
    void DrawModeHud(const Player& p, const Level& lv, float runTime, int W, int H);

    // Screens (draw over live 3D scene)
    MenuResult DrawMainMenu(float t, const SaveData& save, int selMode, bool kbActive, int W, int H);
    MenuResult DrawCampaignSelect(const SaveData& save, int world, int sub, float t, int W, int H);
    void DrawCampaignHud(const Level& lv, const Player& p, float runTime, int W, int H);
    void DrawPlayExtras(const Player& p, bool showFps, int fps, int quality, int W, int H);
    // v3.2: Time-attack countdown bar (mode 4), pursuit giant-wheel distance bar (mode 5)
    void DrawSpecialModeHud(int mode, float timeBank, float pursuitDist, const Player& pl, int W, int H);
    // v3.2: Mouse look/cursor mode badge (MMB switch), shield charges & glider fuel bars, ice-surface warning
    void DrawGearAndMouseBadge(const Player& p, bool mouseLookMode, int W, int H);
    PauseResult DrawCampaignWinScreen(const Player& p, float runTime, int world, int sub, bool newRecord, const char* unlockMsg, int kbSel, float winAnimT, int W, int H);
    PauseResult DrawPauseMenu(const SaveData& save, bool kbActive, int kbSel, int W, int H, bool campaign = false);
    PauseResult DrawWinScreen(const Player& p, float runTime, int mode, const SaveData& save, bool newRecord, int kbSel, int W, int H);
    void DrawPausedDim(int W, int H, float alpha);

    static const char* ModeTitle(int m);
    static const char* ModeSubtitle(int m);
    static const char* ModeDesc1(int m);
    static const char* ModeDesc2(int m);
};
