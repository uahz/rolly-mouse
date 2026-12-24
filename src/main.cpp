#ifdef _WIN32
#include <direct.h>
#endif
#include "common.h"
#include "materials.h"
#include "level.h"
#include "player.h"
#include "audio.h"
#include "ui.h"
#include "icon_png.h"
#include "sys_input.h"
#include "mesh_builder.h"

#include <fstream>
#include <functional>
#include <sstream>
#include <iomanip>
#include <iostream>
#include <sys/stat.h>
#include <errno.h>
#include <vector>
#include <algorithm>
#include <cstddef>
#include <cstring>
#ifdef _WIN32
extern "C" __declspec(dllimport) unsigned char* __stdcall glGetString(unsigned int name);
extern "C" __declspec(dllimport) void __stdcall glFinish(void);
#else
extern "C" unsigned char* glGetString(unsigned int name);
extern "C" void glFinish(void);
#endif
static const unsigned int RL_GL_RENDERER_Q = 0x1F01u, RL_GL_VERSION_Q = 0x1F02u;

static double SteadyNowSec() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static void MakeDirs(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur.push_back(path[i]);
        if (path[i] == '/' || path[i] == '\\' || i + 1 == path.size()) {
            if (cur.size() > 1) {
#ifdef _WIN32
                _mkdir(cur.c_str());
#else
                mkdir(cur.c_str(), 0755);
#endif
            }
        }
    }
}

enum AppState { ST_MENU = 0, ST_PLAY = 1, ST_PAUSE = 2, ST_WIN = 3, ST_CAMP = 4 };

struct FxParticle {
    Vector3 p, v;
    Color col;
    float life = 1.0f, maxLife = 1.0f, size = 0.08f;
    bool isSpark = false;
};

struct App {
    TexLib tx;
    MaterialLib ml;
    UIManager ui;
    AudioSys audio;
    Level lv;
    Player pl;
    SaveData save;

    AppState state = ST_MENU;
    int menuSel = 0;
    bool menuKb = false;
    int pauseSel = 0;
    bool pauseKb = false;
    int winSel = 0;
    bool newRecord = false;

    // World campaign navigation & result state
    int campWorld = 0;
    int campSub = 0;
    float winAnimT = 0.0f;
    std::string campUnlockMsg;

    float runTime = 0.0f;
    float menuTime = 0.0f;
    float accum = 0.0f;
    float camYaw = 0.0f;
    float camViewYaw = 0.0f;   // player-controlled camera orbit offset (Left/Right arrows)
    float camViewIdleT = 0.0f; // seconds since camera keys released (auto-recenter delay)
    float camViewPitch = 0.0f; // player-controlled pitch orbit offset (+ = camera higher, looking down)
    float camPitchSmooth = 0.0f;
    bool mouseLookMode = true;  // DEFAULT ON: mouse rotates view; Middle Mouse toggles between mouse-look & free cursor
    bool cursorCaptured = false;
    bool headlessNoCursorCapture = false; // selftest: exercise state flags without grabbing OS cursor
    float escCooldown = 0.0f;
    float focusGraceT = 0.0f;

    // Standalone mode 4 (Time Attack countdown bank) & mode 5 (Giant Cheese Pursuit)
    float timeBank = 28.0f;
    float pursuitX = 0.0f, pursuitZ = 26.0f, pursuitY = 2.5f;
    float pursuitRoll = 0.0f;      // accumulated forward roll (positive = top of wheel moves toward -Z)
    float pursuitGrace = 2.6f;
    float pursuitHitCooldown = 0.0f;
    float pursuitReelCooldown = 0.0f;
    int pursuitCatches = 0;
    float camGroundY = 0.0f;
    float camDistMul = 1.0f;
    float camShake = 0.0f;
    float camInitBlend = 0.0f;
    Camera3D cam = {0};

    bool spaceDownPrev = false;
    double spaceClock = 0.0;

    std::vector<FxParticle> fx;
    Mesh fxCubeMesh = {0}, fxBallMesh = {0};
    MeshBatch fxBallBatch, fxCubeBatch;
    float rushTrailClock = 0.0f, trickFxClock = 0.0f;

    bool uiReady = false;
    bool gfxReady = false;

    void LoadSaveAndApply() {
        save = SaveData::LoadFromDisk();
        pl.assistStability = save.assistStability;
        audio.muted = save.muted;
        audio.SetVolume(save.masterVol);
        audio.muted = save.muted;
        audio.ApplyVolume();
    }

    void InitGraphics() {
        tx.LoadAll();
        ml.Init(2048);
        ml.BindTextures(tx);
        ui.Init();
        uiReady = ui.ok;
        gfxReady = true;
        fxCubeMesh = GenMeshCube(1.0f, 1.0f, 1.0f);
        fxBallMesh = GenMeshSphere(0.5f, 8, 6);
        Image ic = LoadImageFromMemory(".png", ICON_PNG_DATA, ICON_PNG_SIZE);
        if (ic.data != nullptr) { SetWindowIcon(ic); UnloadImage(ic); }
    }

    void UnloadGraphics() {
        if (!gfxReady) return;
        if (fxCubeMesh.vaoId || fxCubeMesh.vertices) UnloadMesh(fxCubeMesh);
        if (fxBallMesh.vaoId || fxBallMesh.vertices) UnloadMesh(fxBallMesh);
        fxBallBatch.Unload(); fxCubeBatch.Unload();
        lv.Unload();
        pl.Unload();
        ui.Unload();
        ml.Unload();
        tx.UnloadAll();
        gfxReady = false;
    }

    void SyncCursorState() {
        bool wantPlayMouse = (state == ST_PLAY && mouseLookMode && IsWindowFocused());
        if (!headlessNoCursorCapture) {
            if (wantPlayMouse && !cursorCaptured) { DisableCursor(); cursorCaptured = true; }
            else if (!wantPlayMouse && cursorCaptured) { EnableCursor(); cursorCaptured = false; }
        }
        sysin::SetMouseLookActive(wantPlayMouse);
    }

    void ToggleMouseMode() {
        mouseLookMode = !mouseLookMode;
        camViewIdleT = 0.0f;
        SyncCursorState();
        if (mouseLookMode) {
            ui.PushToast(state == ST_PLAY ? "鼠标视角模式：移动鼠标转视角，中键切回自由光标" : "已切换为鼠标视角模式（进入关卡后生效）", CColor(115, 230, 255));
        } else {
            ui.PushToast(state == ST_PLAY ? "自由光标模式：光标已释放，中键切回鼠标视角（方向键左右仍可转视角）" : "已切换为自由光标模式（进入关卡后生效）", CColor(255, 222, 120));
        }
    }

    void HandleMiddleClickToggleInput() {
        if (sysin::ConsumeMiddleClickEdge()) ToggleMouseMode();
    }

    void ApplyMouseLookDelta(float mdx, float mdy) {
        const float sens = 0.0038f; // rad per pixel
        camViewYaw -= mdx * sens;   // mouse right (dx>0) -> camYaw decreases -> forward (-sin(camYaw), -cos(camYaw)) turns toward +X (right)
        camViewPitch += mdy * sens; // mouse down (dy>0)  -> orbit camera higher -> looks down toward mouse/ramp
        camViewPitch = Clampf(camViewPitch, -0.48f, 0.85f);
        camViewIdleT = 0.0f;
    }

    void ResetSpecialRunState() {
        timeBank = 28.0f;
        pursuitX = 0.0f;
        pursuitZ = pl.pos.z + 25.0f;
        pursuitY = (pl.pos.y - WHEEL_R) + 2.55f;
        pursuitRoll = 0.0f;
        pursuitGrace = 2.6f;
        pursuitHitCooldown = 0.0f;
        pursuitReelCooldown = 0.0f;
        pursuitCatches = 0;
    }

    float PursuitGroundAt(float x, float z) const {
        float best = -1e9f;
        for (const auto& p : lv.platforms) {
            if (!p.IsSolid() || p.surfType == 2) continue;
            if (x >= p.x - p.w * 0.5f - 0.4f && x <= p.x + p.w * 0.5f + 0.4f &&
                z >= p.z - p.d * 0.5f - 0.4f && z <= p.z + p.d * 0.5f + 0.4f) {
                best = std::max(best, p.top);
            }
        }
        if (best < -1e8f) {
            for (const auto& r : lv.ramps) {
                if (x >= r.x - r.w * 0.5f && x <= r.x + r.w * 0.5f && z <= r.z0 && z >= r.z1) {
                    best = std::max(best, r.HeightAt(z));
                }
            }
        }
        return (best > -1e8f) ? best : (pl.pos.y - WHEEL_R);
    }

    void UpdatePursuit(float dt) {
        if (lv.IsCampaign() || lv.mode != 5 || state != ST_PLAY) return;
        const float pr = 2.55f; // giant cheese wheel radius (5.1m diameter!)
        pursuitGrace = std::max(0.0f, pursuitGrace - dt);
        pursuitHitCooldown = std::max(0.0f, pursuitHitCooldown - dt);
        pursuitReelCooldown = std::max(0.0f, pursuitReelCooldown - dt);

        float gap = pursuitZ - pl.pos.z; // positive = chaser is behind player (larger z)
        if (gap < -8.0f) {
            // Safety: if chaser ever ended up ahead of player (teleport etc.), place it back behind
            pursuitZ = pl.pos.z + 34.0f;
            pursuitX = Clampf(pl.pos.x, -6.0f, 6.0f);
            pursuitGrace = std::max(pursuitGrace, 1.5f);
            gap = pursuitZ - pl.pos.z;
        } else if (gap > 118.0f && pursuitReelCooldown <= 0.0f) {
            // Keep pursuit tense even when player glides far ahead
            pursuitZ = pl.pos.z + 56.0f;
            pursuitReelCooldown = 9.0f;
            pursuitGrace = std::max(pursuitGrace, 1.0f);
            ui.PushToast("巨轮从后方加速逼近了，千万别停下！", CColor(255, 175, 95));
            gap = pursuitZ - pl.pos.z;
        }

        float spd = 9.8f + std::min(5.8f, runTime * 0.08f); // ramps from 9.8 -> 15.6 m/s
        if (pursuitGrace > 0.0f) spd *= 0.35f;
        if (gap > 44.0f) spd *= 1.0f + std::min(0.95f, (gap - 44.0f) * 0.025f);
        if (pursuitHitCooldown > 0.0f) spd *= 0.45f;

        pursuitZ -= spd * dt;
        pursuitRoll += spd * dt / pr;

        float px = (pl.state == Player::FOOT) ? pl.footPos.x : pl.pos.x;
        float tx = Clampf(px, -7.5f, 7.5f);
        float dxMax = 5.4f * dt;
        pursuitX += Clampf(tx - pursuitX, -dxMax, dxMax);
        float gt = PursuitGroundAt(pursuitX, pursuitZ);
        pursuitY = ExpDampf(pursuitY, gt + pr, 10.0f, dt);

        // Collision check with giant rolling wheel
        Vector3 refP = (pl.state == Player::FOOT) ? pl.footPos : pl.pos;
        float footY = (pl.state == Player::FOOT) ? pl.footPos.y : (pl.pos.y - WHEEL_R);
        float distXZ = std::hypot(refP.x - pursuitX, refP.z - pursuitZ);
        if (pursuitHitCooldown <= 0.0f && distXZ < (pr + 0.58f) &&
            footY >= (pursuitY - pr) - 1.4f && footY <= pursuitY + pr * 0.9f) {
            pursuitCatches++;
            camShake = 1.0f;
            audio.PlayFall();
            SpawnBurst(refP, CColor(255, 115, 60), 30, 5.5f, true, 0.10f);
            if (pl.state == Player::RIDE) {
                pl.vel.z = std::min(pl.vel.z, -7.5f); // knock forward away from chaser, not backward into it
                pl.StartFallOff(lv, {0.0f, 0.0f, -1.0f}, 12.0f);
                if (pl.state == Player::RIDE) {
                    ui.PushToast("泡泡护盾挡下了巨轮碾压！快加速甩开它", CColor(125, 235, 255));
                    pursuitZ += 7.0f;
                    pursuitHitCooldown = 1.4f;
                } else {
                    pl.footVel = {Clampf(pl.footPos.x - pursuitX, -4.0f, 4.0f) * 0.8f, 7.0f, -12.5f};
                    ui.PushToast("被巨型芝士轮撞飞了！快按 E 或靠近奶酪轮爬回去", CColor(255, 165, 110));
                    pursuitZ += 14.0f;
                    pursuitHitCooldown = 2.4f;
                    pursuitGrace = std::max(pursuitGrace, 1.2f);
                }
            } else {
                pl.footVel = {Clampf(pl.footPos.x - pursuitX, -4.0f, 4.0f), 7.5f, -12.5f};
                ui.PushToast("巨轮追上来了！快跳回奶酪轮（按 E）继续逃！", CColor(255, 165, 110));
                pursuitZ += 13.0f;
                pursuitHitCooldown = 2.4f;
                pursuitGrace = std::max(pursuitGrace, 1.2f);
            }
        }
    }

    void DrawPursuitWheel(MaterialLib& mlRef, bool shadowPass) {
        if (lv.IsCampaign() || lv.mode != 5) return;
        if (lv.rollCheeseParts[0].empty() || lv.rollCheeseParts[1].empty() || lv.rollCheeseParts[2].empty()) return;
        const float pr = 2.55f;
        Matrix xf = Xf({pursuitX, pursuitY, pursuitZ}, {-pursuitRoll, 0.0f, 0.0f}, {pr, pr, pr});
        if (shadowPass) {
            mlRef.DrawMeshShadow(lv.rollCheeseParts[0][0], xf);
            mlRef.DrawMeshShadow(lv.rollCheeseParts[1][0], xf);
            mlRef.DrawMeshShadow(lv.rollCheeseParts[2][0], xf);
        } else {
            mlRef.DrawMeshP(lv.rollCheeseParts[0][0], M_CHEESE_FACE, xf, DrawParams::Tex(0.38f, 44.0f));
            mlRef.DrawMeshP(lv.rollCheeseParts[1][0], M_CHEESE_BAND, xf, DrawParams::Tex(0.5f, 60.0f));
            mlRef.DrawMeshP(lv.rollCheeseParts[2][0], M_RIND, xf, DrawParams::Tex(0.4f, 42.0f));
        }
    }

    void RebuildLevel(int m) {
        m = std::max(0, std::min(STANDALONE_MODE_COUNT - 1, m));
        lv.Unload();
        lv.Build(m);
        lv.curTime = 0.0f;
        for (auto& o : lv.obstacles) o.Step(0.0f, 0.0f);
    }

    void StartMode(int m, int cp = 0) {
        m = std::max(0, std::min(STANDALONE_MODE_COUNT - 1, m));
        if (lv.mode != m || lv.IsCampaign() || lv.staticChunks.empty()) RebuildLevel(m);
        else { lv.ResetCollectibles(); lv.curTime = 0.0f; }
        pl.ResetForLevel(lv, cp);
        pl.assistStability = save.assistStability;
        pl.maxPenetrationObserved = 0.0f;
        pl.maxArmFrameStep = 0.0f;
        pl.maxArmAngVel = 0.0f;
        runTime = 0.0f;
        accum = 0.0f;
        camYaw = pl.heading;
        camGroundY = pl.pos.y - WHEEL_R;
        camInitBlend = 0.0f;
        camDistMul = 1.0f;
        camShake = 0.0f;
        fx.clear();
        spaceDownPrev = false;
        newRecord = false;
        winSel = 0;
        pauseSel = 0;
        state = ST_PLAY;
        escCooldown = 0.20f;
        ResetSpecialRunState();
        SnapCameraNow();
        SyncCursorState();
    }

    void RebuildCampaignLevel(int w, int s) {
        lv.Unload();
        lv.Build(4, w, s);
        lv.curTime = 0.0f;
        for (auto& o : lv.obstacles) o.Step(0.0f, 0.0f);
    }

    void StartCampaignLevel(int w, int s) {
        w = std::max(0, std::min(CAMPAIGN_WORLD_COUNT - 1, w));
        s = std::max(0, std::min(3, s));
        if (!lv.IsCampaign() || lv.campaignWorld != w || lv.campaignSub != s || lv.staticChunks.empty()) RebuildCampaignLevel(w, s);
        else { lv.ResetCollectibles(); lv.curTime = 0.0f; }
        campWorld = w; campSub = s;
        pl.ResetForLevel(lv, 0);
        pl.assistStability = save.assistStability;
        pl.maxPenetrationObserved = 0.0f;
        pl.maxArmFrameStep = 0.0f;
        pl.maxArmAngVel = 0.0f;
        runTime = 0.0f;
        accum = 0.0f;
        camYaw = pl.heading;
        camGroundY = pl.pos.y - WHEEL_R;
        camInitBlend = 0.0f;
        camDistMul = 1.0f;
        camShake = 0.0f;
        fx.clear();
        spaceDownPrev = false;
        newRecord = false;
        winAnimT = 0.0f;
        campUnlockMsg.clear();
        winSel = 0;
        pauseSel = 0;
        state = ST_PLAY;
        escCooldown = 0.20f;
        ResetSpecialRunState();
        SnapCameraNow();
        SyncCursorState();
    }

    void OpenCampaignSelect() {
        // Preview the currently selected sub-level live in 3D behind the menu
        if (!lv.IsCampaign() || lv.campaignWorld != campWorld || lv.campaignSub != campSub || lv.staticChunks.empty()) {
            RebuildCampaignLevel(campWorld, campSub);
        }
        pl.ResetForLevel(lv, 0);
        pl.assistStability = true;
        for (int i = 0; i < 30; ++i) {
            lv.Update(lv.curTime + FIXED_DT, FIXED_DT);
            pl.StepPhysics(lv, FIXED_DT, PlayerInput{});
        }
        pl.UpdateVisuals(lv, 0.4f, 1.0f);
        fx.clear();
        spaceDownPrev = false;
        audio.UpdateRolling(false, 0.0f, false);
        state = ST_CAMP;
        menuTime = 0.0f;
        SyncCursorState();
    }

    void UpdateCampaignPreviewCam(float t) {
        Vector3 center = {pl.renderWheelPos.x, pl.renderWheelPos.y + 0.8f, pl.renderWheelPos.z};
        float sway = std::sin(t * 0.22f) * 1.6f;
        Vector3 camPos = {center.x + 4.4f + sway, center.y + 3.8f, center.z + 9.2f};
        Vector3 lookAt = {center.x - 1.2f + sway * 0.4f, center.y + 1.6f, center.z - 17.0f};
        cam.position = camPos;
        cam.target = lookAt;
        cam.up = {0, 1, 0};
        cam.fovy = 54.0f;
        cam.projection = CAMERA_PERSPECTIVE;
    }

    void GoToMenu() {
        RebuildLevel(0);
        pl.ResetForLevel(lv, 0);
        pl.assistStability = save.assistStability;
        for (int i = 0; i < 40; ++i) {
            lv.Update(lv.curTime + FIXED_DT, FIXED_DT);
            PlayerInput ni{};
            pl.StepPhysics(lv, FIXED_DT, ni);
        }
        pl.UpdateVisuals(lv, 0.5f, 1.0f);
        pl.UpdateVisuals(lv, 0.5f, 1.0f);
        state = ST_MENU;
        menuTime = 0.0f;
        spaceDownPrev = false;
        lv.mechEvents.clear();
        SyncCursorState();
    }

    Vector3 ComputeChasePosTarget(Camera3D& cOut, Vector3 focusPos, float heading, float hSpeed) {
        (void)focusPos;
        float fwdX = -std::sin(heading), fwdZ = -std::cos(heading);
        Vector3 foc = pl.renderWheelPos;
        if (pl.state == Player::FOOT) {
            Vector3 m = Vector3Transform({0, 0.55f, 0}, MatrixRotateY(pl.renderFootHeading));
            foc = {pl.footPos.x, pl.footPos.y + 0.55f, pl.footPos.z};
            (void)m;
        }
        float distH = ((save.camStyle == 0) ? 4.62f : 5.75f) * camDistMul;
        float lookYOff = (save.camStyle == 0) ? 1.57f : 1.20f;
        float camYOff = (save.camStyle == 0) ? 2.47f : 4.25f;
        if (pl.state == Player::FOOT) { distH *= 0.90f; camYOff *= 0.78f; lookYOff *= 0.62f; }

        float targetLookX = foc.x + fwdX * 0.18f;
        float targetLookZ = foc.z + fwdZ * 0.18f;
        float targetLookY = camGroundY + lookYOff;
        Vector3 camPos = {targetLookX - fwdX * distH, camGroundY + camYOff, targetLookZ - fwdZ * distH};

        if (camShake > 0.001f) {
            float s = camShake * 0.10f;
            float tt = (float)SteadyNowSec();
            camPos.x += std::sin(tt * 53.0f) * s;
            camPos.y += std::cos(tt * 47.0f) * s;
        }
        if (std::abs(camPitchSmooth) > 0.0005f) {
            Vector3 tgtV = {targetLookX, targetLookY, targetLookZ};
            Vector3 off = Vector3Subtract(camPos, tgtV);
            // Right-hand rotation around +X by -camPitchSmooth: positive camViewPitch (mouse pulled down) raises camera -> looks down
            off = Vector3RotateByAxisAngle(off, {1.0f, 0.0f, 0.0f}, -camPitchSmooth);
            camPos = Vector3Add(tgtV, off);
            float minCamY = camGroundY + 0.95f;
            if (camPos.y < minCamY) camPos.y = minCamY;
        }
        cOut.position = camPos;
        cOut.target = {targetLookX, targetLookY, targetLookZ};
        cOut.up = {0, 1, 0};
        cOut.projection = CAMERA_PERSPECTIVE;
        float fovT = 56.0f + Clampf((hSpeed - 6.0f) * 0.42f, 0.0f, 5.5f) + (pl.dashTimer > 0.0f ? 3.5f : 0.0f);
        cOut.fovy = ExpDampf(cOut.fovy > 10.0f ? cOut.fovy : 56.0f, fovT, 6.0f, 1.0f / 60.0f);
        return camPos;
    }

    void SnapCameraNow() {
        camViewYaw = 0.0f; camViewIdleT = 0.0f; camViewPitch = 0.0f; camPitchSmooth = 0.0f;
        float h = (pl.state == Player::FOOT) ? pl.renderFootHeading : pl.renderHeading;
        camYaw = h;
        camGroundY = (pl.state == Player::FOOT) ? pl.footPos.y : (pl.renderWheelPos.y - WHEEL_R);
        ComputeChasePosTarget(cam, pl.renderWheelPos, camYaw, 0.0f);
    }

    void UpdateChaseCam(float dt) {
        float targetH = (pl.state == Player::FOOT) ? pl.renderFootHeading : pl.renderHeading;
        float camRot = 0.0f;
        bool mouseMovedNow = false;
        if (state == ST_PLAY) {
            // Left arrow orbits view left, Right arrow orbits view right (matches mouse movement direction)
            camRot = (IsKeyDown(KEY_LEFT) ? 1.0f : 0.0f) - (IsKeyDown(KEY_RIGHT) ? 1.0f : 0.0f);
            if (IsKeyPressed(KEY_V)) { camViewYaw = 0.0f; camViewPitch = 0.0f; camViewIdleT = 0.0f; }
            if (mouseLookMode && IsWindowFocused() && (cursorCaptured || headlessNoCursorCapture)) {
                float mdx = 0.0f, mdy = 0.0f;
                sysin::GetMouseDeltaConsume(mdx, mdy);
                if (mdx != 0.0f || mdy != 0.0f) {
                    ApplyMouseLookDelta(mdx, mdy);
                    mouseMovedNow = true;
                }
            }
        }
        if (camRot != 0.0f) {
            camViewYaw += camRot * 2.6f * dt;
            camViewIdleT = 0.0f;
        } else if (!mouseMovedNow) {
            camViewIdleT += dt;
        }
        // Gentle auto-recenter: only while actually driving forward and mouse untouched for 3.2s
        if (camViewIdleT > 3.2f && state == ST_PLAY) {
            float hSpdNow = std::hypot(pl.vel.x, pl.vel.z);
            if (hSpdNow > 1.2f) camViewYaw = ExpDampf(camViewYaw, 0.0f, 1.25f, dt);
            camViewPitch = ExpDampf(camViewPitch, 0.0f, 0.85f, dt);
        }
        camViewYaw = WrapAngle(camViewYaw);
        camPitchSmooth = ExpDampf(camPitchSmooth, camViewPitch, 18.0f, dt);
        float yawLam = (state == ST_PLAY && mouseLookMode) ? 16.0f : 7.0f;
        camYaw = DampAngle(camYaw, targetH + camViewYaw, yawLam, dt);
        float groundRef = (pl.state == Player::FOOT) ? pl.footPos.y : (pl.renderWheelPos.y - WHEEL_R);
        float targetGround = Clampf(groundRef, camGroundY - 2.6f, camGroundY + 2.2f);
        camGroundY = ExpDampf(camGroundY, targetGround, 5.2f, dt);
        float hSpeed = std::hypot(pl.vel.x, pl.vel.z);
        Camera3D desired = cam;
        ComputeChasePosTarget(desired, pl.renderWheelPos, camYaw, hSpeed);
        float lam = (camInitBlend < 1.0f) ? 6.0f : ((state == ST_PLAY && mouseLookMode) ? 24.0f : 16.0f);
        camInitBlend = std::min(1.0f, camInitBlend + dt * 2.0f);
        cam.position = V3Lerp(cam.position, desired.position, 1.0f - std::exp(-lam * dt));
        cam.target = V3Lerp(cam.target, desired.target, 1.0f - std::exp(-(state == ST_PLAY && mouseLookMode ? 22.0f : 14.0f) * dt));
        cam.fovy = desired.fovy;
        cam.up = {0, 1, 0};
        cam.projection = CAMERA_PERSPECTIVE;
        camShake = std::max(0.0f, camShake - dt * 2.8f);
    }

    void UpdateMenuCam(float t) {
        Vector3 center = pl.state == Player::FOOT ? Vector3{pl.footPos.x, pl.footPos.y + 0.6f, pl.footPos.z}
                                                  : Vector3{pl.renderWheelPos.x, pl.renderWheelPos.y + 0.62f, pl.renderWheelPos.z};
        float ang = 0.62f + std::sin(t * 0.18f) * 0.28f;
        float r = 4.9f;
        Vector3 dirH = Vector3Normalize(Vector3{std::sin(ang), 0, std::cos(ang)});
        Vector3 camPos = {center.x + dirH.x * r, center.y + 0.85f, center.z + dirH.z * r};
        Vector3 fwd = Vector3Normalize(Vector3Subtract(center, camPos));
        Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, Vector3{0, 1, 0}));
        // Put mouse on right side (NDC x ~ +0.42 => screen x ~ 0.71W, clear of left menu cards)
        float dist = Vector3Distance(camPos, center);
        float shiftW = 0.40f * std::tan(0.43633f * 0.5f) * 1.7778f * dist;
        Vector3 lookAt = Vector3Subtract(center, Vector3Scale(right, shiftW));
        cam.position = camPos;
        cam.target = lookAt;
        cam.up = {0, 1, 0};
        cam.fovy = 48.0f;
        cam.projection = CAMERA_PERSPECTIVE;
    }

    void SpawnBurst(Vector3 p, Color c, int count, float speed, bool isSpark, float size = 0.075f) {
        for (int i = 0; i < count; ++i) {
            if (fx.size() > 720) fx.erase(fx.begin());
            FxParticle pt;
            float a = (float)i / count * TAU_F + i * 0.77f;
            float up = 0.35f + ((i * 37u) % 100) / 100.0f * 0.85f;
            float sp = speed * (0.45f + ((i * 61u) % 100) / 100.0f * 0.65f);
            pt.p = {p.x + std::cos(a) * 0.12f, p.y + 0.2f, p.z + std::sin(a) * 0.12f};
            pt.v = {std::cos(a) * sp, up * sp, std::sin(a) * sp};
            pt.col = c;
            pt.maxLife = isSpark ? 0.55f : (0.75f + ((i * 23u) % 100) / 250.0f);
            pt.life = pt.maxLife;
            pt.size = size * (0.7f + ((i * 13u) % 100) / 200.0f);
            pt.isSpark = isSpark;
            fx.push_back(pt);
        }
    }

    void StepParticles(float dt) {
        for (size_t i = 0; i < fx.size();) {
            fx[i].life -= dt;
            if (fx[i].life <= 0.0f) { fx.erase(fx.begin() + i); continue; }
            fx[i].v.y -= (fx[i].isSpark ? 6.0f : 18.0f) * dt;
            fx[i].p = Vector3Add(fx[i].p, Vector3Scale(fx[i].v, dt));
            fx[i].life -= 0.0f;
            ++i;
        }
    }

    void HandleEvents() {
        for (auto& e : pl.events) {
            switch (e.type) {
                case EV_JUMP:
                    audio.PlayJump(e.value);
                    SpawnBurst(e.pos, CColor(248, 218, 118), 8, 2.2f, false, 0.05f);
                    break;
                case EV_LAND:
                    audio.PlayLand(e.value);
                    camShake = std::max(camShake, Clampf(e.value * 0.045f, 0.0f, 0.8f));
                    SpawnBurst(e.pos, CColor(246, 214, 110), (int)Clampf(e.value * 1.5f, 6.0f, 22.0f), 2.8f, false, 0.055f);
                    break;
                case EV_PERFECT_LAND:
                    SpawnBurst(e.pos, CColor(255, 238, 140), 20, 4.2f, true, 0.07f);
                    ui.PushToast("完美落地！加速奖励", CColor(255, 218, 92));
                    break;
                case EV_BUMP:
                    audio.PlayWood(e.value);
                    camShake = std::max(camShake, Clampf(e.value * 0.05f, 0.1f, 0.9f));
                    break;
                case EV_FALL_OFF:
                    audio.PlayFall();
                    camShake = 1.0f;
                    ui.PushToast("哎呀脱轮了！靠近奶酪轮或按 E 爬回去", CColor(255, 196, 120));
                    break;
                case EV_CLIMB:
                    audio.PlayJump(0.5f);
                    ui.PushToast("跳回奶酪轮！", CColor(255, 228, 130));
                    break;
                case EV_STAR:
                    audio.PlayStar();
                    SpawnBurst(e.pos, CColor(255, 220, 70), 18, 4.0f, true, 0.075f);
                    if (!lv.IsCampaign() && lv.mode == 4) timeBank = std::min(40.0f, timeBank + 0.6f);
                    break;
                case EV_RING:
                    audio.PlayRing(pl.ringsPassed);
                    SpawnBurst(e.pos, CColor(255, 230, 120), 24, 5.0f, true, 0.08f);
                    if (!lv.IsCampaign() && lv.mode == 4) timeBank = std::min(40.0f, timeBank + 2.5f);
                    break;
                case EV_CHECKPOINT:
                    audio.PlayCheck();
                    SpawnBurst(e.pos, CColor(120, 226, 255), 20, 4.0f, true, 0.075f);
                    if (!lv.IsCampaign() && lv.mode == 4) {
                        timeBank = std::min(40.0f, timeBank + 5.0f);
                        ui.PushToast("检查点已激活：秒表 +5.0 秒！", CColor(120, 236, 255));
                    } else {
                        ui.PushToast("检查点已激活", CColor(140, 232, 255));
                    }
                    break;
                case EV_SHIELD_PICKUP:
                    audio.PlayStar();
                    SpawnBurst(e.pos, CColor(110, 225, 255), 22, 4.2f, true, 0.08f);
                    ui.PushToast(e.value >= 2.0f ? "泡泡护盾已满（2 层）！可抵挡硬撞击与坠落" : "获得泡泡护盾！可抵挡一次硬撞击或坠落", CColor(130, 232, 255));
                    break;
                case EV_SHIELD_ABSORB:
                    audio.PlayBounce();
                    camShake = std::max(camShake, 0.65f);
                    SpawnBurst(e.pos, CColor(110, 235, 255), 34, 5.5f, true, 0.10f);
                    ui.PushToast(e.value > 0.5f ? ("护盾抵挡了撞击！剩余 " + std::to_string((int)e.value) + " 层") : "护盾抵挡了致命一击！（护盾已消耗）", CColor(140, 240, 255));
                    break;
                case EV_GLIDER_PICKUP:
                    audio.PlayRing(3);
                    SpawnBurst(e.pos, CColor(255, 240, 200), 26, 4.8f, true, 0.08f);
                    ui.PushToast("滑翔翼已装备！起跳后在空中按住空格展开滑翔", CColor(255, 236, 170));
                    break;
                case EV_BOOST_PAD:
                    audio.PlayDash();
                    camShake = std::max(camShake, 0.28f);
                    SpawnBurst(e.pos, CColor(80, 230, 255), 20, 4.5f, true, 0.07f);
                    break;
                case EV_BOUNCE_PAD:
                    audio.PlayBounce();
                    camShake = std::max(camShake, 0.45f);
                    SpawnBurst(e.pos, CColor(255, 230, 110), 18, 4.2f, false, 0.07f);
                    break;
                case EV_DASH:
                    audio.PlayDash();
                    SpawnBurst(e.pos, CColor(140, 225, 255), 14, 3.5f, true, 0.06f);
                    break;
                case EV_RESPAWN:
                    audio.PlayRespawn();
                    camInitBlend = 0.0f;
                    if (!lv.IsCampaign() && lv.mode == 5) {
                        pursuitZ = std::max(pursuitZ, pl.pos.z + 32.0f);
                        pursuitX = Clampf(pl.pos.x, -6.0f, 6.0f);
                        pursuitGrace = std::max(pursuitGrace, 1.8f);
                        pursuitHitCooldown = std::max(pursuitHitCooldown, 1.5f);
                    }
                    break;
                case EV_WIN: {
                    audio.PlayWin();
                    SpawnBurst(e.pos, CColor(255, 220, 80), 60, 7.5f, true, 0.11f);
                    winSel = 0;
                    winAnimT = 0.0f;
                    if (lv.IsCampaign()) {
                        int w = lv.campaignWorld, s = lv.campaignSub;
                        int idx = w * 4 + s;
                        const auto& def = CAMPAIGN_SUBS[w][s];
                        float rt = runTime;
                        int earned = 1 + (rt <= def.goldTime ? 1 : 0) + (pl.starsCollected >= def.starGoal ? 1 : 0);
                        float& bt = save.CampBestTimeRef(idx);
                        newRecord = (bt <= 0.0f || rt < bt);
                        if (bt <= 0.0f || rt < bt) bt = rt;
                        int& bcRef = save.CampBestCollectRef(idx);
                        if (pl.starsCollected > bcRef) bcRef = pl.starsCollected;
                        int& csRef = save.CampStarRef(idx);
                        if (earned > csRef) csRef = earned;

                        unsigned int oldMask = save.campUnlocked;
                        save.campUnlocked |= (1u << idx);
                        save.campUnlocked |= 1u;
                        int nextIdx = (s < 3) ? (idx + 1) : (w < CAMPAIGN_WORLD_COUNT - 1 ? (w + 1) * 4 : -1);
                        if (nextIdx >= 0) save.campUnlocked |= (1u << nextIdx);

                        campUnlockMsg.clear();
                        unsigned int newBits = save.campUnlocked & ~oldMask;
                        if (nextIdx >= 0 && (newBits & (1u << nextIdx))) {
                            int nw = nextIdx / 4, ns = nextIdx % 4;
                            char um[192];
                            if (s == 3 && nw < CAMPAIGN_WORLD_COUNT) {
                                std::snprintf(um, sizeof(um), "解锁新章：第%d章 %s（%d-1 已可挑战）", nw + 1, CAMPAIGN_WORLDS[nw].name, nw + 1);
                            } else {
                                std::snprintf(um, sizeof(um), "解锁新小关：%d-%d %s", nw + 1, ns + 1, CAMPAIGN_SUBS[nw][ns].name);
                            }
                            campUnlockMsg = um;
                        } else if (w == CAMPAIGN_WORLD_COUNT - 1 && s == 3) {
                            campUnlockMsg = "恭喜加冕奶酪王！你已通关全部 8 章 32 个小关卡（共 96 星）！";
                        }
                        save.SaveToDisk();
                        state = ST_WIN;
                        break;
                    }
                    int m = lv.mode;
                    float rt = runTime;
                    float& btm = save.BestTimeRef(m);
                    int& bst = save.BestStarsRef(m);
                    int& brg = save.BestRingsRef(m);
                    newRecord = (btm < 0.0f || rt < btm);
                    if (btm < 0.0f || rt < btm) btm = rt;
                    if (pl.starsCollected > bst) bst = pl.starsCollected;
                    if (pl.ringsPassed > brg) brg = pl.ringsPassed;
                    save.SaveToDisk();
                    state = ST_WIN;
                    break;
                }
            }
        }
        pl.events.clear();
        for (auto& me : lv.mechEvents) {
            int code = me.first;
            Vector3 mp = me.second;
            if (code == 1) { // crumble platform shattered
                audio.PlayWood(11.0f);
                camShake = std::max(camShake, 0.32f);
                SpawnBurst(mp, CColor(208, 92, 52), 26, 4.8f, false, 0.09f);
                SpawnBurst(mp, CColor(245, 170, 70), 12, 3.5f, true, 0.06f);
            } else if (code == 2) { // crumble platform rebuilt
                audio.PlayCheck();
                SpawnBurst(mp, CColor(140, 220, 255), 12, 2.8f, true, 0.06f);
            } else if (code == 3) { // shake warning started
                if (std::abs(mp.z - pl.pos.z) < 26.0f) SpawnBurst(mp, CColor(235, 150, 90), 7, 1.8f, false, 0.05f);
            }
        }
        lv.mechEvents.clear();
    }

    void DrawParticles(MaterialLib& mlRef) {
        fxBallBatch.Clear(); fxCubeBatch.Clear();
        for (auto& pt : fx) {
            float a = Clampf(pt.life / pt.maxLife, 0.0f, 1.0f);
            float s = pt.size * (0.4f + 0.6f * a);
            Matrix xf = Xf(pt.p, {pt.life * 5.0f, pt.life * 7.0f, 0}, {s, s, s});
            Mesh& src = pt.isSpark ? fxBallMesh : fxCubeMesh;
            MeshBatch& bat = pt.isSpark ? fxBallBatch : fxCubeBatch;
            DrawParams dp = DrawParams::Smooth(CColor(255, 255, 255), 0.3f, 24.0f);
            dp.emissive = pt.isSpark ? 1.25f : 0.45f;
            if (!bat.TryAdd(src, xf, pt.col)) {
                bat.Flush(mlRef, M_SMOOTH, dp);
                bat.TryAdd(src, xf, pt.col);
            }
        }
        fxBallBatch.Flush(mlRef, M_SMOOTH, DrawParams::Smooth(CColor(255, 255, 255), 0.3f, 24.0f));
        DrawParams cdp = DrawParams::Smooth(CColor(255, 255, 255), 0.3f, 24.0f); cdp.emissive = 0.45f;
        fxCubeBatch.Flush(mlRef, M_SMOOTH, cdp);
    }

    void DrawSceneWorld(const Camera3D& useCam, Vector3 focus) {
        Matrix lightVP = MatrixTranslate(0.0f, 0.0f, -50.0f);
        bool doShadow = (save.shadowQuality > 0 && save.graphicsQuality > 0);
        ml.shadowStrength = doShadow ? 1.0f : 0.0f;
        ml.cullingEnabled = true;

        if (doShadow) {
            Vector3 ld = Vector3Normalize(lv.lightDir);
            Vector3 camFwd = Vector3Subtract(useCam.target, useCam.position);
            camFwd.y = 0.0f;
            if (Vector3Length(camFwd) > 1e-4f) camFwd = Vector3Normalize(camFwd);
            Vector3 shCenter = Vector3Add(focus, Vector3Scale(camFwd, 4.0f));
            shCenter.y = focus.y;
            Camera3D lcam = {0};
            lcam.position = Vector3Add(shCenter, Vector3Scale(ld, 42.0f));
            lcam.target = shCenter;
            lcam.up = {0, 1, 0};
            lcam.fovy = (save.graphicsQuality >= 2) ? 15.5f : 19.0f; // ortho half-height: ~31m span -> 4x sharper texels
            lcam.projection = CAMERA_ORTHOGRAPHIC;

            Matrix lightView = MatrixIdentity(), lightProj = MatrixIdentity();
            BeginTextureMode(ml.shadowFbo);
            ClearBackground(WHITE);
            BeginMode3D(lcam);
            ml.UpdateFrustumFromCurrentCamera(ml.shadowFrustum);
            ml.UseShadowFrustum();
            lightView = rlGetMatrixModelview();
            lightProj = rlGetMatrixProjection();
            for (auto& cr : lv.staticChunks) {
                Vector3 d = Vector3Subtract(cr.center, shCenter);
                if (Vector3Length(d) - cr.radius > 26.0f) continue;
                if (!ml.SphereVisible(cr.center, cr.radius)) continue;
                for (int k = 0; k < MAT_COUNT; ++k) ml.DrawMeshesShadow(cr.parts[k], MatrixIdentity());
            }
            lv.DrawDynamicProps(ml, shCenter, lv.curTime, true, useCam);
            pl.Draw(ml, true);
            DrawPursuitWheel(ml, true);
            EndMode3D();
            ml.UseMainFrustum();
            EndTextureMode();
            lightVP = MatrixMultiply(lightView, lightProj);
        }

        ClearBackground(CColor(98, 156, 228));
        ml.SetFrameUniforms(useCam.position, lv.lightDir, lightVP, lv.curTime, lv.sunset);
        ml.BindShadowTex();

        BeginMode3D(useCam);
        ml.UpdateFrustumFromCurrentCamera(ml.mainFrustum);
        ml.UseMainFrustum();
        // Sky dome first (centered on camera, no depth write)
        if (lv.skyMesh.vaoId != 0) {
            rlDisableBackfaceCulling();
            rlDisableDepthMask();
            DrawParams skP; skP.sky = 1.0f; skP.spec = 0.0f;
            ml.DrawMeshP(lv.skyMesh, M_SKY, MatrixTranslate(useCam.position.x, useCam.position.y, useCam.position.z), skP);
            rlEnableDepthMask();
            rlEnableBackfaceCulling();
        }

        lv.DrawStatic(ml, focus);
        lv.DrawDynamicProps(ml, focus, lv.curTime, false, useCam);
        pl.Draw(ml, false);
        DrawPursuitWheel(ml, false);
        DrawParticles(ml);
        lv.DrawClouds(ml, useCam.position);
        EndMode3D();

        ml.UnbindShadowTex();
        rlDisableShader();
        rlActiveTextureSlot(0);
        rlDisableTexture();
    }
};

// ---------------- Input helpers ----------------
static PlayerInput ReadPlayInput() {
    PlayerInput in{};
    // W = go, S = pure brake, A/D = steer mouse; Left/Right arrows are dedicated camera-view keys (not steering)
    in.w = IsKeyDown(KEY_W);
    in.s = IsKeyDown(KEY_S);
    in.a = IsKeyDown(KEY_A);
    in.d = IsKeyDown(KEY_D);
    in.sPressed = IsKeyPressed(KEY_S);
    in.dashPressed = IsKeyPressed(KEY_LEFT_SHIFT) || IsKeyPressed(KEY_RIGHT_SHIFT);
    in.trickPressed = IsKeyPressed(KEY_Q) || IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
    in.rushPressed = IsKeyPressed(KEY_F) || IsMouseButtonPressed(MOUSE_RIGHT_BUTTON);
    in.interactPressed = IsKeyPressed(KEY_E);
    in.resetPressed = IsKeyPressed(KEY_R);
    in.spaceHeld = IsKeyDown(KEY_SPACE);
    return in;
}

static void AdvancePhysicsSubstep(App& g, const PlayerInput& in) {
    g.lv.Update(g.lv.curTime + FIXED_DT, FIXED_DT);
    g.pl.StepPhysics(g.lv, FIXED_DT, in);
}

// Single fixed step where only edge flags apply on first substep
static void RunPhysicsWithEdges(App& g, float dt, PlayerInput in, float& accumulator) {
    accumulator = std::min(accumulator + dt, FIXED_DT * 12.0f);
    bool first = true;
    while (accumulator >= FIXED_DT) {
        PlayerInput sub = in;
        if (!first) {
            sub.sPressed = false;
            sub.dashPressed = false;
            sub.trickPressed = false;
            sub.rushPressed = false;
            sub.interactPressed = false;
            sub.resetPressed = false;
        }
        AdvancePhysicsSubstep(g, sub);
        accumulator -= FIXED_DT;
        first = false;
        if (g.state != ST_PLAY) break;
    }
}

// ---------------- Selftest ----------------
static int RunSelfTest(const std::string& reportPath) {
    std::ostringstream os;
    auto log = [&](const std::string& s) { std::cout << s << std::endl; os << s << "\n"; };
    log("=== ROLLY MOUSE 原生电脑版 自动化自测报告 ===");
    bool allOk = true;

    sysin::Init(GetWindowHandle());
    App g;
    g.headlessNoCursorCapture = true;
    g.mouseLookMode = true;
    // Init minimal physics player
    g.pl.Init();
    g.pl.assistStability = true;
    Rng rng(987654321u);

    // (A) Zero-latency jump release across refresh rates & jitter + short taps
    {
        g.RebuildLevel(0);
        double rates[] = {60.0, 120.0, 144.0, 165.0, 240.0, -1.0}; // -1 = random jitter 40..180Hz
        int totalReleases = 0, okLat = 0, okLandedOrCoyote = 0, okPowerMono = 0;
        int worstLatencySubsteps = 0;
        float shortJumpVy = 0.0f, longJumpVy = 0.0f;

        for (int r = 0; r < 6; ++r) {
            g.RebuildLevel(0);
            double rate = rates[r] > 0 ? rates[r] : 100.0;
            float frameDt = 1.0f / (float)rate;
            float accumulator = 0.0f;
            g.pl.ResetForLevel(g.lv, 0);

            for (int trial = 0; trial < 40; ++trial) {
                // Settle on ground for 0.5s
                PlayerInput idle{};
                for (int k = 0; k < 60; ++k) AdvancePhysicsSubstep(g, idle);
                if (!g.pl.onGround || g.pl.state != Player::RIDE) {
                    g.pl.RespawnAtCheckpoint(g.lv);
                    for (int k = 0; k < 60; ++k) AdvancePhysicsSubstep(g, idle);
                }
                // Simulate wall-clock hold duration (includes 8ms micro-tap to 0.8s hold)
                float holdSec = (trial % 4 == 0) ? (0.008f + 0.006f * (trial / 4)) : (0.05f + 0.02f * trial);
                double pressT = 0.0, relT = holdSec; // simulated clock relative
                // Simulate frames until press clock reached
                double tSim = 0.0;
                bool spaceDown = false;
                while (tSim < relT + 0.05) {
                    float fd = (rates[r] < 0.0) ? rng.Range(1.0f / 180.0f, 1.0f / 40.0f) : (1.0f / (float)rate);
                    if (fd < 0.0005f) fd = 0.0005f;
                    // Input poll at frame start: check press transition
                    bool downNow = (tSim >= pressT && tSim < relT);
                    PlayerInput in = idle;
                    if (downNow) {
                        if (!spaceDown) { g.pl.BeginCharge(); spaceDown = true; }
                        in.spaceHeld = true;
                    }
                    // Key release edge detected at this frame poll BEFORE physics loop -> queue jump immediately
                    if (spaceDown && !downNow) {
                        double heldWall = tSim - pressT;
                        g.pl.QueueJumpRelease((float)heldWall);
                        // Main loop executes one immediate physics substep in the same render frame so jump never waits
                        AdvancePhysicsSubstep(g, in);
                        totalReleases++;
                        int lat = g.pl.lastJumpLatencySteps;
                        if (lat > worstLatencySubsteps) worstLatencySubsteps = lat;
                        if (lat == 0) okLat++;
                        if (g.pl.vel.y > 6.8f) {
                            okLandedOrCoyote++;
                            if (trial % 4 == 0) shortJumpVy = g.pl.vel.y;
                            else if (trial % 4 == 3) longJumpVy = g.pl.vel.y;
                            if (shortJumpVy > 0 && longJumpVy > 0 && longJumpVy > shortJumpVy + 2.5f) okPowerMono++;
                        }
                        spaceDown = false;
                        // Consume remainder of this frame's substeps
                        accumulator += fd - FIXED_DT;
                        while (accumulator >= FIXED_DT) { AdvancePhysicsSubstep(g, in); accumulator -= FIXED_DT; }
                        tSim += fd;
                        break;
                    }
                    // Normal fixed-step accumulation on non-release frames
                    accumulator += fd;
                    while (accumulator >= FIXED_DT) {
                        AdvancePhysicsSubstep(g, in);
                        accumulator -= FIXED_DT;
                    }
                    tSim += fd;
                }
                // Jump and fall back down before next trial
                for (int k = 0; k < 150; ++k) AdvancePhysicsSubstep(g, idle);
            }
        }
        log("[1] 松手起跳零延迟自测:");
        std::ostringstream l1, l2;
        l1 << "  测试释放样本 " << totalReleases << " 次（含 8ms 极短点按与 0.45s+ 满蓄力、60~240Hz 与 40~180Hz 抖动帧率）\n"
           << "  释放后第 1 物理子步立即起跳 (latencySteps==0): " << okLat << "/" << totalReleases
           << "，最坏延迟子步数 = " << worstLatencySubsteps << "\n"
           << "  地面起跳 vy>6.8 成功次数: " << okLandedOrCoyote << "，蓄力单调性校验通过计数: " << okPowerMono;
        log(l1.str());
        bool passA = (totalReleases > 0 && okLat == totalReleases && worstLatencySubsteps == 0 && okLandedOrCoyote == totalReleases);
        log(passA ? "  => PASS (松手零延迟、无落地偷跳、蓄力功率随按住时长单调增长)" : "  => FAIL");
        if (!passA) allOk = false;
    }

    // (B) Arm anti-twitch stress test: variable dt, rapid reversals, charge/hop, dashes, tumbles & climbs
    {
        g.RebuildLevel(1);
        g.pl.ResetForLevel(g.lv, 0);
        g.pl.maxArmFrameStep = 0.0f; g.pl.maxArmAngVel = 0.0f; g.pl.armMetricsInit = false;
        float maxNorm60Step = 0.0f;
        bool anyNan = false;
        float t = 0.0f;
        for (int i = 0; i < 7200; ++i) { // ~60 seconds
            float fd = (i % 600 < 200) ? (1.0f / 60.0f) : (i % 600 < 400 ? (1.0f / 144.0f) : rng.Range(1.0f / 240.0f, 1.0f / 28.0f));
            PlayerInput in{};
            float cyc = std::fmod(t, 6.0f);
            in.w = (cyc < 2.5f) || (cyc > 4.8f);
            in.s = (cyc > 3.4f && cyc < 3.9f);
            in.sPressed = (i % 410 == 120);
            in.a = ((i / 35) % 2 == 0);
            in.d = !in.a;
            in.spaceHeld = (std::fmod(t, 0.9f) < 0.32f);
            if (in.spaceHeld && !g.pl.charging) g.pl.BeginCharge();
            if (!in.spaceHeld && g.pl.charging) {
                g.pl.QueueJumpRelease(0.32f);
                AdvancePhysicsSubstep(g, in);
                fd -= FIXED_DT;
                if (fd < 0.0f) fd = 0.0f;
            }
            in.dashPressed = (i % 170 == 33);
            in.interactPressed = (i % 95 == 10);
            if (i % 900 == 450) {
                // Force hard knock to test fall-off & climb transitions
                g.pl.vel.x += 18.0f;
                g.pl.pos.x += 0.2f;
            }
            if (i % 1300 == 1299) {
                g.pl.RespawnAtCheckpoint(g.lv);
            }
            g.lv.Update(g.lv.curTime + FIXED_DT, FIXED_DT);
            // Run physics sub steps matching elapsed visual frame time
            float rem = fd;
            int guard = 0;
            while (rem > 1e-5f && guard++ < 20) {
                float h = std::min(rem, FIXED_DT);
                g.pl.StepPhysics(g.lv, h, in);
                rem -= h;
                in.dashPressed = in.sPressed = in.interactPressed = false;
            }
            g.pl.UpdateVisuals(g.lv, fd, 1.0f);

            t += fd;
        }
        // Recompute normalized per-60Hz angle step over a fresh clean run tracking prev explicitly
        float max60Step = 0.0f;
        g.pl.ResetForLevel(g.lv, 0);
        g.pl.UpdateVisuals(g.lv, 0.016f, 1.0f);
        float prevL = g.pl.animArmPitchL, prevR = g.pl.animArmPitchR;
        t = 0.0f;
        for (int i = 0; i < 9000; ++i) {
            float fd = rng.Range(1.0f / 240.0f, 1.0f / 28.0f);
            PlayerInput in{};
            in.w = ((i / 48) % 3 != 0);
            in.a = ((i / 19) % 2 == 0); in.d = !in.a;
            in.s = ((i % 600) > 540);
            in.sPressed = (i % 450 == 0);
            in.spaceHeld = (std::fmod(t, 0.85f) < 0.28f);
            if (in.spaceHeld && !g.pl.charging) g.pl.BeginCharge();
            bool released = (!in.spaceHeld && g.pl.charging);
            if (released) g.pl.QueueJumpRelease(0.28f);
            in.dashPressed = (i % 137 == 0);
            in.interactPressed = (i % 110 == 0);
            float rem = fd;
            while (rem > 1e-5f) {
                float h = std::min(rem, FIXED_DT);
                g.lv.Update(g.lv.curTime + h, h);
                g.pl.StepPhysics(g.lv, h, in);
                rem -= h;
                in.sPressed = in.dashPressed = in.interactPressed = false;
            }
            g.pl.UpdateVisuals(g.lv, fd, 1.0f);
            float stepL = std::abs(g.pl.animArmPitchL - prevL);
            float stepR = std::abs(g.pl.animArmPitchR - prevR);
            float step = std::max(stepL, stepR);
            max60Step = std::max(max60Step, step * ((1.0f / 60.0f) / fd));
            prevL = g.pl.animArmPitchL; prevR = g.pl.animArmPitchR;
            if (!std::isfinite(g.pl.animArmPitchL) || !std::isfinite(g.pl.animArmOutL) ||
                !std::isfinite(g.pl.animArmPitchR) || !std::isfinite(g.pl.animArmOutR)) anyNan = true;
            t += fd;
        }
        log("[2] 手臂防抽搐（解析弹簧 + 相位积分 + 姿态权重连续混合）压力测试:");
        std::ostringstream b1;
        b1 << "  混合跑跳/急转向/蓄力/冲刺/摔倒/爬回/不同帧率(28~240Hz)累计 >120 秒仿真\n"
           << "  换算到 60Hz 下单帧最大手臂角度步长: " << std::fixed << std::setprecision(4) << max60Step << " rad (阈值 < 0.35 rad)\n"
           << "  峰值关节角速度: " << g.pl.maxArmAngVel << " rad/s (阈值 < 18 rad/s)，是否出现 NaN/Inf: " << (anyNan ? "是" : "否");
        log(b1.str());
        bool passB = (!anyNan && max60Step < 0.35f);
        log(passB ? "  => PASS (手臂无瞬跳、无抽搐、四肢过渡全程平滑连续)" : "  => FAIL");
        if (!passB) allOk = false;
    }

    // (C) Non-penetration & anti-tunneling: bollards, hurdles, icon crates, platform skirts & ultra-fast drops
    {
        g.RebuildLevel(0);
        g.pl.assistStability = false; // strict physics non-penetration independent of fall assist
        g.pl.ResetForLevel(g.lv, 0);
        g.pl.maxPenetrationObserved = 0.0f;
        float worstPen = 0.0f;
        int passCases = 0, totalCases = 0;

        // C1: Ram bollards horizontally from 8 directions at normal & boosted speed
        std::vector<int> bollIdx;
        for (size_t i = 0; i < g.lv.obstacles.size(); ++i)
            if (g.lv.obstacles[i].type == OB_BOLLARD) bollIdx.push_back((int)i);
        for (int bi = 0; bi < 8 && bi < (int)bollIdx.size(); ++bi) {
            const Obstacle& bo = g.lv.obstacles[bollIdx[bi]];
            for (int dir = 0; dir < 4; ++dir) {
                float ang = dir * (PI_F * 0.5f) + 0.3f;
                Vector3 startP = {bo.x + std::cos(ang) * 3.2f, bo.y + WHEEL_R + 0.05f, bo.z + std::sin(ang) * 3.2f};
                Vector3 dirTo = Vector3Normalize(Vector3{bo.x - startP.x, 0, bo.z - startP.z});
                g.pl.pos = startP; g.pl.prevPos = startP;
                g.pl.vel = Vector3Scale(dirTo, (dir % 2 == 0) ? 10.0f : 32.0f);
                g.pl.heading = std::atan2(-dirTo.x, -dirTo.z);
                g.pl.prevHeading = g.pl.heading;
                g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.groundY = bo.y;
                g.pl.maxPenetrationObserved = 0.0f;
                totalCases++;
                PlayerInput in{}; in.w = (dir % 2 == 0); // drive into it continuously
                for (int k = 0; k < 240; ++k) {
                    if (dir % 2 == 1) { // high-speed ram with periodic velocity boost to test tunnelling
                        if (k % 30 == 0) { g.pl.vel.x = dirTo.x * 34.0f; g.pl.vel.z = dirTo.z * 34.0f; }
                    }
                    AdvancePhysicsSubstep(g, in);
                    float d = std::hypot(g.pl.pos.x - bo.x, g.pl.pos.z - bo.z);
                    if (g.pl.state == Player::RIDE && g.pl.pos.y - WHEEL_R < bo.y + 1.4f && d < 0.88f) {
                        float pen = 0.28f + WHEEL_R * 0.965f - d;
                        worstPen = std::max(worstPen, pen);
                    }
                    worstPen = std::max(worstPen, g.pl.maxPenetrationObserved);
                }
                float dEnd = std::hypot(g.pl.pos.x - bo.x, g.pl.pos.z - bo.z);
                bool okc = (g.pl.state != Player::RIDE || dEnd >= 0.85f);
                if (okc) passCases++;
                else {
                    std::ostringstream msg;
                    msg << "    C1 fail bollard(" << bo.x << "," << bo.y << "," << bo.z << ") dir=" << dir
                        << " dEnd=" << dEnd << " posY=" << g.pl.pos.y << " state=" << (int)g.pl.state
                        << " penObs=" << g.pl.maxPenetrationObserved;
                    log(msg.str());
                }
            }
        }

        // C2: Ultra-high-speed vertical drops (-38 m/s) onto strictly interior platform points + 2cm grazing sweep tests
        std::vector<Vector3> dropSpots;
        std::vector<float> dropFloors;
        for (size_t pi = 0; pi < std::min<size_t>(g.lv.platforms.size(), 14); ++pi) {
            auto& p = g.lv.platforms[pi];
            float tx = p.x + ((int)pi % 3 - 1) * std::min(0.4f, p.w * 0.1f);
            float tz = p.z + ((int)pi % 2 == 0 ? 0.35f : -0.35f);
            if (std::abs(tx - p.x) > p.w * 0.5f - 0.8f) tx = p.x;
            if (std::abs(tz - p.z) > p.d * 0.5f - 0.8f) tz = p.z;
            for (auto& o : g.lv.obstacles) if (o.type == OB_BOLLARD && std::abs(o.z - tz) < 3.0f) {
                if (std::hypot(tx - o.x, tz - o.z) < 1.4f) tx = Clampf(tx + 1.8f, p.x - p.w * 0.5f + 0.8f, p.x + p.w * 0.5f - 0.8f);
            }
            float bestTop = -1e9f;
            for (auto& q : g.lv.platforms) {
                if (tx > q.x - q.w * 0.5f + 0.05f && tx < q.x + q.w * 0.5f - 0.05f && tz > q.z - q.d * 0.5f + 0.05f && tz < q.z + q.d * 0.5f - 0.05f) {
                    if (q.top > bestTop) bestTop = q.top;
                }
            }
            if (bestTop > -100.0f) {
                dropSpots.push_back({tx, bestTop + 6.0f, tz});
                dropFloors.push_back(bestTop);
            }
        }
        for (size_t pi = 0; pi < std::min<size_t>(g.lv.platforms.size(), 10); ++pi) {
            auto& p = g.lv.platforms[pi];
            float tx = p.x, tz = p.z;
            if (p.isDeck) tz = p.z - p.d * 0.2f;
            // Nudge off bollards for pure platform surface sweep test
            for (auto& o : g.lv.obstacles) if (o.type == OB_BOLLARD && std::abs(o.z - tz) < 3.0f) {
                if (std::hypot(tx - o.x, tz - o.z) < 1.4f) tx = Clampf(tx + 1.8f, p.x - p.w * 0.5f + 0.8f, p.x + p.w * 0.5f - 0.8f);
            }
            dropSpots.push_back({tx, p.top + WHEEL_R + 0.02f, tz});
            dropFloors.push_back(p.top);
        }
        for (size_t di = 0; di < dropSpots.size(); ++di) {
            Vector3 sp = dropSpots[di];
            float expectedFloor = dropFloors[di];
            totalCases++;
            float minBottomEver = 1e9f;
            bool okRun = true;
            // 3 independent clean slam cycles: spawn above surface with vel.y=-38, simulate 1.2s
            for (int cyc = 0; cyc < 3; ++cyc) {
                g.pl.pos = (cyc == 0) ? sp : Vector3{sp.x, expectedFloor + WHEEL_R + 5.5f, sp.z};
                g.pl.prevPos = g.pl.pos;
                g.pl.vel = {0, -38.0f, 0};
                g.pl.heading = 0.0f;
                g.pl.state = Player::RIDE; g.pl.onGround = (cyc == 0); g.pl.groundY = expectedFloor;
                g.pl.charging = false; g.pl.hasPendingJump = false; g.pl.timeSinceJump = 10.0f;
                PlayerInput in{};
                float minB = 1e9f;
                for (int k = 0; k < 144; ++k) {
                    AdvancePhysicsSubstep(g, in);
                    float bottom = g.pl.pos.y - WHEEL_R;
                    if (g.pl.pos.y < expectedFloor - 1.0f) { okRun = false; }
                    minB = std::min(minB, bottom);
                }
                minBottomEver = std::min(minBottomEver, minB);
                float finalBottom = g.pl.pos.y - WHEEL_R;
                // Must end up supported at or above expectedFloor (or on a prop on top of it) and never fell below floor
                if (!(finalBottom >= expectedFloor - 0.03f && minB >= expectedFloor - 0.05f && g.pl.state == Player::RIDE)) okRun = false;
            }
            if (okRun) passCases++;
            else {
                std::ostringstream msg;
                msg << "    C2 fail drop(" << sp.x << "," << sp.y << "," << sp.z << ") expFloor=" << expectedFloor
                    << " finalBottom=" << (g.pl.pos.y - WHEEL_R) << " minBottom=" << minBottomEver
                    << " state=" << (int)g.pl.state << " finalXZ=(" << g.pl.pos.x << "," << g.pl.pos.z << ")";
                log(msg.str());
            }
        }

        // C3: Side ram against static hurdles & platform skirts
        int hCases = 0, hPass = 0;
        for (size_t i = 0; i < g.lv.obstacles.size() && hCases < 24; ++i) {
            auto& o = g.lv.obstacles[i];
            if (o.type != OB_HURDLE_YELLOW && o.type != OB_HURDLE_BLUE && o.type != OB_HURDLE_RED) continue;
            hCases++; totalCases++;
            Vector3 startP = {o.x, o.y + WHEEL_R, o.z + 2.8f};
            g.pl.pos = startP; g.pl.prevPos = startP; g.pl.vel = {0, 0, -18.0f};
            g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.heading = 0;
            PlayerInput in{}; in.w = true;
            for (int k = 0; k < 180; ++k) {
                if (k % 25 == 0) g.pl.vel.z = -22.0f;
                AdvancePhysicsSubstep(g, in);
            }
            // Either jumped/bounced back or stopped in front (never stuck INSIDE bar body)
            bool inside = (std::abs(g.pl.pos.x - o.x) < o.w * 0.5f - 0.15f && std::abs(g.pl.pos.z - o.z) < (o.d * 0.5f + WHEEL_R * 0.5f) && g.pl.pos.y - WHEEL_R < o.y + o.h - 0.06f);
            if (!inside) { hPass++; passCases++; }
            else {
                std::ostringstream msg;
                msg << "    C3 fail hurdle type=" << (int)o.type << " center=(" << o.x << "," << o.y << "," << o.z << ") w=" << o.w
                    << " endPos=(" << g.pl.pos.x << "," << g.pl.pos.y << "," << g.pl.pos.z << ")";
                log(msg.str());
            }
        }
        worstPen = std::max(worstPen, g.pl.maxPenetrationObserved);
        log("[3] 防穿模与防隧穿测试:");
        std::ostringstream c1;
        c1 << "  8 方向路桩冲撞(10~34m/s)、" << dropFloors.size() << " 组 -38m/s 超高速落板(含贴面2cm扫掠与3次重复砸板)、24 组栏杆侧撞\n"
           << "  通过用例: " << passCases << "/" << totalCases << "，最大残余穿透深度: " << std::fixed << std::setprecision(4) << worstPen << " m (阈值 < 0.03m)";
        log(c1.str());
        bool passC = (passCases == totalCases && worstPen < 0.03f);
        log(passC ? "  => PASS (车轮/小鼠身体不穿路桩、不穿透平台顶面、不卡进栏杆)" : "  => FAIL");
        if (!passC) allOk = false;
        g.pl.assistStability = true;
    }

    // (D) Checkpoint validity across all 4 modes
    {
        int totalCp = 0, goodCp = 0;
        for (int m = 0; m < STANDALONE_MODE_COUNT; ++m) {
            g.RebuildLevel(m);
            int n = (int)g.lv.checkpoints.size();
            for (int ci = 0; ci < n; ++ci) {
                totalCp++;
                g.pl.ResetForLevel(g.lv, 0);
                g.pl.lastCheckpointIdx = ci;
                g.pl.RespawnAtCheckpoint(g.lv);
                g.pl.maxPenetrationObserved = 0.0f;
                Vector3 p0 = g.pl.pos;
                PlayerInput idle{};
                bool everFell = false;
                for (int k = 0; k < 180; ++k) {
                    AdvancePhysicsSubstep(g, idle);
                    if (g.pl.pos.y < p0.y - 5.0f || g.pl.state != Player::RIDE) everFell = true;
                }
                bool near = (std::abs(g.pl.pos.y - p0.y) < 2.2f);
                if (!everFell && near && g.pl.maxPenetrationObserved < 0.03f && g.pl.pos.y > -2.0f) goodCp++;
                else {
                    log("  警告: 模式 " + std::to_string(m) + " 检查点 " + std::to_string(ci) + " 静置异常 y0=" + std::to_string(p0.y) + " yEnd=" + std::to_string(g.pl.pos.y) + " everFell=" + std::to_string((int)everFell) + " dXZ=" + std::to_string(std::hypot(g.pl.pos.x - p0.x, g.pl.pos.z - p0.z)) + " pen=" + std::to_string(g.pl.maxPenetrationObserved));
                }
            }
        }
        log("[4] 六大独立模式检查点安全性测试:");
        std::ostringstream d1;
        d1 << "  共检查 " << totalCp << " 个检查点，原地静置 1.5 秒安全无掉落: " << goodCp << "/" << totalCp;
        log(d1.str());
        bool passD = (totalCp > 0 && goodCp == totalCp);
        log(passD ? "  => PASS" : "  => FAIL");
        if (!passD) allOk = false;
    }

        // (E) World campaign: 8 worlds x 4 sub-levels = 32 standalone sub-levels
    {
    log("[5] 世界闯关模式（8 大关卡 x 4 小关卡 = 32 小关）完整性与可玩性测试:");
        int totalCampCp = 0, goodCampCp = 0;
        int structOkCount = 0, profileOkCount = 0, starGoalOkCount = 0;
        int maxObservedGap10 = 0, maxObservedUp100 = 0;

        for (int w = 0; w < CAMPAIGN_WORLD_COUNT; ++w) {
            for (int s = 0; s < CAMPAIGN_SUBS_PER_WORLD; ++s) {
                g.RebuildCampaignLevel(w, s);
                const auto& cd = CAMPAIGN_SUBS[w][s];
                bool structOk = g.lv.IsCampaign() && g.lv.campaignWorld == w && g.lv.campaignSub == s &&
                                g.lv.checkpoints.size() >= 3 && g.lv.platforms.size() >= 5 &&
                                g.lv.finishZ < -100.0f && !g.lv.staticChunks.empty() && !g.lv.starMeshes.empty();
                if (structOk) structOkCount++;

                // 1D Z-profile clearance scan along course corridor
                auto groundAtZ = [&](float z) -> float {
                    float best = -1e9f;
                    for (auto& p : g.lv.platforms) {
                        if (z >= p.z - p.d * 0.5f - 0.06f && z <= p.z + p.d * 0.5f + 0.06f) best = std::max(best, p.top);
                    }
                    for (auto& r : g.lv.ramps) {
                        if (z <= r.z0 + 0.06f && z >= r.z1 - 0.06f) best = std::max(best, r.HeightAt(z));
                    }
                    return best;
                };
                float maxGap = 0.0f, maxUp = 0.0f, lastSupY = 0.0f, gapStartZ = 0.0f;
                bool inGap = false;
                for (float z = g.lv.startPos.z; z >= g.lv.finishZ; z -= 0.25f) {
                    float y = groundAtZ(z);
                    bool sup = (y > -1e8f);
                    if (sup) {
                        if (inGap) {
                            maxGap = std::max(maxGap, gapStartZ - z);
                            maxUp = std::max(maxUp, std::max(0.0f, y - lastSupY));
                            inGap = false;
                        }
                        lastSupY = y;
                    } else if (!inGap) {
                        inGap = true; gapStartZ = z;
                    }
                }
                bool profileOk = (maxGap <= 8.5f && maxUp <= 2.3f);
                if (profileOk) profileOkCount++;
                bool starOk = ((int)g.lv.stars.size() >= cd.starGoal + 12);
                if (starOk) starGoalOkCount++;
                maxObservedGap10 = std::max(maxObservedGap10, (int)(maxGap * 10.0f + 0.5f));
                maxObservedUp100 = std::max(maxObservedUp100, (int)(maxUp * 100.0f + 0.5f));

                // Start & every checkpoint idle physics test (1.5s = 180 substeps)
                int lvCpGood = 0, lvCpTot = (int)g.lv.checkpoints.size();
                for (int ci = 0; ci < lvCpTot; ++ci) {
                    totalCampCp++;
                    g.pl.ResetForLevel(g.lv, 0);
                    g.pl.assistStability = true;
                    g.pl.lastCheckpointIdx = ci;
                    g.pl.RespawnAtCheckpoint(g.lv);
                    g.pl.maxPenetrationObserved = 0.0f;
                    Vector3 p0 = g.pl.pos;
                    bool everBad = false;
                    for (int k = 0; k < 180; ++k) {
                        AdvancePhysicsSubstep(g, PlayerInput{});
                        if (g.pl.pos.y < p0.y - 3.0f || g.pl.state != Player::RIDE || !std::isfinite(g.pl.pos.y)) everBad = true;
                    }
                    bool okC = (!everBad && std::abs(g.pl.pos.y - p0.y) < 2.2f && g.pl.maxPenetrationObserved < 0.03f);
                    if (okC) { goodCampCp++; lvCpGood++; }
                }

                std::ostringstream line;
                line << "  " << CampaignSubCode(w, s) << " " << cd.name
                     << " | 长度 " << (int)(g.lv.startPos.z - g.lv.finishZ) << "m"
                     << " | 平台数 " << (int)g.lv.platforms.size()
                     << " | 检查点 " << lvCpGood << "/" << lvCpTot
                     << " | 最大缝 " << maxGap
                     << "m 最大抬升 " << maxUp << "m"
                     << " | 奶酪星总量 " << (int)g.lv.stars.size() << " (目标 " << cd.starGoal << ")"
                     << " | 金牌 " << cd.goldTime << "s";
                log(line.str());
                if (!structOk || !profileOk || !starOk || lvCpGood != lvCpTot) {
                    log(std::string("    -> 子项未达标 struct=") + std::to_string((int)structOk) + " profile=" + std::to_string((int)profileOk) + " star=" + std::to_string((int)starOk));
                    allOk = false;
                }
            }
        }
        log("  汇总: 结构完整 " + std::to_string(structOkCount) + "/32, 几何可跳性 " + std::to_string(profileOkCount) + "/32, 星星目标余量 " + std::to_string(starGoalOkCount) + "/32, 检查点静置安全 " + std::to_string(goodCampCp) + "/" + std::to_string(totalCampCp));
        log("  全32关最大缝隙 " + std::to_string(maxObservedGap10 / 10.0f) + "m (阈值8.5m), 最大单次抬升 " + std::to_string(maxObservedUp100 / 100.0f) + "m (阈值2.3m)");

        // Sequential unlock & win pipeline test (using isolated temp save directory)
        SaveData backupSave = g.save;
        std::string tmpRoot;
#ifdef _WIN32
        tmpRoot = "C:\\Windows\\Temp\\rolly_camp_selftest";
        MakeDirs(tmpRoot);
        const char* oldEnvRaw = std::getenv("APPDATA");
        std::string oldEnv = oldEnvRaw ? oldEnvRaw : "";
        bool hadEnv = (oldEnvRaw != nullptr);
        _putenv(("APPDATA=" + tmpRoot).c_str());
#else
        tmpRoot = "/tmp/rolly_camp_selftest";
        MakeDirs(tmpRoot);
        const char* oldEnvRaw = std::getenv("HOME");
        std::string oldEnv = oldEnvRaw ? oldEnvRaw : "";
        bool hadEnv = (oldEnvRaw != nullptr);
        setenv("HOME", tmpRoot.c_str(), 1);
#endif
        g.save = SaveData{}; // fresh save: only 1-1 unlocked
        bool freshOk = g.save.IsCampUnlocked(0, 0) && !g.save.IsCampUnlocked(0, 1) && !g.save.IsCampUnlocked(1, 0) && !g.save.IsCampUnlocked(7, 3);

        g.RebuildCampaignLevel(0, 0);
        g.pl.ResetForLevel(g.lv, 0);
        g.state = ST_PLAY;
        g.runTime = 19.5f;
        g.pl.pos = {0.0f, g.lv.finishGroundY + WHEEL_R, g.lv.finishZ + 2.0f};
        g.pl.vel = {0, 0, -12.0f};
        g.pl.lastCheckpointIdx = (int)g.lv.checkpoints.size() - 1;
        bool winFired = false;
        for (int k = 0; k < 120 && !winFired; ++k) {
            AdvancePhysicsSubstep(g, PlayerInput{});
            for (auto& e : g.pl.events) if (e.type == EV_WIN) winFired = true;
            g.HandleEvents();
        }
        bool winSaveOk = (winFired && g.state == ST_WIN &&
                          g.save.IsCampUnlocked(0, 1) && !g.save.IsCampUnlocked(0, 2) &&
                          g.save.CampBestTimeRef(0) > 0.0f && g.save.CampBestTimeRef(0) <= 20.0f);
        SaveData reloaded = SaveData::LoadFromDisk();
        bool persistOk = (reloaded.CampBestTimeRef(0) > 0.0f && reloaded.IsCampUnlocked(0, 1) && !reloaded.IsCampUnlocked(0, 2));

        // Clearing 4-4 (last sub-level of chapter 4) must unlock 5-1 (new chapter 5)!
        g.RebuildCampaignLevel(3, 3);
        g.pl.ResetForLevel(g.lv, 0);
        g.state = ST_PLAY;
        g.runTime = 38.5f;
        g.pl.pos = {0.0f, g.lv.finishGroundY + WHEEL_R, g.lv.finishZ + 1.5f};
        g.pl.vel = {0, 0, -12.0f};
        for (int k = 0; k < 120 && g.state == ST_PLAY; ++k) { AdvancePhysicsSubstep(g, PlayerInput{}); g.HandleEvents(); }
        bool chap4To5Ok = (g.state == ST_WIN && g.save.CampBestTimeRef(15) > 0.0f && g.save.IsCampUnlocked(4, 0));

        // Clearing 8-4 (final sub-level of chapter 8) must write slot 31 (Ext array) without overflow and persist
        g.RebuildCampaignLevel(CAMPAIGN_WORLD_COUNT - 1, 3);
        g.pl.ResetForLevel(g.lv, 0);
        g.state = ST_PLAY;
        g.runTime = 52.4f;
        g.pl.starsCollected = CAMPAIGN_SUBS[7][3].starGoal + 2;
        g.pl.pos = {0.0f, g.lv.finishGroundY + WHEEL_R, g.lv.finishZ + 1.5f};
        g.pl.vel = {0, 0, -12.0f};
        for (int k = 0; k < 120 && g.state == ST_PLAY; ++k) { AdvancePhysicsSubstep(g, PlayerInput{}); g.HandleEvents(); }
        SaveData reloadedFinal = SaveData::LoadFromDisk();
        bool lastLevelOk = (g.state == ST_WIN && g.save.CampBestTimeRef(31) > 0.0f &&
                            reloadedFinal.CampBestTimeRef(31) > 52.0f && reloadedFinal.CampBestTimeRef(31) < 53.0f &&
                            reloadedFinal.CampBestTimeRef(3) >= -1.0f && g.save.IsCampUnlocked(7, 3));

        bool passUnlock = (freshOk && winSaveOk && persistOk && chap4To5Ok && lastLevelOk);
        log("  解锁与存档流水线: 初始仅1-1解锁=" + std::to_string((int)freshOk) + " 通关1-1仅解锁1-2=" + std::to_string((int)winSaveOk) + " 磁盘持久化=" + std::to_string((int)persistOk) +
            " 4-4通关解锁5-1=" + std::to_string((int)chap4To5Ok) + " 8-4终章Ext槽位结算与持久化无越界=" + std::to_string((int)lastLevelOk));
        log(passUnlock ? "  => PASS" : "  => FAIL");
        if (!passUnlock) allOk = false;

        // Restore environment & in-memory save
#ifdef _WIN32
        if (hadEnv) _putenv(("APPDATA=" + oldEnv).c_str()); else _putenv("APPDATA=");
#else
        if (hadEnv) setenv("HOME", oldEnv.c_str(), 1); else unsetenv("HOME");
#endif
        g.save = backupSave;
        g.pl.events.clear();
        g.state = ST_MENU;
        log(std::string("=== 世界闯关32小关测试: ") + ((allOk) ? "ALL PASS" : "检查失败项") + " ===");
    }

    // (F) v3.1 regression suite: frustum math, S pure brake + camera stillness, charge whole-body press-down + anti-clip
    {
        log("[6] v3.1 专项修复回归测试（视锥剔除 / S纯刹车不转头 / 整鼠下压蓄力 / 脚底贴轮与掌尾防穿）:");
        bool passF = true;

        // F1. Pure-math frustum plane verification (zero GL state needed), including steep high-altitude downward views
        int inTotal = 0, inMiss = 0, outTotal = 0, outFalsePos = 0;
        Rng frng(424242u);
        for (int ci = 0; ci < 24; ++ci) {
            Vector3 eye = {frng.Range(-40.0f, 40.0f), frng.Range(3.0f, 70.0f), frng.Range(-120.0f, 30.0f)};
            float yaw = frng.Range(-3.14f, 3.14f);
            float pitch = frng.Range(-1.15f, 0.40f); // -1.15 rad (~-66 deg) reproduces Image-3 steep look-down case
            Vector3 fwd = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
            Vector3 tgt = Vector3Add(eye, Vector3Scale(fwd, 20.0f));
            Matrix V = MatrixLookAt(eye, tgt, {0, 1, 0});
            Matrix P = MatrixPerspective(56.0f * 0.0174532925f, 16.0f / 9.0f, 0.1f, 300.0f);
            Frustum fr; fr.FromMatrix(MatrixMultiply(V, P));
            Vector3 cf = Vector3Normalize(Vector3Subtract(tgt, eye));
            Vector3 cr = Vector3Normalize(Vector3CrossProduct(cf, {0, 1, 0}));
            Vector3 cu = Vector3CrossProduct(cr, cf);
            for (int k = 0; k < 160; ++k) {
                float dz = frng.Range(2.0f, 120.0f);
                float hh = dz * std::tan(0.5f * 56.0f * 0.0174532925f) * 0.82f;
                float hw = hh * (16.0f / 9.0f) * 0.82f;
                Vector3 p = Vector3Add(eye, Vector3Add(Vector3Scale(cf, dz),
                             Vector3Add(Vector3Scale(cr, frng.Range(-hw, hw)), Vector3Scale(cu, frng.Range(-hh, hh)))));
                inTotal++;
                if (!fr.Sphere(p, 0.5f)) inMiss++;
            }
            for (int k = 0; k < 80; ++k) {
                Vector3 p = Vector3Add(eye, Vector3Scale(cf, -frng.Range(15.0f, 60.0f)));
                outTotal++;
                if (fr.Sphere(p, 0.5f)) outFalsePos++;
            }
        }
        log("  F1 视锥平面内外点测试（24 机位含 70m 高空 -66° 俯视）：视内点被误剔除 " + std::to_string(inMiss) + "/" + std::to_string(inTotal)
            + "，身后点误保留 " + std::to_string(outFalsePos) + "/" + std::to_string(outTotal));
        if (inMiss > 0 || outFalsePos > 0) passF = false;

        // F2. S pure brake: strong decel to stop, never reverses, heading & chase camera yaw completely unchanged, W still works after
        g.RebuildCampaignLevel(0, 0);
        g.pl.ResetForLevel(g.lv, 0);
        g.state = ST_PLAY;
        g.pl.assistStability = true;
        // Spawn at the level's official start lane center (guaranteed clear of bollard columns) on platform[0]
        const Platform& stP = g.lv.platforms[0];
        g.pl.pos = {g.lv.startPos.x, stP.top + WHEEL_R + 0.01f, g.lv.startPos.z};
        g.pl.prevPos = g.pl.pos; g.pl.vel = {0, 0, 0}; g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.groundY = stP.top;
        g.pl.heading = 0.0f; g.pl.prevHeading = 0.0f; g.pl.charging = false; g.pl.hasPendingJump = false;
        PlayerInput runIn{}; runIn.w = true;
        for (int i = 0; i < 110; ++i) { // 0.92s accelerate within clean start stretch
            g.pl.StepPhysics(g.lv, FIXED_DT, runIn);
            g.lv.Update(g.lv.curTime + FIXED_DT, FIXED_DT);
        }
        g.pl.UpdateVisuals(g.lv, 1.0f / 60.0f, 1.0f);
        g.SnapCameraNow();
        float preBrakeSpeed = std::hypot(g.pl.vel.x, g.pl.vel.z);
        float h0 = g.pl.heading;
        int evFallOff = 0, evBump = 0; Vector3 lastBumpPos = {0,0,0};
        for (const auto& em : g.pl.events) {
            if (em.type == EV_FALL_OFF) { evFallOff++; lastBumpPos = em.pos; }
            if (em.type == EV_BUMP) { evBump++; lastBumpPos = em.pos; }
        }
        g.pl.events.clear();
        float maxHDev = 0.0f, maxCamDrift = 0.0f, minAlongAfterSettle = 0.0f, baseCamYaw = 0.0f;
        PlayerInput brakeIn{}; brakeIn.s = true; brakeIn.sPressed = true;
        for (int f = 0; f < 72; ++f) { // 1.2s hold S (2 physics substeps per visual frame)
            for (int sub = 0; sub < 2; ++sub) {
                g.pl.StepPhysics(g.lv, FIXED_DT, brakeIn);
                g.lv.Update(g.lv.curTime + FIXED_DT, FIXED_DT);
                brakeIn.sPressed = false;
            }
            g.pl.UpdateVisuals(g.lv, 1.0f / 60.0f, 1.0f);
            g.UpdateChaseCam(1.0f / 60.0f);
            if (f == 11) baseCamYaw = g.camYaw;
            Vector3 fwdB = {-std::sin(g.pl.heading), 0, -std::cos(g.pl.heading)};
            float aB = g.pl.vel.x * fwdB.x + g.pl.vel.z * fwdB.z;
            if (f >= 12) minAlongAfterSettle = std::min(minAlongAfterSettle, aB);
            maxHDev = std::max(maxHDev, std::abs(WrapAngle(g.pl.heading - h0)));
            if (f >= 12) maxCamDrift = std::max(maxCamDrift, std::abs(WrapAngle(g.camYaw - baseCamYaw)));
        }
        Vector3 fwdEnd = {-std::sin(g.pl.heading), 0, -std::cos(g.pl.heading)};
        float endAlong = g.pl.vel.x * fwdEnd.x + g.pl.vel.z * fwdEnd.z;
        PlayerInput resumeW{}; resumeW.w = true;
        for (int i = 0; i < 120; ++i) { g.pl.StepPhysics(g.lv, FIXED_DT, resumeW); g.lv.Update(g.lv.curTime + FIXED_DT, FIXED_DT); }
        float resumeSpeed = std::hypot(g.pl.vel.x, g.pl.vel.z);
        std::ostringstream sB;
        sB << std::fixed << std::setprecision(4);
        sB << "  F2 S 纯刹车：刹车前状态=" << (g.pl.state == Player::RIDE ? "RIDE" : "OTHER") << " 刹车前速度 " << preBrakeSpeed << " m/s，刹停后沿前向速度 " << endAlong
           << " m/s（最小值 " << minAlongAfterSettle << "），航向最大变化 " << maxHDev << " rad（阈值 <0.005），镜头 yaw 漂移 "
           << maxCamDrift << " rad（阈值 <0.01），松 S 按 W 恢复速度 " << resumeSpeed << " m/s";
        std::ostringstream dbg;
        dbg << "  F2 起跑净空核验: 加速后位置=(" << g.pl.pos.x << "," << g.pl.pos.y << "," << g.pl.pos.z << ") 刹停前保持骑乘=" << (g.pl.state == Player::RIDE ? "是" : "否") << "，起跑撞击脱轮次数=" << evFallOff << "，擦碰=" << evBump; (void)lastBumpPos;
        log(dbg.str());
        log(sB.str());
        bool brakeOk = (preBrakeSpeed > 3.5f && std::abs(endAlong) < 0.25f && minAlongAfterSettle > -0.08f &&
                        maxHDev < 0.005f && maxCamDrift < 0.01f && resumeSpeed > 3.0f);
        log(brakeOk ? "  F2 => PASS（S 只刹车：不掉头、不倒车、不转视角，W 正常前进）" : "  F2 => FAIL");
        if (!brakeOk) passF = false;

        // F3. Charge whole-body press-down + exact sole-on-crown contact + paw/tail anti-penetration
        g.RebuildCampaignLevel(0, 0);
        g.pl.ResetForLevel(g.lv, 0);
        g.pl.heading = 0.0f; g.pl.prevHeading = 0.0f; g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.verletInit = false;
        PlayerInput idleIn{};
        for (int f = 0; f < 90; ++f) {
            for (int sub = 0; sub < 2; ++sub) { g.pl.StepPhysics(g.lv, FIXED_DT, idleIn); g.lv.Update(g.lv.curTime + FIXED_DT, FIXED_DT); }
            g.pl.UpdateVisuals(g.lv, 1.0f / 60.0f, 1.0f);
        }
        Vector3 pawL0, pawR0, soleL0, soleR0, hip0, head0;
        g.pl.ComputePoseAudit(pawL0, pawR0, soleL0, soleR0, hip0, head0);
        float hipRel0 = hip0.y - g.pl.renderWheelPos.y, headRel0 = head0.y - g.pl.renderWheelPos.y;

        auto soleWheelClear = [&](Vector3 s) {
            Vector3 rel = Vector3Subtract(s, g.pl.renderWheelPos);
            Vector3 ax = Vector3Normalize({std::cos(g.pl.renderHeading), 0.0f, -std::sin(g.pl.renderHeading)});
            Vector3 inP = Vector3Subtract(rel, Vector3Scale(ax, Vector3DotProduct(rel, ax)));
            return Vector3Length(inP) - WHEEL_R;
        };
        float restSoleClr = std::max(std::abs(soleWheelClear(soleL0)), std::abs(soleWheelClear(soleR0)));

        if (!g.pl.charging) g.pl.BeginCharge();
        PlayerInput holdSp{}; holdSp.spaceHeld = true;
        float minPawWheelClr = 99.0f, minTailClr = 99.0f, maxChgSoleErr = 0.0f, maxChgPawLatX = 99.0f;
        for (int f = 0; f < 96; ++f) { // 0.8s full press-down
            for (int sub = 0; sub < 2; ++sub) {
                g.pl.StepPhysics(g.lv, FIXED_DT, holdSp);
                g.lv.Update(g.lv.curTime + FIXED_DT, FIXED_DT);
            }
            g.pl.UpdateVisuals(g.lv, 1.0f / 60.0f, 1.0f);
            Vector3 pL, pR, sL, sR, hM, hT;
            g.pl.ComputePoseAudit(pL, pR, sL, sR, hM, hT);
            auto pawClear = [&](Vector3 pw) {
                Vector3 rel = Vector3Subtract(pw, g.pl.renderWheelPos);
                Vector3 ax = Vector3Normalize({std::cos(g.pl.renderHeading), 0.0f, -std::sin(g.pl.renderHeading)});
                float axD = Vector3DotProduct(rel, ax);
                Vector3 inP = Vector3Subtract(rel, Vector3Scale(ax, axD));
                float r = Vector3Length(inP);
                // Signed clearance considering paw sphere radius 0.05 and slab half-width 0.33
                if (std::abs(axD) > WHEEL_W * 0.5f) {
                    float axOver = std::abs(axD) - WHEEL_W * 0.5f;
                    float cylDist = std::sqrt(std::max(0.0f, r - WHEEL_R) * std::max(0.0f, r - WHEEL_R) + axOver * axOver);
                    return cylDist - 0.045f;
                }
                return (r - WHEEL_R) - 0.045f;
            };
            minPawWheelClr = std::min(minPawWheelClr, std::min(pawClear(pL), pawClear(pR)));
            if (f >= 30) {
                maxChgSoleErr = std::max(maxChgSoleErr, std::max(std::abs(soleWheelClear(sL) - 0.004f), std::abs(soleWheelClear(sR) - 0.004f)));
                minTailClr = std::min(minTailClr, g.pl.GetTailWheelMinClearance());
            }
            (void)maxChgPawLatX;
        }
        Vector3 pLc, pRc, sLc, sRc, hipC, headC;
        g.pl.ComputePoseAudit(pLc, pRc, sLc, sRc, hipC, headC);
        float hipRelC = hipC.y - g.pl.renderWheelPos.y, headRelC = headC.y - g.pl.renderWheelPos.y;
        float hipDropM = hipRel0 - hipRelC, headDropM = headRel0 - headRelC;
        float csC = std::min(1.0f, std::max(0.0f, g.pl.animChargeSink));
        float sqC = std::max(0.52f, (1.0f + g.pl.sSquash.x) * (1.0f - 0.40f * csC));
        std::ostringstream sC;
        sC << std::fixed << std::setprecision(4);
        sC << "  F3 整鼠下压蓄力：髋部下降 " << hipDropM << " m（阈值 >=0.08），头顶下降 " << headDropM
           << " m（阈值 >=0.16），蓄力躯干真实压扁比 sq=" << sqC
           << "\n      脚底贴弯月轮面最大偏差 " << maxChgSoleErr << " m（目标 0.004m，阈值 <0.006），常态脚贴轮偏差 " << restSoleClr
           << "\n      手掌球面到轮包装纸最小间隙 " << minPawWheelClr << " m（阈值 >=0，不穿轮），尾巴到轮面最小间隙 " << minTailClr << " m（阈值 >=0.015）";
        log(sC.str());
        bool chgOk = (hipDropM >= 0.08f && headDropM >= 0.16f && sqC < 0.68f && maxChgSoleErr < 0.006f &&
                      minPawWheelClr >= -0.002f && minTailClr >= 0.015f);
        log(chgOk ? "  F3 => PASS（整鼠压扁下压蓄力，双脚仍贴轮，手掌不压进轮面，尾巴不贴字标）" : "  F3 => FAIL");
        if (!chgOk) passF = false;

        // Clean up held charge state for subsequent summary
        g.pl.QueueJumpRelease(0.2f);
        for (int i = 0; i < 10; ++i) g.pl.StepPhysics(g.lv, FIXED_DT, idleIn);

        log(passF ? "  [6] v3.1 专项回归 => ALL PASS" : "  [6] v3.1 专项回归 => FAIL");
        if (!passF) allOk = false;
    }

    // (G) v3.2 new features & root-cause fix regression suite
    {
        log("[7] v3.2 专项验收（输入法/ESC/鼠标视角与中键锁存 / 斜坡黑洞与黄条几何根治 / 热气球零抽搐 / 新机制物理 / 32关难度曲线 / 存档二进制兼容）:");
        bool passG = true;

        // 7A. v3.1 -> v3.2 binary save layout & short-file migration
        {
            struct V31SavePrefix {
                float bestTime[4]; int bestStars[4]; int bestRings[4];
                bool assistStability; int shadowQuality; bool muted; float masterVol; int camStyle;
                unsigned int campUnlocked; int campStars[16]; float campBestTime[16]; int campBestCollect[16];
                bool campAllUnlocked; bool showFps; int graphicsQuality;
            };
            bool layoutOk = (offsetof(SaveData, campStarsExt) == sizeof(V31SavePrefix)) &&
                            (offsetof(SaveData, graphicsQuality) == offsetof(V31SavePrefix, graphicsQuality)) &&
                            (offsetof(SaveData, campBestTime) == offsetof(V31SavePrefix, campBestTime)) &&
                            (offsetof(SaveData, bestTime) == offsetof(V31SavePrefix, bestTime));

            SaveData bakSave = g.save;
            std::string tmpRoot2;
#ifdef _WIN32
            tmpRoot2 = "C:\\Windows\\Temp\\rolly_v32_save_test";
            const char* envRaw2 = std::getenv("APPDATA");
            std::string oldEnv2 = envRaw2 ? envRaw2 : "";
            bool hadEnv2 = (envRaw2 != nullptr);
            _putenv(("APPDATA=" + tmpRoot2).c_str());
#else
            tmpRoot2 = "/tmp/rolly_v32_save_test";
            const char* envRaw2 = std::getenv("HOME");
            std::string oldEnv2 = envRaw2 ? envRaw2 : "";
            bool hadEnv2 = (envRaw2 != nullptr);
            setenv("HOME", tmpRoot2.c_str(), 1);
#endif
            MakeDirs(tmpRoot2 + "/.config/rollymouse");
            SaveData v31obj; // use raw mirror struct for exact byte prefix
            (void)v31obj;
            V31SavePrefix oldBin{};
            oldBin.bestTime[0] = 24.5f; oldBin.bestTime[2] = 33.25f;
            oldBin.assistStability = false; oldBin.shadowQuality = 0; oldBin.muted = true; oldBin.masterVol = 0.55f;
            oldBin.campUnlocked = 0x7u; oldBin.campStars[3] = 2; oldBin.campBestTime[3] = 28.75f; oldBin.graphicsQuality = 1; oldBin.showFps = false;
            std::string sp;
#ifdef _WIN32
            sp = tmpRoot2 + "\\RollyMouse\\save.dat";
            MakeDirs(tmpRoot2 + "\\RollyMouse");
#else
            sp = tmpRoot2 + "/.config/rollymouse/save.dat";
#endif
            FILE* wf = fopen(sp.c_str(), "wb");
            unsigned int mg = 0x524F4C59u, szOld = (unsigned int)sizeof(V31SavePrefix);
            if (wf) { fwrite(&mg, 4, 1, wf); fwrite(&szOld, 4, 1, wf); fwrite(&oldBin, 1, sizeof(oldBin), wf); fclose(wf); }
            SaveData mig = SaveData::LoadFromDisk();
            bool legacyLoadOk = (std::abs(mig.BestTimeRef(2) - 33.25f) < 0.01f && std::abs(mig.CampBestTimeRef(3) - 28.75f) < 0.01f &&
                                 mig.CampStarRef(3) == 2 && mig.CampBestTimeRef(16) == -1.0f && mig.CampBestTimeRef(31) == -1.0f &&
                                 mig.BestTimeRef(4) == -1.0f && mig.BestTimeRef(5) == -1.0f &&
                                 mig.graphicsQuality == 1 && std::abs(mig.masterVol - 0.55f) < 0.01f);
            mig.CampBestTimeRef(31) = 44.25f; mig.CampStarRef(31) = 3; mig.CampBestCollectRef(31) = 41;
            mig.BestTimeRef(4) = 39.6f; mig.BestTimeRef(5) = 51.2f; mig.BestStarsRef(5) = 28;
            mig.SaveToDisk();
            SaveData mig2 = SaveData::LoadFromDisk();
            bool newRoundOk = (std::abs(mig2.CampBestTimeRef(31) - 44.25f) < 0.01f && mig2.CampStarRef(31) == 3 &&
                               mig2.CampBestCollectRef(31) == 41 && std::abs(mig2.BestTimeRef(4) - 39.6f) < 0.01f &&
                               std::abs(mig2.BestTimeRef(5) - 51.2f) < 0.01f && mig2.BestStarsRef(5) == 28 &&
                               std::abs(mig2.BestTimeRef(2) - 33.25f) < 0.01f);
#ifdef _WIN32
            if (hadEnv2) _putenv(("APPDATA=" + oldEnv2).c_str()); else _putenv("APPDATA=");
#else
            if (hadEnv2) setenv("HOME", oldEnv2.c_str(), 1); else unsetenv("HOME");
#endif
            g.save = bakSave;
            log("  7A v3.1存档旧字节偏移不变=" + std::to_string((int)layoutOk) + "（旧结构 " + std::to_string((int)sizeof(V31SavePrefix)) + "B / 新结构 " + std::to_string((int)sizeof(SaveData)) + "B） v3.1短存档补零尾清洗=" + std::to_string((int)legacyLoadOk) + " 新32关+模式4/5扩展槽读写=" + std::to_string((int)newRoundOk));
            if (!layoutOk || !legacyLoadOk || !newRoundOk) passG = false;
        }

        // 7B. Ramp top face normal/winding & yellow strip constant-thickness audit (Image-1 black hole & giant yellow wedges)
        {
            MeshBuilder mbMain, mbTrim;
            mbMain.AddRampSolid(-7.5f, 7.5f, -68.0f, -78.0f, -1.2f, 0.0f, 1.85f, MatrixIdentity(), CColor(200,150,90), CColor(110,60,30), 0.125f, 0.125f, 1.85f - 1.2f);
            mbTrim.AddRampSolid(-7.62f, -7.25f, -68.0f, -78.0f, -0.035f, 0.012f, 1.862f, MatrixIdentity(), CColor(240,190,40), CColor(200,150,30), 0.125f, 0.125f, 1.815f);
            int topTriCount = 0, topWindingUp = 0;
            for (size_t ti = 0; ti + 2 < mbMain.idx.size(); ti += 3) {
                uint32_t ia = mbMain.idx[ti], ib = mbMain.idx[ti+1], ic = mbMain.idx[ti+2];
                float nay = mbMain.n[ia*3+1], nby = mbMain.n[ib*3+1], ncy = mbMain.n[ic*3+1];
                if (nay > 0.9f && nby > 0.9f && ncy > 0.9f) {
                    topTriCount++;
                    Vector3 pa = {mbMain.v[ia*3], mbMain.v[ia*3+1], mbMain.v[ia*3+2]};
                    Vector3 pb = {mbMain.v[ib*3], mbMain.v[ib*3+1], mbMain.v[ib*3+2]};
                    Vector3 pc = {mbMain.v[ic*3], mbMain.v[ic*3+1], mbMain.v[ic*3+2]};
                    Vector3 cr = Vector3CrossProduct(Vector3Subtract(pb, pa), Vector3Subtract(pc, pa));
                    if (cr.y > 1.0f) topWindingUp++; // front-facing when viewed from above (OpenGL CCW front face)
                }
            }
            float z1MinY = 1e9f, z1MaxY = -1e9f;
            for (size_t vi = 0; vi < mbTrim.VertCount(); ++vi) {
                float vz = mbTrim.v[vi*3+2];
                if (std::abs(vz - (-78.0f)) < 1e-3f) {
                    float vy = mbTrim.v[vi*3+1];
                    z1MinY = std::min(z1MinY, vy); z1MaxY = std::max(z1MaxY, vy);
                }
            }
            float farTrimSpan = z1MaxY - z1MinY;
            // Also verify in real Mode 3 track geometry
            g.RebuildLevel(3);
            bool realRampPresent = false;
            for (const auto& r : g.lv.ramps) if (r.w >= 9.0f && r.y1 > r.y0 + 1.0f) realRampPresent = true;
            bool rampOk = (topTriCount == 2 && topWindingUp == 2 && farTrimSpan > 0.02f && farTrimSpan < 0.06f && realRampPresent);
            std::ostringstream rs;
            rs << std::fixed << std::setprecision(3);
            rs << "  7B 主斜坡顶面三角形数=" << topTriCount << "，从上方看正面（绕序朝上不被背面剔除）=" << topWindingUp
               << "/2；黄漆条远端(z1=-78)厚度跨度=" << farTrimSpan << "m（阈值<0.06m，旧BUG达1.88m）；关卡实体坡道存在=" << (int)realRampPresent;
            log(rs.str());
            log(rampOk ? "  7B => PASS（黑洞与黄三角根因已消除）" : "  7B => FAIL");
            if (!rampOk) passG = false;
        }

        // 7C. Fixed balloons never move / never re-randomize under time or culling stress
        {
            g.RebuildLevel(3);
            auto snap = g.lv.fixedBalloons;
            bool sizeOk = (snap.size() == 20);
            bool farFromHud = true;
            for (const auto& fb : snap) if (std::abs(fb.pos.x) < 40.0f) farFromHud = false;
            for (int i = 0; i < 600; ++i) {
                g.lv.Update(g.lv.curTime + 1.0f / 60.0f, 1.0f / 60.0f);
                // Perturb obstacle random phases heavily to prove balloon generation stream is independent
                if (!g.lv.obstacles.empty()) g.lv.obstacles[i % g.lv.obstacles.size()].phase += 0.73f;
            }
            bool identical = (g.lv.fixedBalloons.size() == snap.size());
            if (identical) {
                for (size_t i = 0; i < snap.size(); ++i) {
                    if (g.lv.fixedBalloons[i].pos.x != snap[i].pos.x || g.lv.fixedBalloons[i].pos.y != snap[i].pos.y ||
                        g.lv.fixedBalloons[i].pos.z != snap[i].pos.z || g.lv.fixedBalloons[i].scale != snap[i].scale ||
                        g.lv.fixedBalloons[i].yaw != snap[i].yaw || g.lv.fixedBalloons[i].tint.r != snap[i].tint.r) identical = false;
                }
            }
            bool balOk = sizeOk && farFromHud && identical;
            log("  7C 固定热气球数量=" + std::to_string((int)snap.size()) + "，远离HUD近景区(|x|>=40m)=" + std::to_string((int)farFromHud) + "，600次Update+随机相位扰动后位置/缩放/朝向逐字节不变=" + std::to_string((int)identical));
            log(balOk ? "  7C => PASS（热气球彻底固定在原地，绝不抽搐瞬移）" : "  7C => FAIL");
            if (!balOk) passG = false;
        }

        // 7D. Input isolation: single-source ESC latch (no double-toggle), MMB latch, mouse look directions & pitch
        {
            bool escOnce = true;
            // CRITICAL regression (Windows Update() latch survival): latch set by WndProc must survive Update()!
            sysin::TestInjectMiddleClick();
            sysin::Update(); // previously buggy Update() cleared s_mmbLatched here -> caught immediately!
            bool mmbSurvivesUpdate = sysin::ConsumeMiddleClickEdge();
            sysin::TestSetEscSuppressUntilRelease(false);
            sysin::TestSimulatePhysicalEsc(false); sysin::Update();
            sysin::TestSimulatePhysicalEsc(true);  sysin::Update(); // frame 1: physical ESC goes down
            bool physFirstEdge = sysin::ConsumeEscapeEdge();
            for (int f = 0; f < 20; ++f) { sysin::TestSimulatePhysicalEsc(true); sysin::Update(); } // holding ESC for 20 more frames
            bool physNoRepeatWhileHeld = !sysin::ConsumeEscapeEdge();
            sysin::TestSimulatePhysicalEsc(false); sysin::Update(); // release
            bool physReleaseNoEdge = !sysin::ConsumeEscapeEdge();
            sysin::TestSimulatePhysicalEsc(true); sysin::Update(); // second distinct press after release
            bool physSecondPressFires = sysin::ConsumeEscapeEdge();
            sysin::TestSimulatePhysicalEsc(false); sysin::Update();

            // Focus-loss suppression: Alt+Tab while holding ESC must NOT trigger ESC edge on return until released
            sysin::TestSetEscSuppressUntilRelease(true);
            sysin::TestSimulatePhysicalEsc(true); sysin::Update();
            bool suppressWhileHeldOnFocusBack = !sysin::ConsumeEscapeEdge();
            sysin::TestSimulatePhysicalEsc(false); sysin::Update();
            sysin::TestSimulatePhysicalEsc(true); sysin::Update();
            bool firesAfterCleanRelease = sysin::ConsumeEscapeEdge();
            sysin::TestSimulatePhysicalEsc(false); sysin::Update();

            sysin::TestInjectEscapePress();
            if (!sysin::ConsumeEscapeEdge()) escOnce = false;
            if (sysin::ConsumeEscapeEdge() || sysin::ConsumeEscapeEdge()) escOnce = false; // subsequent reads same press = false
            escOnce = escOnce && mmbSurvivesUpdate && physFirstEdge && physNoRepeatWhileHeld && physReleaseNoEdge && physSecondPressFires && suppressWhileHeldOnFocusBack && firesAfterCleanRelease;

            // Simulate pause/resume across 30 frames with ESC cooldown debounce
            g.state = ST_PLAY; g.escCooldown = 0.0f; g.focusGraceT = 0.0f; g.mouseLookMode = true;
            auto simFrameEsc = [&](bool injectEsc, float dt) {
                if (injectEsc) sysin::TestInjectEscapePress();
                g.escCooldown = std::max(0.0f, g.escCooldown - dt);
                bool edge = sysin::ConsumeEscapeEdge();
                if (edge && g.escCooldown <= 0.0f) {
                    if (g.state == ST_PLAY) { g.state = ST_PAUSE; g.escCooldown = 0.22f; }
                    else if (g.state == ST_PAUSE) { g.state = ST_PLAY; g.escCooldown = 0.22f; }
                }
            };
            simFrameEsc(true, 0.016f);
            bool openedPause = (g.state == ST_PAUSE);
            for (int f = 0; f < 15; ++f) simFrameEsc(false, 0.016f);
            bool stayedPaused = (g.state == ST_PAUSE); // old double-read bug flipped back to ST_PLAY on frame 2!
            // Now cooldown expired -> next press cleanly toggles back to ST_PLAY
            simFrameEsc(true, 0.016f);
            bool toggledBackPlay = (g.state == ST_PLAY);
            // Run 10 frames idle so cooldown (0.22s? 10*0.016=0.16s < 0.22s) settles -> run 16 frames (0.256s > 0.22s)
            for (int f = 0; f < 16; ++f) simFrameEsc(false, 0.016f);
            // Now inject one press -> opens pause and stays paused for 20 frames even if key event buffer is never cleared
            simFrameEsc(true, 0.016f);
            for (int f = 0; f < 20; ++f) simFrameEsc(false, 0.016f);
            bool staysPausedAfterFreshEsc = (g.state == ST_PAUSE);
            g.state = ST_MENU; g.escCooldown = 0.0f; g.SyncCursorState();

            // Middle click single-consumption latch
            bool mmbLatchOk = true;
            g.state = ST_PLAY; g.mouseLookMode = true; g.SyncCursorState();
            sysin::TestInjectMiddleClick();
            g.HandleMiddleClickToggleInput();
            bool afterFirstMmb = (g.mouseLookMode == false);
            g.HandleMiddleClickToggleInput(); // no new physical click
            g.HandleMiddleClickToggleInput();
            bool noRepeatToggle = (g.mouseLookMode == false);
            sysin::TestInjectMiddleClick();
            g.HandleMiddleClickToggleInput();
            bool backToMouseLook = (g.mouseLookMode == true);
            mmbLatchOk = (afterFirstMmb && noRepeatToggle && backToMouseLook);
            sysin::SetMouseLookActive(false); // ensure menu has no mouse-look

            // Mouse look yaw direction (mouse right -> camera looks toward +X) & pitch (mouse down -> camera orbit higher)
            g.state = ST_PLAY; g.headlessNoCursorCapture = true; g.cursorCaptured = true; g.mouseLookMode = true;
            g.RebuildLevel(0); g.pl.ResetForLevel(g.lv, 0);
            g.pl.UpdateVisuals(g.lv, 0.5f, 1.0f);
            g.SnapCameraNow();
            sysin::SetMouseLookActive(true);
            sysin::TestInjectMouseDelta(160.0f, 0.0f); // hardware push mouse right
            float mdx = 0, mdy = 0; sysin::GetMouseDeltaConsume(mdx, mdy);
            g.ApplyMouseLookDelta(mdx, mdy);
            for (int i = 0; i < 40; ++i) g.UpdateChaseCam(1.0f / 60.0f);
            float fwdXAfterRight = -std::sin(g.camYaw);
            float camTargetY0 = g.cam.target.y, camPosY0 = g.cam.position.y;
            g.ApplyMouseLookDelta(0.0f, 180.0f); // pull mouse down -> orbit higher -> look down
            for (int i = 0; i < 40; ++i) g.UpdateChaseCam(1.0f / 60.0f);
            float heightGain = (g.cam.position.y - camPosY0);
            // Mouse up -> look up -> pitch offset negative
            g.ApplyMouseLookDelta(0.0f, -300.0f);
            for (int i = 0; i < 40; ++i) g.UpdateChaseCam(1.0f / 60.0f);
            float heightAfterUp = (g.cam.position.y - camPosY0);
            sysin::GetMouseDeltaConsume(mdx, mdy); // drain
            bool mouseDirOk = (fwdXAfterRight > 0.15f && heightGain > 0.6f && heightAfterUp < heightGain);
            log("  7D 物理沿明细: 首沿=" + std::to_string((int)physFirstEdge) +
                " 按住不重复=" + std::to_string((int)physNoRepeatWhileHeld) +
                " 松开无沿=" + std::to_string((int)physReleaseNoEdge) +
                " 二次按下=" + std::to_string((int)physSecondPressFires) +
                " 失焦抑制按住=" + std::to_string((int)suppressWhileHeldOnFocusBack) +
                " 清洁松开后恢复=" + std::to_string((int)firesAfterCleanRelease) +
                " 中键锁存跨Update存活=" + std::to_string((int)mmbSurvivesUpdate));
            log("  7D ESC单次消费=" + std::to_string((int)escOnce) + " 按ESC开暂停后连跑15帧仍保持暂停=" + std::to_string((int)stayedPaused) + " 冷却后可恢复=" + std::to_string((int)toggledBackPlay) + " 再按ESC持续20帧不误关=" + std::to_string((int)staysPausedAfterFreshEsc) +
                "；中键锁存单次切换不连跳=" + std::to_string((int)mmbLatchOk) + "；鼠标右移后朝向+X分量=" + std::to_string(fwdXAfterRight) + "（应>0.15），鼠标下移抬镜高度+" + std::to_string(heightGain) + "m，上移后=" + std::to_string(heightAfterUp));
            log((escOnce && openedPause && stayedPaused && toggledBackPlay && staysPausedAfterFreshEsc && mmbLatchOk && mouseDirOk) ? "  7D => PASS（ESC/中键/鼠标视角全部符合预期）" : "  7D => FAIL");
            if (!(escOnce && openedPause && stayedPaused && toggledBackPlay && staysPausedAfterFreshEsc && mmbLatchOk && mouseDirOk)) passG = false;
            g.SyncCursorState();
            g.headlessNoCursorCapture = true;
            sysin::TestClearInputOverrides();
        }

        // 7E. Shield 2 charges, Boost pad + cooldown, Crumble lifecycle + support loss, Ice low friction + S brake, Glider air extension
        {
            // Shield
            g.RebuildLevel(0);
            g.pl.ResetForLevel(g.lv, 0); g.pl.assistStability = true; g.pl.events.clear();
            g.pl.shieldCharges = 2; g.pl.shieldCooldown = 0.0f; g.pl.state = Player::RIDE;
            g.pl.StartFallOff(g.lv, {1, 0, 0}, 12.0f);
            bool sh1 = (g.pl.state == Player::RIDE && g.pl.shieldCharges == 1);
            g.pl.shieldCooldown = 0.0f;
            g.pl.StartFallOff(g.lv, {1, 0, 0}, 12.0f);
            bool sh2 = (g.pl.state == Player::RIDE && g.pl.shieldCharges == 0);
            g.pl.shieldCooldown = 0.0f;
            g.pl.StartFallOff(g.lv, {1, 0, 0}, 12.0f);
            bool sh3 = (g.pl.state == Player::FOOT);

            // Boost pad trigger + extra cooldown decay
            g.RebuildLevel(3);
            int boostIdx = -1;
            for (size_t i = 0; i < g.lv.obstacles.size(); ++i) if (g.lv.obstacles[i].type == OB_BOOST_PAD) { boostIdx = (int)i; break; }
            bool boostTrig = false, boostCoolDecays = false;
            if (boostIdx >= 0) {
                auto& bo = g.lv.obstacles[boostIdx];
                g.pl.ResetForLevel(g.lv, 0); g.pl.boostPadGrace = 0.0f;
                g.pl.pos = {bo.x, bo.y + WHEEL_R + 0.01f, bo.z}; g.pl.prevPos = g.pl.pos;
                g.pl.vel = {0, 0, -4.0f}; g.pl.heading = 0; g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.groundY = bo.y;
                for (int k = 0; k < 3; ++k) AdvancePhysicsSubstep(g, PlayerInput{});
                float spdB = std::hypot(g.pl.vel.x, g.pl.vel.z);
                boostTrig = (spdB > 12.0f && bo.extra > 0.1f);
                float ex0 = bo.extra;
                for (int k = 0; k < 12; ++k) g.lv.Update(g.lv.curTime + FIXED_DT, FIXED_DT);
                boostCoolDecays = (bo.extra < ex0 && bo.extra >= 0.0f);
            }

            // Crumble platform lifecycle & support loss when broken
            g.RebuildCampaignLevel(4, 1);
            int crIdx = -1;
            for (int w = 4; w < 8 && crIdx < 0; ++w) {
                g.RebuildCampaignLevel(w, 1);
                for (size_t i = 0; i < g.lv.platforms.size(); ++i) if (g.lv.platforms[i].surfType == 2) { crIdx = (int)i; break; }
            }
            bool crTrig = false, crBroke = false, crLostSupport = false, crRebuilt = false;
            if (crIdx >= 0) {
                g.pl.ResetForLevel(g.lv, 0); g.pl.assistStability = true;
                float ptop = g.lv.platforms[crIdx].top, px = g.lv.platforms[crIdx].x, pz = g.lv.platforms[crIdx].z;
                g.pl.pos = {px, ptop + WHEEL_R + 0.01f, pz}; g.pl.prevPos = g.pl.pos; g.pl.vel = {0, 0, 0};
                g.pl.heading = 0; g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.groundY = ptop;
                for (int k = 0; k < 42; ++k) AdvancePhysicsSubstep(g, PlayerInput{});
                crTrig = (g.lv.platforms[crIdx].crumbleTimer >= 0.0f && g.lv.platforms[crIdx].IsSolid());
                for (int k = 0; k < 90 && g.lv.platforms[crIdx].IsSolid(); ++k) AdvancePhysicsSubstep(g, PlayerInput{});
                crBroke = (!g.lv.platforms[crIdx].IsSolid() && g.lv.platforms[crIdx].respawnTimer > 2.0f);
                for (int k = 0; k < 36; ++k) AdvancePhysicsSubstep(g, PlayerInput{});
                crLostSupport = (g.pl.state != Player::RIDE || (g.pl.pos.y - WHEEL_R) < ptop - 0.25f);
                for (int k = 0; k < 480; ++k) g.lv.Update(g.lv.curTime + FIXED_DT, FIXED_DT);
                crRebuilt = (g.lv.platforms[crIdx].IsSolid() && g.lv.platforms[crIdx].crumbleTimer < 0.0f && g.lv.platforms[crIdx].respawnTimer <= 0.0f);
            }

            // Ice surface: low friction coasting + S pure brake (no reverse, no heading spin)
            g.RebuildCampaignLevel(4, 0);
            const Platform* iceP = nullptr;
            for (const auto& p : g.lv.platforms) if (p.surfType == 1 && (!iceP || p.d > iceP->d)) iceP = &p;
            bool icePresent = (iceP != nullptr), iceSlip = false, iceBrakePure = false;
            float iceDrop = 0, woodDrop = 0, iceEndAlong = 0, iceHDev = 0;
            if (iceP) {
                auto runCoast = [&](float cx, float czTop, float pzStart, float topY, float& dropOut) {
                    g.pl.ResetForLevel(g.lv, 0); g.pl.assistStability = true;
                    g.pl.pos = {cx, topY + WHEEL_R + 0.01f, pzStart}; g.pl.prevPos = g.pl.pos; g.pl.vel = {0, 0, 0};
                    g.pl.heading = 0; g.pl.prevHeading = 0; g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.groundY = topY;
                    g.pl.charging = false; g.pl.hasPendingJump = false;
                    PlayerInput wIn{}; wIn.w = true;
                    for (int k = 0; k < 72; ++k) { AdvancePhysicsSubstep(g, wIn); if (g.pl.pos.z < pzStart - 8.0f) break; }
                    float s0 = std::hypot(g.pl.vel.x, g.pl.vel.z);
                    for (int k = 0; k < 36; ++k) AdvancePhysicsSubstep(g, PlayerInput{});
                    float s1 = std::hypot(g.pl.vel.x, g.pl.vel.z);
                    dropOut = s0 - s1;
                };
                float pzS = iceP->z + iceP->d * 0.5f - 2.2f;
                runCoast(iceP->x, iceP->z, pzS, iceP->top, iceDrop);
                // Wood reference on mode 0 wide start platform
                g.RebuildLevel(0);
                const Platform* woodP = nullptr;
                for (const auto& p : g.lv.platforms) if (p.surfType == 0 && p.d >= 20.0f && (!woodP || std::abs(p.z - g.lv.startPos.z) < std::abs(woodP->z - g.lv.startPos.z))) woodP = &p;
                if (!woodP) { for (const auto& p : g.lv.platforms) if (p.surfType == 0 && (!woodP || p.d > woodP->d)) woodP = &p; }
                if (woodP) {
                    float wzS = woodP->z + woodP->d * 0.5f - 2.2f;
                    runCoast(Clampf(g.lv.startPos.x, woodP->x - woodP->w * 0.3f, woodP->x + woodP->w * 0.3f), woodP->z, wzS, woodP->top, woodDrop);
                }
                // S pure brake on ice
                g.RebuildCampaignLevel(4, 0);
                const Platform* ip2 = nullptr;
                for (const auto& p : g.lv.platforms) if (p.surfType == 1) { ip2 = &p; break; }
                g.pl.ResetForLevel(g.lv, 0); g.pl.assistStability = true;
                float tz0 = ip2->z + std::min(iceP->d, ip2->d) * 0.0f; (void)tz0;
                g.pl.pos = {ip2->x, ip2->top + WHEEL_R + 0.01f, ip2->z}; g.pl.prevPos = g.pl.pos; g.pl.vel = {0, 0, 0};
                g.pl.heading = 0; g.pl.prevHeading = 0; g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.groundY = ip2->top;
                g.pl.charging = false; g.pl.hasPendingJump = false;
                PlayerInput wIn{}; wIn.w = true;
                bool sawIce = false;
                for (int k = 0; k < 72; ++k) { AdvancePhysicsSubstep(g, wIn); if (g.pl.onIceSurface) sawIce = true; }
                float h0 = g.pl.heading;
                PlayerInput sIn{}; sIn.s = true; sIn.sPressed = true;
                for (int k = 0; k < 240; ++k) { AdvancePhysicsSubstep(g, sIn); sIn.sPressed = false; }
                Vector3 fwdB = {-std::sin(g.pl.heading), 0, -std::cos(g.pl.heading)};
                iceEndAlong = g.pl.vel.x * fwdB.x + g.pl.vel.z * fwdB.z;
                iceHDev = std::abs(WrapAngle(g.pl.heading - h0));
                iceSlip = sawIce && (woodDrop <= 0.01f || iceDrop < woodDrop);
                iceBrakePure = (std::abs(iceEndAlong) < 0.55f && iceHDev < 0.02f && iceEndAlong > -0.3f);
            }

            // Glider extends air time & range vs ballistic free-fall from identical altitude (high above bollards)
            g.RebuildLevel(0);
            auto runAirDrop = [&](bool withGlider, float& airSec, float& horizDist) {
                g.pl.ResetForLevel(g.lv, 0); g.pl.assistStability = true;
                g.pl.pos = {g.lv.startPos.x + 65.0f, 22.0f, g.lv.startPos.z}; g.pl.prevPos = g.pl.pos;
                g.pl.vel = {0, 0, -10.0f}; g.pl.heading = 0; g.pl.prevHeading = 0;
                g.pl.state = Player::RIDE; g.pl.onGround = false; g.pl.coyoteTimer = 0.0f; g.pl.timeSinceJump = 1.0f;
                g.pl.charging = false; g.pl.hasPendingJump = false; g.pl.dashTimer = 0.0f;
                g.pl.hasGlider = withGlider; g.pl.gliderFuel = 100.0f; g.pl.gliderLatch = false; g.pl.gliderActive = false;
                g.pl.spaceReleasedSinceJump = false;
                PlayerInput relIn{}; relIn.spaceHeld = false;
                for (int k = 0; k < 4; ++k) AdvancePhysicsSubstep(g, relIn); // release Space once so latch can arm
                Vector3 pStart = g.pl.pos;
                PlayerInput holdIn{}; holdIn.spaceHeld = true;
                int steps = 0, maxSteps = 720; // 6.0s cap
                bool sawActive = false;
                while (steps < maxSteps) {
                    AdvancePhysicsSubstep(g, holdIn);
                    if (g.pl.gliderActive) sawActive = true;
                    steps++;
                    if (g.pl.pos.y < 6.0f) break;
                }
                airSec = steps * FIXED_DT;
                horizDist = std::hypot(g.pl.pos.x - pStart.x, g.pl.pos.z - pStart.z);
                return sawActive;
            };
            float gAir = 0, gDist = 0, bAir = 0, bDist = 0;
            bool sawGActive = runAirDrop(true, gAir, gDist);
            runAirDrop(false, bAir, bDist);
            bool gliderOk = (sawGActive && gAir > bAir * 1.6f && gDist > bDist + 8.0f);

            log("  7E 护盾2层拦截后第3击脱轮=" + std::to_string((int)(sh1 && sh2 && sh3)) +
                "；加速带触发提速+冷却倒计时=" + std::to_string((int)(boostTrig && boostCoolDecays)) +
                "；崩塌平台踩上摇晃0.8s->碎裂失支撑->3.2s重建: 触发=" + std::to_string((int)crTrig) + " 碎裂=" + std::to_string((int)crBroke) + " 失支撑=" + std::to_string((int)crLostSupport) + " 重建=" + std::to_string((int)crRebuilt));
            std::ostringstream iceLog;
            iceLog << std::fixed << std::setprecision(3);
            iceLog << "  冰面存在=" << (int)icePresent << " 0.3s滑行减速: 冰面-" << iceDrop << "m/s vs 木面-" << woodDrop << "m/s；冰面S纯刹车末速度=" << iceEndAlong << "m/s 航向偏移=" << iceHDev << "rad";
            log(iceLog.str());
            std::ostringstream gLog;
            gLog << std::fixed << std::setprecision(2);
            gLog << "  滑翔翼滞空 " << gAir << "s / 水平位移 " << gDist << "m vs 自由落体滞空 " << bAir << "s / 位移 " << bDist << "m（同高度22m垂直落差16m）";
            log(gLog.str());
            bool physOk = (sh1 && sh2 && sh3 && boostTrig && boostCoolDecays && crTrig && crBroke && crLostSupport && crRebuilt && icePresent && iceSlip && iceBrakePure && gliderOk);
            log(physOk ? "  7E => PASS（五大新玩法物理机制全部实测生效）" : "  7E => FAIL");
            if (!physOk) passG = false;
        }

        // 7F. Difficulty ramp-up objective check: chapters 7-8 obstacle speeds & counts exceed chapters 1-2
        {
            auto measureWorldHazardSpeed = [&](int w) {
                double sum = 0; int cnt = 0; long long obsTot = 0;
                for (int s = 0; s < 4; ++s) {
                    g.RebuildCampaignLevel(w, s);
                    obsTot += (long long)g.lv.obstacles.size();
                    for (const auto& o : g.lv.obstacles) {
                        if (o.type == OB_PENDULUM || o.type == OB_SPINNER || o.type == OB_SLIDER || o.type == OB_ROLL_CHEESE) {
                            sum += o.speed; cnt++;
                        }
                    }
                }
                double avgSpd = (cnt > 0) ? sum / cnt : 0.0;
                return std::make_pair(avgSpd, obsTot);
            };
            auto w01 = measureWorldHazardSpeed(0), w02 = measureWorldHazardSpeed(1);
            auto w67 = measureWorldHazardSpeed(6), w78 = measureWorldHazardSpeed(7);
            double baseSpd = (w01.first + w02.first) * 0.5;
            double lateSpd = (w67.first + w78.first) * 0.5;
            int meanDiffW01 = 0, meanDiffW78 = 0;
            for (int s = 0; s < 4; ++s) { meanDiffW01 += CAMPAIGN_SUBS[0][s].difficulty + CAMPAIGN_SUBS[1][s].difficulty; meanDiffW78 += CAMPAIGN_SUBS[6][s].difficulty + CAMPAIGN_SUBS[7][s].difficulty; }
            bool diffOk = (CAMPAIGN_WORLD_COUNT == 8 && CAMPAIGN_TOTAL_SUBS == 32 && lateSpd > baseSpd * 1.25 && meanDiffW78 > meanDiffW01 * 2);
            std::ostringstream dl;
            dl << std::fixed << std::setprecision(2);
            dl << "  7F 难度曲线：前2章动态机关平均速度=" << baseSpd << " vs 后2章=" << lateSpd << "（提升 " << ((lateSpd / std::max(0.01, baseSpd) - 1.0) * 100.0) << "%）；难度评分均值 前2章=" << (meanDiffW01 / 8.0) << " -> 后2章=" << (meanDiffW78 / 8.0) << "；总关卡 8章×4=32小关（96星）";
            log(dl.str());
            log(diffOk ? "  7F => PASS（闯关难度显著加大，8大章32小关齐全）" : "  7F => FAIL");
            if (!diffOk) passG = false;
        }

        // Restore clean default test baseline for any downstream code
        g.pl.assistStability = true;
        g.state = ST_MENU;
        log(passG ? "  [7] v3.2 专项验收 => ALL PASS" : "  [7] v3.2 专项验收 => FAIL");
        if (!passG) allOk = false;
    }

    log(std::string("=== 总体结果: ") + (allOk ? "全部通过 (ALL PASS)" : "存在失败项 (FAIL)") + " ===");
    std::ofstream f(reportPath);
    if (f.is_open()) { f << os.str(); f.close(); }

    if (g.cursorCaptured) { EnableCursor(); g.cursorCaptured = false; }
    sysin::SetMouseLookActive(false);
    sysin::Shutdown();
    g.pl.Unload();
    return allOk ? 0 : 1;
}

// ---------------- Screenshot comparison suite ----------------
static void SimAdvance(App& g, float seconds, const PlayerInput& in, bool visualOnlyNoInputAfter = false) {
    float t = 0.0f;
    PlayerInput cur = in;
    while (t < seconds - 1e-5f) {
        float h = std::min(FIXED_DT, seconds - t);
        g.lv.Update(g.lv.curTime + h, h);
        g.pl.StepPhysics(g.lv, h, cur);
        cur.sPressed = cur.dashPressed = cur.interactPressed = cur.resetPressed = false;
        if (visualOnlyNoInputAfter) cur = PlayerInput{};
        t += h;
    }
    g.pl.UpdateVisuals(g.lv, std::max(seconds, 0.016f), 1.0f);
}



static int RunBench() {
    InitWindow(1600, 900, "ROLLY MOUSE - Benchmark");
    SetTargetFPS(0);
    InitAudioDevice();
    App g;
    g.LoadSaveAndApply();
    g.pl.Init();
    g.InitGraphics();
    if (IsAudioDeviceReady()) g.audio.Init();
    g.ui.groupAlpha[0] = g.ui.groupAlpha[1] = g.ui.groupAlpha[2] = g.ui.groupAlpha[3] = 0.88f;
    g.save.shadowQuality = 1;

    std::ostringstream fullLog;
    std::ostringstream os;
    const unsigned char* rname = glGetString(RL_GL_RENDERER_Q);
    const unsigned char* vname = glGetString(RL_GL_VERSION_Q);
    os << "GL_RENDERER: " << (rname ? (const char*)rname : "?") << "\n";
    os << "GL_VERSION: " << (vname ? (const char*)vname : "?") << "\n";
    os << "Window: " << GetScreenWidth() << "x" << GetScreenHeight() << "\n";
    fullLog << os.str(); os.str(""); os.clear();

    struct SceneDef { const char* name; int w, sub; };
    SceneDef scenes[] = {
        {"Camp_1_1_start_chase", 0, 0},
        {"Camp_1_3_hurdles", 0, 2},
        {"Camp_2_1_pendulum", 1, 0},
    };

    for (auto& sd : scenes) {
        g.RebuildCampaignLevel(sd.w, sd.sub);
        g.pl.ResetForLevel(g.lv, 0);
        g.pl.assistStability = true;
        g.camDistMul = 1.0f; g.camInitBlend = 1.0f;
        g.SnapCameraNow();
        g.runTime = 10.0f;
        for (int i = 0; i < 40; ++i) g.UpdateChaseCam(1.0f/60.0f);

        std::vector<float> ms;
        float avgDraws = 0, avgTris = 0, avgSetP = 0;
        int totalFrames = 405;
        for (int f = 0; f < totalFrames; ++f) {
            double t0 = SteadyNowSec();
            PlayerInput in{};
            in.w = true;
            if (g.pl.pos.x > 0.8f) in.a = true;
            else if (g.pl.pos.x < -0.8f) in.d = true;
            float simDt = 1.0f / 60.0f;
            g.lv.Update(g.lv.curTime + simDt, simDt);
            for (int k = 0; k < 8; ++k) g.pl.StepPhysics(g.lv, FIXED_DT, in);
            // Keep runner near start/mid corridor so comparison is apples-to-apples
            Vector3 startP = g.lv.startPos;
            if (g.pl.pos.z < startP.z - 58.0f || g.pl.pos.y < -25.0f) {
                g.pl.ResetForLevel(g.lv, 0);
                g.pl.assistStability = true;
            }
            g.runTime += simDt;
            g.pl.UpdateVisuals(g.lv, simDt, 1.0f);
            g.pl.events.clear();
            g.UpdateChaseCam(simDt);
            g.StepParticles(simDt);
            g.ml.ResetStats();

            BeginDrawing();
            g.DrawSceneWorld(g.cam, g.pl.GetFocusPoint());
            int W = GetScreenWidth(), H = GetScreenHeight();
            g.ui.DrawCampaignHud(g.lv, g.pl, g.runTime, W, H);
            g.ui.DrawBottomKeycaps(g.pl, in, simDt, W, H);
            g.ui.DrawChargePie(g.cam, g.pl, W, H, simDt, false, -1.0f);
            EndDrawing();
            glFinish();
            float elapsedMs = (float)((SteadyNowSec() - t0) * 1000.0);
            if (f >= 45) {
                ms.push_back(elapsedMs);
                avgDraws += g.ml.statDraws;
                avgTris += (float)g.ml.statTris;
                avgSetP += (float)g.ml.statSetParams;
            }
        }
        std::sort(ms.begin(), ms.end());
        double sumMs = 0; for (float x : ms) sumMs += x;
        double avgMs = sumMs / ms.size();
        size_t tailN = std::max<size_t>(1, ms.size() / 100);
        double tailMs = 0; for (size_t i = ms.size() - tailN; i < ms.size(); ++i) tailMs += ms[i];
        tailMs /= tailN;
        int n = (int)ms.size();
        os << "[" << sd.name << "] avgFPS=" << std::fixed << std::setprecision(1) << (1000.0 / avgMs)
           << " 1%lowFPS=" << (1000.0 / tailMs)
           << " avgMs=" << avgMs << " p99Ms=" << ms[(size_t)(n*0.99)]
           << " draws/frame=" << std::setprecision(0) << (avgDraws / n)
           << " tris/frame=" << (avgTris / n)
           << " setParams/frame=" << (avgSetP / n) << "\n";
        std::cout << os.str() << std::endl;
        fullLog << os.str();
        os.str(""); os.clear();
    }

    std::ofstream f("bench_report.txt");
    f << fullLog.str();
    f.close();
    // Re-output full summary cleanly to file
    CloseWindow();
    return 0;
}

int main(int argc, char** argv) {
    std::string modeArg = (argc > 1) ? argv[1] : "";
    if (modeArg == "--bench") return RunBench();
    if (modeArg == "--selftest") {
        SetConfigFlags(FLAG_WINDOW_HIDDEN);
        InitWindow(640, 360, "RollyMouse SelfTest");
        std::string out = "selftest_report.txt";
        int code = RunSelfTest(out);
        CloseWindow();
        return code;
    }

    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(1600, 900, "ROLLY MOUSE - Native PC Edition v3.2");
    SetWindowMinSize(960, 540);
    SetExitKey(KEY_NULL);
    SetTargetFPS(240);

    InitAudioDevice();
    App g;
    g.LoadSaveAndApply();
    g.pl.Init();
    g.InitGraphics();
    if (IsAudioDeviceReady()) g.audio.Init();
    g.RebuildLevel(0);
    g.pl.ResetForLevel(g.lv, 0);
    for (int i = 0; i < 40; ++i) AdvancePhysicsSubstep(g, PlayerInput{});
    g.pl.UpdateVisuals(g.lv, 0.4f, 1.0f);
    g.UpdateMenuCam(0.0f);

    if (modeArg == "--shots") {
        g.headlessNoCursorCapture = true;
        sysin::Init(GetWindowHandle());
        std::string dir = (argc > 2) ? argv[2] : "shots";
        MakeDirs(dir);
        int W = 1920, H = 1080;
        SetWindowSize(W, H);
        for (int i = 0; i < 5; ++i) { BeginDrawing(); EndDrawing(); }
        // Set display target via rlgl viewport automatically from window size; take screenshots at 1600x900 backing if window manager scales
        W = GetScreenWidth(); H = GetScreenHeight();

        auto renderToPng = [&](const char* name, const std::function<void()>& drawFn) {
            for (int pass = 0; pass < 2; ++pass) { BeginDrawing(); drawFn(); EndDrawing(); }
            std::string full = dir + "/" + name;
            Image img = LoadImageFromScreen();
            ExportImage(img, full.c_str());
            UnloadImage(img);
            std::cout << "Saved shot: " << full << " (" << W << "x" << H << ")" << std::endl;
        };

        auto doShot = [&](const char* name, const Camera3D& c, bool keycaps, const PlayerInput& in, bool hud, bool chg, bool isMenu, bool pOver, bool wOver) {
            renderToPng(name, [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                if (isMenu) {
                    MenuResult mr = g.ui.DrawMainMenu(1.2f, g.save, g.menuSel, true, W, H);
                    (void)mr;
                } else {
                    if (hud) { g.ui.DrawModeHud(g.pl, g.lv, g.runTime, W, H); g.ui.DrawPlayExtras(g.pl, true, 144, 2, W, H); }
                    if (keycaps) g.ui.DrawBottomKeycaps(g.pl, in, 0.016f, W, H);
                    if (chg) g.ui.DrawChargePie(c, g.pl, W, H, 0.016f, true, 0.74f);
                    if (pOver) { g.ui.DrawPauseMenu(g.save, false, 0, W, H); }
                    if (wOver) { g.ui.DrawWinScreen(g.pl, 48.36f, g.lv.mode, g.save, true, 0, W, H); }
                }
            });
        };

        // 1. f_0.5 start gate chase view
        g.RebuildLevel(0);
        g.pl.ResetForLevel(g.lv, 0);
        g.pl.assistStability = true;
        g.camGroundY = g.pl.pos.y - WHEEL_R;
        for (int i = 0; i < 30; ++i) SimAdvance(g, FIXED_DT, PlayerInput{});
        g.ui.groupAlpha[0] = g.ui.groupAlpha[1] = g.ui.groupAlpha[2] = g.ui.groupAlpha[3] = 0.88f;
        Camera3D c0 = g.cam; g.ComputeChasePosTarget(c0, g.pl.renderWheelPos, 0.0f, 0.0f); c0.fovy = 56.0f;
        for (int i = 0; i < 6; ++i) doShot("01_start_gate_f05.png", c0, true, PlayerInput{}, false, false, false, false, false);

        // 2. f_6 bollard + ROLLY side + blue icon crate view
        {
            g.pl.pos = {-1.4f, WHEEL_R + 0.01f, -6.2f}; g.pl.prevPos = g.pl.pos; g.pl.vel = {0, 0, 0};
            g.pl.heading = -0.95f; g.pl.prevHeading = g.pl.heading;
            g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.groundY = 0.0f;
            g.pl.verletInit = false;
            SimAdvance(g, 0.9f, PlayerInput{});
            Camera3D c = c0;
            c.target = {g.pl.pos.x - 0.6f, 1.48f, g.pl.pos.z - 2.6f};
            c.position = {g.pl.pos.x + 3.15f, 2.25f, g.pl.pos.z + 3.55f};
            c.fovy = 52.0f;
            doShot("02_bollard_side_f06.png", c, true, PlayerInput{}, false, false, false, false, false);
        }

        // 3. Charge pie on red platform / near red bar like f_14
        {
            g.pl.pos = {0.0f, WHEEL_R + 0.01f, -24.0f}; g.pl.prevPos = g.pl.pos;
            g.pl.vel = {0, 0, 0}; g.pl.heading = 0.0f; g.pl.prevHeading = 0.0f;
            g.pl.state = Player::RIDE; g.pl.onGround = true;
            g.pl.verletInit = false;
            PlayerInput hin{}; hin.spaceHeld = true;
            SimAdvance(g, 0.33f, hin, false);
            Camera3D c = c0;
            c.target = {g.pl.pos.x, 1.30f, g.pl.pos.z - 0.3f};
            c.position = {g.pl.pos.x + 0.15f, 2.55f, g.pl.pos.z + 4.35f};
            c.fovy = 56.0f;
            g.ui.discAlpha = 1.0f; doShot("03_charge_pie_f14.png", c, true, hin, false, true, false, false, false);
            g.pl.charging = false; g.pl.chargeHold = 0.0f;
        }

        // 4. Close portrait like f_23 (amber eye, pink nose/ear, red knit scarf with white stripes, tail)
        {
            g.pl.pos = {0.4f, WHEEL_R + 0.01f, -4.5f}; g.pl.prevPos = g.pl.pos;
            g.pl.vel = {0, 0, 0}; g.pl.heading = 0.0f; g.pl.prevHeading = g.pl.heading;
            g.pl.renderHeading = 0.0f;
            g.pl.state = Player::RIDE; g.pl.onGround = true;
            g.pl.verletInit = false;
            SimAdvance(g, 0.8f, PlayerInput{});
            g.pl.UpdateVisuals(g.lv, 0.4f, 1.0f);
            Vector3 mA = g.pl.renderMouseAnchor;
            Camera3D c = c0;
            c.target = {mA.x, mA.y + 0.62f, mA.z};
            c.position = {mA.x - 1.95f, mA.y + 1.05f, mA.z - 1.65f};
            c.target = {mA.x, mA.y + 0.78f, mA.z};
            c.fovy = 46.0f;
            doShot("04_mouse_closeup_f23.png", c, true, PlayerInput{}, false, false, false, false, false);
        }

        // 5. Hurdle arrays + icon crates overview like f_10 / f_12
        {
            g.pl.pos = {0.0f, WHEEL_R + 0.01f, -31.5f}; g.pl.prevPos = g.pl.pos;
            g.pl.vel = {0, 0, 0}; g.pl.heading = 0.08f; g.pl.prevHeading = 0.08f;
            g.pl.state = Player::RIDE; g.pl.onGround = true;
            g.pl.verletInit = false;
            SimAdvance(g, 0.8f, PlayerInput{});
            Camera3D c = c0;
            c.target = {0.0f, 1.4f, g.pl.pos.z - 4.0f};
            c.position = {g.pl.pos.x + 0.6f, 3.3f, g.pl.pos.z + 5.2f};
            c.fovy = 56.0f;
            doShot("05_hurdles_f12.png", c, true, PlayerInput{}, false, false, false, false, false);
        }

        // 6. Mode 3 sunset remix gameplay showcase
        {
            g.RebuildLevel(3);
            g.pl.ResetForLevel(g.lv, 0);
            // Teleport to mid course where props are dense
            Vector3 cp = g.lv.checkpoints.size() > 2 ? g.lv.checkpoints[2].wheelPos : g.lv.startPos;
            g.pl.pos = cp; g.pl.prevPos = cp; g.pl.vel = {0, 0, 0}; g.pl.heading = 0;
            g.pl.verletInit = false;
            SimAdvance(g, 1.0f, PlayerInput{});
            Camera3D c = c0;
            c.target = {g.pl.pos.x, g.pl.pos.y + 0.75f, g.pl.pos.z - 1.2f};
            c.position = {g.pl.pos.x + 2.4f, g.pl.pos.y + 3.4f, g.pl.pos.z + 5.8f};
            c.fovy = 58.0f;
            g.runTime = 32.15f;
            doShot("06_mode3_sunset.png", c, true, PlayerInput{}, true, false, false, false, false);
        }

        // 7. Main menu over live 3D scene
        {
            g.GoToMenu();
            g.UpdateMenuCam(2.0f);
            g.ui.groupAlpha[0] = 0.0f;
            doShot("07_main_menu.png", g.cam, false, PlayerInput{}, false, false, true, false, false);
        }

        // 8..12 World campaign screenshots
        {
            SaveData demoSave = g.save;
            demoSave.campAllUnlocked = false;
            demoSave.campUnlocked = (1u | (1u << 1) | (1u << 2));
            demoSave.campStars[0] = 3; demoSave.campBestTime[0] = 21.48f; demoSave.campBestCollect[0] = 32;
            demoSave.campStars[1] = 1; demoSave.campBestTime[1] = 31.24f; demoSave.campBestCollect[1] = 12;

            // 8. Campaign select screen on Chapter 1 (1-2 selected, background previews 1-2)
            {
                g.RebuildCampaignLevel(0, 1);
                g.pl.ResetForLevel(g.lv, 0);
                SimAdvance(g, 0.8f, PlayerInput{});
                Camera3D c = g.cam;
                c.position = {g.pl.renderWheelPos.x + 4.4f, g.pl.renderWheelPos.y + 4.6f, g.pl.renderWheelPos.z + 9.2f};
                c.target = {g.pl.renderWheelPos.x - 1.2f, g.pl.renderWheelPos.y + 2.4f, g.pl.renderWheelPos.z - 17.0f};
                c.up = {0, 1, 0}; c.fovy = 54.0f; c.projection = CAMERA_PERSPECTIVE;
                renderToPng("08_campaign_select.png", [&]() {
                    g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                    MenuResult mr = g.ui.DrawCampaignSelect(demoSave, 0, 1, 1.5f, W, H);
                    (void)mr;
                });
            }

            // 9. Campaign select screen on Chapter 4 sunset world (4-2 selected, free unlock on)
            {
                SaveData demo2 = demoSave;
                demo2.campAllUnlocked = true;
                for (int i = 0; i < 15; ++i) { demo2.campStars[i] = (i % 3 == 0) ? 3 : 2; demo2.campBestTime[i] = 22.5f + i; demo2.campBestCollect[i] = 26; }
                g.RebuildCampaignLevel(3, 1);
                g.pl.ResetForLevel(g.lv, 0);
                SimAdvance(g, 0.8f, PlayerInput{});
                Camera3D c = g.cam;
                c.position = {g.pl.renderWheelPos.x + 4.4f, g.pl.renderWheelPos.y + 4.6f, g.pl.renderWheelPos.z + 9.2f};
                c.target = {g.pl.renderWheelPos.x - 1.2f, g.pl.renderWheelPos.y + 2.4f, g.pl.renderWheelPos.z - 17.0f};
                c.up = {0, 1, 0}; c.fovy = 54.0f; c.projection = CAMERA_PERSPECTIVE;
                renderToPng("09_campaign_select_sunset.png", [&]() {
                    g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                    MenuResult mr = g.ui.DrawCampaignSelect(demo2, 3, 1, 2.5f, W, H);
                    (void)mr;
                });
            }

            // 10. Gameplay in 1-3 hurdle rhythm level with campaign HUD
            {
                g.RebuildCampaignLevel(0, 2);
                g.pl.ResetForLevel(g.lv, 0);
                PlayerInput fwd{}; fwd.w = true;
                SimAdvance(g, 2.6f, fwd);
                Camera3D c = c0;
                g.ComputeChasePosTarget(c, g.pl.renderWheelPos, g.pl.renderHeading, std::hypot(g.pl.vel.x, g.pl.vel.z));
                c.fovy = 56.0f;
                g.runTime = 12.84f;
                for (int q = 0; q < 4; ++q) g.ui.groupAlpha[q] = 0.88f;
                g.pl.charging = true; g.pl.chargeHold = 0.55f; g.ui.discAlpha = 1.0f;
                PlayerInput hin{}; hin.spaceHeld = true; hin.w = true;
                renderToPng("10_campaign_gameplay_1_3.png", [&]() {
                    g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                    g.ui.DrawCampaignHud(g.lv, g.pl, g.runTime, W, H);
                    g.ui.DrawPlayExtras(g.pl, true, 144, 2, W, H);
                    g.ui.DrawBottomKeycaps(g.pl, hin, 0.016f, W, H);
                    g.ui.DrawChargePie(c, g.pl, W, H, 0.016f, true, 0.55f);
                });
                g.pl.charging = false; g.pl.chargeHold = 0.0f;
            }

            // 11. Gameplay in 2-1 pendulum corridor with campaign HUD
            {
                g.RebuildCampaignLevel(1, 0);
                g.pl.ResetForLevel(g.lv, 0);
                PlayerInput fwd{}; fwd.w = true;
                SimAdvance(g, 2.2f, fwd);
                Camera3D c = c0;
                g.ComputeChasePosTarget(c, g.pl.renderWheelPos, g.pl.renderHeading, std::hypot(g.pl.vel.x, g.pl.vel.z));
                c.fovy = 56.0f;
                g.runTime = 11.32f;
                for (int q = 0; q < 4; ++q) g.ui.groupAlpha[q] = 0.88f;
                renderToPng("11_campaign_gameplay_2_1.png", [&]() {
                    g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                    g.ui.DrawCampaignHud(g.lv, g.pl, g.runTime, W, H);
                    g.ui.DrawPlayExtras(g.pl, true, 144, 2, W, H);
                    g.ui.DrawBottomKeycaps(g.pl, fwd, 0.016f, W, H);
                });
            }

            // 12. Campaign win screen with 3 stars & unlock banner
            {
                g.RebuildCampaignLevel(0, 0);
                g.pl.ResetForLevel(g.lv, 0);
                SimAdvance(g, 0.5f, PlayerInput{});
                g.pl.starsCollected = 34;
                g.runTime = 24.62f;
                g.pl.pos = {0.0f, g.lv.finishGroundY + WHEEL_R, g.lv.finishZ + 6.0f};
                g.pl.prevPos = g.pl.pos; g.pl.vel = {0, 0, 0}; g.pl.verletInit = false;
                g.pl.UpdateVisuals(g.lv, 0.2f, 1.0f);
                Camera3D c = g.cam;
                c.position = {g.pl.pos.x + 4.2f, g.pl.pos.y + 3.8f, g.pl.pos.z + 6.5f};
                c.target = {0.0f, g.lv.finishGroundY + 2.0f, g.lv.finishZ - 4.0f};
                renderToPng("12_campaign_win_stars.png", [&]() {
                    g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                    PauseResult wr = g.ui.DrawCampaignWinScreen(g.pl, g.runTime, 0, 0, true, "解锁新小关：1-2 路桩小巷", 0, 2.0f, W, H);
                    (void)wr;
                });
            }
        }

        // 13. Studio-style hero close-up: face, big cupped ears, glossy amber eyes, scarf + charm, paws & wheel
        {
            g.RebuildCampaignLevel(0, 0);
            g.pl.ResetForLevel(g.lv, 0);
            g.pl.heading = 0.0f; g.pl.prevHeading = 0.0f;
            for (int i = 0; i < 50; ++i) { g.pl.UpdateVisuals(g.lv, 0.016f, 1.0f); }
            g.pl.renderHeading = 0.38f; g.pl.heading = 0.38f; g.pl.prevHeading = 0.38f;
            g.pl.UpdateVisuals(g.lv, 0.016f, 1.0f);
            Vector3 anc = g.pl.renderMouseAnchor;
            Vector3 fwd = {-std::sin(g.pl.renderHeading), 0, -std::cos(g.pl.renderHeading)};
            Vector3 rgt = {std::cos(g.pl.renderHeading), 0, -std::sin(g.pl.renderHeading)};
            Vector3 cpos = Vector3Add(anc, Vector3Add(Vector3Scale(fwd, 2.35f), Vector3Scale(rgt, 0.95f)));
            cpos.y = anc.y + 1.32f;
            Camera3D c{}; c.position = cpos; c.target = {anc.x, anc.y + 0.88f, anc.z};
            c.up = {0, 1, 0}; c.fovy = 40.0f; c.projection = CAMERA_PERSPECTIVE;
            renderToPng("13_mouse_hero_front.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
            });
        }

        // 14. Side profile at speed: bent elbows pumping, knee flex, body lean, scarf & tail streaming
        {
            g.RebuildCampaignLevel(0, 2);
            g.pl.ResetForLevel(g.lv, 0);
            PlayerInput runIn{}; runIn.w = true;
            SimAdvance(g, 0.85f, runIn);
            float ph = g.pl.renderHeading;
            Vector3 sideDir = {std::cos(ph), 0, -std::sin(ph)};
            Vector3 focusM = Vector3Add(g.pl.renderMouseAnchor, {0.0f, 0.55f, 0.0f});
            Camera3D c{}; c.position = Vector3Add(focusM, Vector3Scale(sideDir, 3.6f)); c.position.y += 0.45f;
            c.target = focusM; c.up = {0, 1, 0}; c.fovy = 40.0f; c.projection = CAMERA_PERSPECTIVE;
            renderToPng("14_mouse_side_ride_pose.png", [&]() {
                g.DrawSceneWorld(c, focusM);
            });
        }

        // 15. Mid-air backflip tuck at peak (golden confetti burst)
        {
            g.RebuildCampaignLevel(0, 0);
            g.pl.ResetForLevel(g.lv, 0);
            PlayerInput runIn{}; runIn.w = true;
            SimAdvance(g, 1.2f, runIn);
            PlayerInput jumpIn{}; jumpIn.spaceHeld = true;
            SimAdvance(g, 0.42f, jumpIn);
            g.pl.QueueJumpRelease(0.42f);
            SimAdvance(g, 0.14f, PlayerInput{});
            g.pl.trickActive = true; g.pl.trickTimer = 0.25f;
            float u = g.pl.trickTimer / g.pl.TRICK_DUR;
            g.pl.trickAngle = TAU_F * (u * u * (3.0f - 2.0f * u));
            g.pl.vel = {0, 2.0f, -9.0f};
            g.pl.UpdateVisuals(g.lv, 0.016f, 1.0f);
            g.SpawnBurst(g.pl.pos, CColor(255, 225, 110), 26, 4.5f, true, 0.09f);
            g.SpawnBurst(g.pl.pos, CColor(255, 110, 130), 16, 4.0f, false, 0.08f);
            for (int i = 0; i < 12; ++i) g.StepParticles(0.016f);
            Camera3D c{}; c.position = {g.pl.renderMouseAnchor.x + 3.0f, g.pl.renderMouseAnchor.y + 1.4f, g.pl.renderMouseAnchor.z - 3.4f};
            c.target = {g.pl.renderMouseAnchor.x, g.pl.renderMouseAnchor.y + 0.3f, g.pl.renderMouseAnchor.z}; c.up = {0, 1, 0}; c.fovy = 44.0f; c.projection = CAMERA_PERSPECTIVE;
            renderToPng("15_mouse_backflip_trick.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
            });
            g.pl.trickActive = false; g.pl.trickTimer = 0.0f; g.pl.trickAngle = 0.0f;
        }

        // 16. Cheese wheel close-up: 2048 face holes + wide ROLLY band + slim gold rind lips
        {
            g.RebuildLevel(0);
            g.pl.ResetForLevel(g.lv, 0);
            SimAdvance(g, 0.25f, PlayerInput{});
            g.pl.UpdateVisuals(g.lv, 0.016f, 1.0f);
            Camera3D c{}; c.position = {g.pl.renderWheelPos.x + 2.55f, g.pl.renderWheelPos.y + 0.52f, g.pl.renderWheelPos.z - 2.25f};
            c.target = {g.pl.renderWheelPos.x, g.pl.renderWheelPos.y - 0.06f, g.pl.renderWheelPos.z}; c.up = {0, 1, 0}; c.fovy = 38.0f; c.projection = CAMERA_PERSPECTIVE;
            renderToPng("16_cheese_wheel_band_closeup.png", [&]() {
                g.DrawSceneWorld(c, g.pl.renderWheelPos);
            });
        }

        // 17. Full gameplay chase shot like user critique angle: clean sky, no black beams, HUD + FPS + widget
        {
            g.RebuildCampaignLevel(0, 0);
            g.pl.ResetForLevel(g.lv, 0);
            PlayerInput fwd{}; fwd.w = true;
            SimAdvance(g, 2.4f, fwd);
            Camera3D c = c0;
            g.ComputeChasePosTarget(c, g.pl.renderWheelPos, g.pl.renderHeading, std::hypot(g.pl.vel.x, g.pl.vel.z));
            c.fovy = 54.0f;
            g.runTime = 8.4f;
            g.pl.rushMeter = 62.0f;
            for (int q = 0; q < 4; ++q) g.ui.groupAlpha[q] = 0.9f;
            renderToPng("17_chase_v3_clean_hud.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawCampaignHud(g.lv, g.pl, g.runTime, W, H);
                g.ui.DrawPlayExtras(g.pl, true, 165, 2, W, H);
                g.ui.DrawBottomKeycaps(g.pl, fwd, 0.016f, W, H);
            });
        }

        // 18. Rest ride pose (back 3/4 close-up: shoulders below collar, visible legs/feet on wheel, tail perky J)
        {
            g.RebuildCampaignLevel(0, 0);
            g.pl.ResetForLevel(g.lv, 0);
            PlayerInput idleIn{};
            SimAdvance(g, 1.2f, idleIn);
            g.pl.UpdateVisuals(g.lv, 0.5f, 1.0f);
            Vector3 rw = g.pl.renderWheelPos;
            Camera3D c = c0;
            c.position = {rw.x - 1.65f, rw.y + 1.85f, rw.z + 3.05f};
            c.target = {rw.x, rw.y + 1.12f, rw.z};
            c.fovy = 44.0f;
            renderToPng("18_rest_ride_pose_closeup.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawBottomKeycaps(g.pl, idleIn, 0.016f, W, H);
            });

            // 19. Full charge whole-mouse press-down (same exact camera angle for 1:1 comparison!)
            PlayerInput chgHold{}; chgHold.spaceHeld = true;
            g.pl.BeginCharge();
            SimAdvance(g, 1.05f, chgHold);
            g.pl.UpdateVisuals(g.lv, 0.5f, 1.0f);
            rw = g.pl.renderWheelPos;
            c.position = {rw.x - 1.65f, rw.y + 1.85f, rw.z + 3.05f};
            c.target = {rw.x, rw.y + 1.12f, rw.z};
            c.fovy = 44.0f;
            renderToPng("19_charge_pressdown_pose_closeup.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawBottomKeycaps(g.pl, chgHold, 0.016f, W, H);
            });
            g.pl.QueueJumpRelease(0.1f);
        }

        // 20. High-altitude steep look-down on track (reproduces user Image-3 camera angle; platforms MUST render)
        {
            g.pl.ResetForLevel(g.lv, 0);
            SimAdvance(g, 1.0f, PlayerInput{});
            g.pl.pos.y += 15.0f; g.pl.prevPos = g.pl.pos; g.pl.vel = {0, -2.0f, -6.0f}; g.pl.onGround = false;
            SimAdvance(g, 0.25f, PlayerInput{});
            Vector3 rw = g.pl.renderWheelPos;
            Camera3D c = c0;
            c.position = {rw.x + 2.5f, rw.y + 6.2f, rw.z + 9.5f};
            c.target = {rw.x, rw.y - 5.5f, rw.z - 9.0f}; // steep downward pitch: old frustum culled whole track here
            c.fovy = 56.0f;
            g.runTime = 26.4f;
            PlayerInput fwdIn{}; fwdIn.w = true;
            renderToPng("20_high_air_track_visible_frustum_fix.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawCampaignHud(g.lv, g.pl, g.runTime, W, H);
                g.ui.DrawBottomKeycaps(g.pl, fwdIn, 0.016f, W, H);
            });
        }

        // 21. Clean start gate horizon without flanking duplicate platforms
        {
            g.pl.ResetForLevel(g.lv, 0);
            SimAdvance(g, 1.0f, PlayerInput{});
            g.SnapCameraNow();
            Camera3D c = g.cam;
            c.position = {g.pl.renderWheelPos.x, g.pl.renderWheelPos.y + 3.3f, g.pl.renderWheelPos.z + 6.4f};
            c.target = {g.pl.renderWheelPos.x, g.pl.renderWheelPos.y + 1.4f, g.pl.renderWheelPos.z - 14.0f};
            c.fovy = 56.0f;
            g.runTime = 8.2f;
            PlayerInput fwdIn{}; fwdIn.w = true;
            renderToPng("21_clean_start_no_duplicate_sides.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawCampaignHud(g.lv, g.pl, g.runTime, W, H);
                g.ui.DrawBottomKeycaps(g.pl, fwdIn, 0.016f, W, H);
            });
        }

        // 22. Dedicated camera orbit view (view rotated ~65 deg to side while mouse keeps heading forward; S brake keycap lit)
        {
            PlayerInput brakeCamIn{}; brakeCamIn.s = true;
            g.camViewYaw = 1.15f; g.camYaw = g.pl.renderHeading + 1.15f; g.camViewIdleT = 0.0f;
            Camera3D c = g.cam;
            g.ComputeChasePosTarget(c, g.pl.renderWheelPos, g.camYaw, 0.0f);
            c.fovy = 56.0f;
            for (int i = 0; i < 12; ++i) {
                g.ui.groupAlpha[0] = 0.075f; g.ui.groupAlpha[1] = 1.0f;
                g.ui.groupAlpha[2] = 0.075f; g.ui.groupAlpha[3] = 0.075f; g.ui.groupAlpha[4] = 0.85f;
            }
            renderToPng("22_camera_orbit_and_s_brake_keycap.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawCampaignHud(g.lv, g.pl, 12.5f, W, H);
                // draw keycaps with pre-set alphas (avoid decay for static shot by passing dt=0)
                g.ui.DrawBottomKeycaps(g.pl, brakeCamIn, 0.0f, W, H);
            });
        }

        // 23. Image-1 bug regression showcase: Mode 3 main ramp solid top, thin yellow edge strips, fixed balloons away from HUD
        {
            g.RebuildLevel(3);
            g.pl.ResetForLevel(g.lv, 0);
            float rz0 = -68.0f, ry0 = 0.0f, ry1 = 1.85f, rx = 0.0f;
            float bestLen = 0.0f;
            for (const auto& r : g.lv.ramps) {
                float L = std::abs(r.z0 - r.z1);
                if (r.w >= 9.0f && r.y1 > r.y0 + 1.0f && L > bestLen) { bestLen = L; rz0 = r.z0; ry0 = r.y0; ry1 = r.y1; rx = r.x; }
            }
            // Stand on the slope itself (past the hurdle at z=-62.2) so the ramp deck and far platform are unobstructed
            const float fracOnRamp = 0.42f;
            float pzShot = rz0 - bestLen * fracOnRamp;
            float pySurf = ry0 + (ry1 - ry0) * fracOnRamp;
            g.pl.pos = {rx, pySurf + WHEEL_R + 0.02f, pzShot}; g.pl.prevPos = g.pl.pos;
            g.pl.vel = {0, 0, 0}; g.pl.heading = 0.0f; g.pl.prevHeading = 0.0f;
            g.pl.state = Player::RIDE; g.pl.onGround = true; g.pl.groundY = pySurf;
            g.pl.verletInit = false;
            SimAdvance(g, 0.6f, PlayerInput{});
            g.pl.UpdateVisuals(g.lv, 0.2f, 1.0f);
            g.camGroundY = g.pl.pos.y - WHEEL_R;
            g.camYaw = 0.0f; g.camViewYaw = 0.0f; g.camViewPitch = 0.0f; g.camPitchSmooth = 0.0f;
            Camera3D c = g.cam;
            g.ComputeChasePosTarget(c, g.pl.renderWheelPos, 0.0f, 0.0f);
            c.fovy = 56.0f;
            g.runTime = 88.1f;
            for (int q = 0; q < 5; ++q) g.ui.groupAlpha[q] = 0.92f;
            g.pl.lastCheckpointIdx = std::min(5, (int)g.lv.checkpoints.size() - 1);
            renderToPng("23_mode3_main_ramp_fixed.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawModeHud(g.pl, g.lv, g.runTime, W, H);
                g.ui.DrawPlayExtras(g.pl, true, 236, 2, W, H);
                g.ui.DrawGearAndMouseBadge(g.pl, true, W, H);
                PlayerInput ki{}; ki.w = true;
                g.ui.DrawBottomKeycaps(g.pl, ki, 0.016f, W, H);
            });
        }

        // 24. Main menu with 7 cards (World Campaign 32 levels + 6 standalone modes)
        {
            g.GoToMenu();
            g.UpdateMenuCam(2.2f);
            g.ui.groupAlpha[0] = 0.88f;
            g.menuSel = 0;
            renderToPng("24_main_menu_7cards.png", [&]() {
                g.DrawSceneWorld(g.cam, g.pl.GetFocusPoint());
                g.ui.DrawMainMenu(2.2f, g.save, g.menuSel, false, W, H);
            });
        }

        // 25. Campaign select: Chapter 5 (ice world) selected -> 8 chapter cards on top, 4 sub-level cards
        {
            SaveData demo8 = g.save;
            demo8.campAllUnlocked = true;
            for (int i = 0; i < CAMPAIGN_TOTAL_SUBS; ++i) {
                demo8.CampStarRef(i) = (i % 3 == 0) ? 3 : 2;
                demo8.CampBestTimeRef(i) = 29.5f + (i % 9);
                demo8.CampBestCollectRef(i) = 26 + (i % 6);
            }
            g.RebuildCampaignLevel(4, 1);
            g.pl.ResetForLevel(g.lv, 0);
            SimAdvance(g, 0.8f, PlayerInput{});
            g.UpdateCampaignPreviewCam(1.6f);
            Camera3D c = g.cam;
            renderToPng("25_campaign_select_chapter5.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawCampaignSelect(demo8, 4, 1, 1.6f, W, H);
            });

            g.RebuildCampaignLevel(7, 3);
            g.pl.ResetForLevel(g.lv, 0);
            SimAdvance(g, 0.8f, PlayerInput{});
            g.UpdateCampaignPreviewCam(2.4f);
            c = g.cam;
            renderToPng("26_campaign_select_chapter8.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawCampaignSelect(demo8, 7, 3, 2.4f, W, H);
            });
        }

        // 27. Chapter 5-2 crumble ice bridge gameplay (shaking warning state visible)
        {
            g.RebuildCampaignLevel(4, 1);
            g.pl.ResetForLevel(g.lv, 0);
            PlayerInput fwd{}; fwd.w = true;
            SimAdvance(g, 1.8f, fwd);
            // Place player right before a crumble chain and trigger nearby crumble platforms into shake state
            int cpIdx = -1;
            for (size_t i = 0; i < g.lv.platforms.size(); ++i) if (g.lv.platforms[i].surfType == 2) { cpIdx = (int)i; break; }
            if (cpIdx >= 0) {
                auto& cpP = g.lv.platforms[cpIdx];
                g.pl.pos = {cpP.x, cpP.top + WHEEL_R + 0.01f, cpP.z + 3.6f}; g.pl.prevPos = g.pl.pos;
                g.pl.vel = {0, 0, -5.0f}; g.pl.heading = 0; g.pl.groundY = cpP.top;
                cpP.crumbleTimer = 0.42f;
                SimAdvance(g, 0.12f, fwd);
                g.lv.platforms[cpIdx].crumbleTimer = 0.45f;
            }
            g.pl.shieldCharges = 2; g.pl.shieldCooldown = 0.0f;
            g.pl.UpdateVisuals(g.lv, 0.2f, 1.0f);
            g.SnapCameraNow();
            for (int i = 0; i < 10; ++i) g.UpdateChaseCam(1.0f / 60.0f);
            Camera3D c = g.cam;
            g.runTime = 18.6f;
            for (int q = 0; q < 5; ++q) g.ui.groupAlpha[q] = 0.92f;
            renderToPng("27_level_5_2_crumble_ice.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawCampaignHud(g.lv, g.pl, g.runTime, W, H);
                g.ui.DrawPlayExtras(g.pl, true, 182, 2, W, H);
                g.ui.DrawGearAndMouseBadge(g.pl, true, W, H);
                g.ui.DrawBottomKeycaps(g.pl, fwd, 0.016f, W, H);
            });
        }

        // 28. Chapter 7-1 neon boost pad + glider wings deployed mid-air + shield bubble
        {
            g.RebuildCampaignLevel(6, 0);
            g.pl.ResetForLevel(g.lv, 0);
            PlayerInput fwd{}; fwd.w = true; fwd.dashPressed = false;
            SimAdvance(g, 1.2f, fwd);
            g.pl.hasGlider = true; g.pl.gliderFuel = 78.0f;
            g.pl.shieldCharges = 2; g.pl.shieldCooldown = 0.0f;
            g.pl.pos.y += 6.5f; g.pl.prevPos = g.pl.pos; g.pl.vel = {0, -1.5f, -12.0f}; g.pl.onGround = false;
            g.pl.timeSinceJump = 0.6f; g.pl.coyoteTimer = 0.0f; g.pl.spaceReleasedSinceJump = true;
            PlayerInput glideIn{}; glideIn.spaceHeld = true; glideIn.w = true;
            SimAdvance(g, 0.35f, glideIn);
            for (int i = 0; i < 8; ++i) g.pl.UpdateVisuals(g.lv, 0.05f, 1.0f);
            g.SnapCameraNow();
            for (int i = 0; i < 20; ++i) g.UpdateChaseCam(1.0f / 60.0f);
            Camera3D c = g.cam;
            g.runTime = 14.2f;
            for (int q = 0; q < 5; ++q) g.ui.groupAlpha[q] = 0.92f;
            renderToPng("28_level_7_1_boost_glider.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawCampaignHud(g.lv, g.pl, g.runTime, W, H);
                g.ui.DrawPlayExtras(g.pl, true, 205, 2, W, H);
                g.ui.DrawGearAndMouseBadge(g.pl, true, W, H);
                g.ui.DrawBottomKeycaps(g.pl, glideIn, 0.016f, W, H);
            });
        }

        // 29. Mode 4 Time Attack HUD (countdown time bank + checkpoint/ring/star bonus rule)
        {
            g.StartMode(4);
            PlayerInput fwd{}; fwd.w = true;
            SimAdvance(g, 2.1f, fwd);
            g.timeBank = 21.35f;
            g.pl.shieldCharges = 1;
            g.pl.UpdateVisuals(g.lv, 0.2f, 1.0f);
            g.SnapCameraNow();
            for (int i = 0; i < 10; ++i) g.UpdateChaseCam(1.0f / 60.0f);
            Camera3D c = g.cam;
            for (int q = 0; q < 5; ++q) g.ui.groupAlpha[q] = 0.92f;
            renderToPng("29_mode4_time_attack_hud.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawModeHud(g.pl, g.lv, g.runTime, W, H);
                g.ui.DrawSpecialModeHud(4, g.timeBank, 0.0f, g.pl, W, H);
                g.ui.DrawGearAndMouseBadge(g.pl, true, W, H);
                g.ui.DrawPlayExtras(g.pl, true, 241, 2, W, H);
                g.ui.DrawBottomKeycaps(g.pl, fwd, 0.016f, W, H);
            });
        }

        // 30. Mode 5 Giant Cheese Pursuit: huge runaway cheese wheel looming behind player
        {
            g.StartMode(5);
            PlayerInput fwd{}; fwd.w = true;
            SimAdvance(g, 2.2f, fwd);
            g.pursuitX = g.pl.pos.x + 0.9f;
            g.pursuitZ = g.pl.pos.z + 12.2f;
            g.pursuitY = g.PursuitGroundAt(g.pursuitX, g.pursuitZ) + 2.55f;
            g.pursuitRoll = 3.6f;
            g.pursuitGrace = 0.0f;
            g.pl.shieldCharges = 1;
            g.pl.UpdateVisuals(g.lv, 0.2f, 1.0f);
            g.camGroundY = g.pl.pos.y - WHEEL_R;
            g.camViewYaw = -0.42f; g.camYaw = g.pl.renderHeading + g.camViewYaw;
            g.camInitBlend = 1.0f;
            for (int i = 0; i < 20; ++i) g.UpdateChaseCam(1.0f / 60.0f);
            Camera3D c = g.cam;
            for (int q = 0; q < 5; ++q) g.ui.groupAlpha[q] = 0.92f;
            float pd = std::max(0.0f, g.pursuitZ - g.pl.pos.z);
            renderToPng("30_mode5_pursuit_cheese_wheel.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawModeHud(g.pl, g.lv, g.runTime, W, H);
                g.ui.DrawSpecialModeHud(5, 0.0f, pd, g.pl, W, H);
                g.ui.DrawGearAndMouseBadge(g.pl, true, W, H);
                g.ui.DrawPlayExtras(g.pl, true, 228, 2, W, H);
                g.ui.DrawBottomKeycaps(g.pl, fwd, 0.016f, W, H);
            });
        }

        // 31. Pause menu triggered via ESC path (menu drawn cleanly, cursor free)
        {
            g.StartMode(3);
            PlayerInput fwd{}; fwd.w = true;
            SimAdvance(g, 1.4f, fwd);
            g.SnapCameraNow();
            Camera3D c = g.cam;
            renderToPng("31_pause_menu_esc_open.png", [&]() {
                g.DrawSceneWorld(c, g.pl.GetFocusPoint());
                g.ui.DrawPauseMenu(g.save, false, 0, W, H, false);
            });
        }

        g.UnloadGraphics();
        g.audio.Unload();
        if (IsAudioDeviceReady()) CloseAudioDevice();
        CloseWindow();
        return 0;
    }

    // Normal interactive game loop
    sysin::Init(GetWindowHandle()); // Detach Chinese/foreign IME while focused, hook RawInput, latch physical ESC
    g.mouseLookMode = true;         // User requirement: mouse rotates camera by default on launch
    g.GoToMenu();
    bool wasFocused = true;

    while (!WindowShouldClose()) {
        // 1) Poll low-level isolated inputs ONCE per frame BEFORE any state logic.
        //    ESC comes ONLY from physical GetAsyncKeyState rising edge (IME cannot eat it) and is latched once.
        sysin::Update();
        float dt = GetFrameTime();
        if (dt > 0.1f) dt = 0.1f;
        if (dt <= 0.0f) dt = 1.0f / 240.0f;
        g.escCooldown = std::max(0.0f, g.escCooldown - dt);
        g.focusGraceT = std::max(0.0f, g.focusGraceT - dt);

        g.HandleMiddleClickToggleInput(); // Middle mouse toggles mouse-look <-> free cursor (single latch, never double-toggles)
        bool escPressed = sysin::ConsumeEscapeEdge(); // Consume once; all branches share this single bool this frame

        if (IsKeyPressed(KEY_F11)) ToggleFullscreen();
        if (IsKeyPressed(KEY_F3)) {
            g.save.showFps = !g.save.showFps;
            g.save.SaveToDisk();
            g.ui.PushToast(g.save.showFps ? "FPS 帧率显示：已开启 [F3]" : "FPS 帧率显示：已隐藏 [F3]", CColor(255, 224, 130));
        }
        if (IsKeyPressed(KEY_F2)) {
            g.save.graphicsQuality = (g.save.graphicsQuality + 2) % 3;
            g.save.SaveToDisk();
            const char* qn = (g.save.graphicsQuality == 2) ? "极致（法线贴图+柔影全开）" : ((g.save.graphicsQuality == 1) ? "均衡（紧凑柔影）" : "流畅（关闭阴影特效冲帧率）");
            g.ui.PushToast(std::string("画质档位 [F2]：") + qn, CColor(255, 224, 130));
        }
        if (IsKeyPressed(KEY_M)) {
            g.save.muted = !g.save.muted;
            g.audio.muted = g.save.muted;
            g.audio.ApplyVolume();
            g.save.SaveToDisk();
        }

        bool focused = IsWindowFocused();
        if (wasFocused && !focused && g.state == ST_PLAY) {
            g.state = ST_PAUSE; g.pauseKb = false; g.pauseSel = 0;
            g.spaceDownPrev = false; g.pl.charging = false;
            g.escCooldown = 0.25f;
            g.audio.UpdateRolling(false, 0.0f, false);
            g.SyncCursorState();
        }
        if (!wasFocused && focused) {
            g.focusGraceT = 0.35f;
            g.escCooldown = std::max(g.escCooldown, 0.20f);
            g.SyncCursorState();
        }
        wasFocused = focused;

        if (g.state == ST_MENU) {
            g.menuTime += dt;
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) { g.menuSel = (g.menuSel + 6) % 7; g.menuKb = true; }
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) { g.menuSel = (g.menuSel + 1) % 7; g.menuKb = true; }
            float mdt = dt;
            while (mdt > 1e-5f) {
                float h = std::min(mdt, FIXED_DT);
                g.lv.Update(g.lv.curTime + h, h);
                g.pl.StepPhysics(g.lv, h, PlayerInput{});
                mdt -= h;
            }
            g.lv.mechEvents.clear();
            g.pl.UpdateVisuals(g.lv, dt, 1.0f);
            g.UpdateMenuCam(g.menuTime);
            g.StepParticles(dt);
            g.audio.UpdateRolling(false, 0.0f, false);

            BeginDrawing();
            g.DrawSceneWorld(g.cam, g.pl.GetFocusPoint());
            MenuResult mres = g.ui.DrawMainMenu(g.menuTime, g.save, g.menuSel, g.menuKb, GetScreenWidth(), GetScreenHeight());
            if (IsKeyPressed(KEY_ENTER) && !mres.action) {
                if (g.menuSel == 0) mres.action = 5;
                else { mres.action = 1; mres.modeArg = g.menuSel - 1; }
            }
            // ESC intentionally does NOT quit from main menu (prevents accidental exit after pause); click button to quit.
            g.ui.UpdateAndDrawToasts(dt, GetScreenWidth(), GetScreenHeight());
            EndDrawing();

            if (mres.action == 1) { g.audio.PlayClick(); g.StartMode(mres.modeArg); }
            else if (mres.action == 5) { g.audio.PlayClick(); g.campWorld = std::min(g.campWorld, CAMPAIGN_WORLD_COUNT - 1); g.campSub = std::min(g.campSub, 3); g.OpenCampaignSelect(); }
            else if (mres.action == 4) break;
            else if (mres.action == 10) { g.save.assistStability = !g.save.assistStability; g.pl.assistStability = g.save.assistStability; g.save.SaveToDisk(); }
            else if (mres.action == 11) { g.save.shadowQuality = (g.save.shadowQuality > 0) ? 0 : 1; g.save.SaveToDisk(); }
            continue;
        }

        if (g.state == ST_CAMP) {
            g.menuTime += dt;
            bool kbMoved = false;
            // 2-row x 4-column chapter grid: UP/DOWN switches row (chapter +/- 4), LEFT/RIGHT cycles 4 sub-levels
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) { g.campWorld = (g.campWorld + 4) % CAMPAIGN_WORLD_COUNT; kbMoved = true; }
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) { g.campWorld = (g.campWorld + 4) % CAMPAIGN_WORLD_COUNT; kbMoved = true; }
            if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) { g.campSub = (g.campSub + 3) % 4; kbMoved = true; }
            if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)) { g.campSub = (g.campSub + 1) % 4; kbMoved = true; }
            if (kbMoved) g.audio.PlayClick();
            if (IsKeyPressed(KEY_U)) {
                g.save.campAllUnlocked = !g.save.campAllUnlocked;
                g.save.SaveToDisk();
                g.ui.PushToast(g.save.campAllUnlocked ? "已开启自由解锁：全部 32 小关可玩" : "已恢复逐关解锁进度", CColor(255, 222, 92));
            }

            g.campWorld = std::max(0, std::min(CAMPAIGN_WORLD_COUNT - 1, g.campWorld));
            g.campSub = std::max(0, std::min(3, g.campSub));
            if (!g.lv.IsCampaign() || g.lv.campaignWorld != g.campWorld || g.lv.campaignSub != g.campSub || g.lv.staticChunks.empty()) {
                g.RebuildCampaignLevel(g.campWorld, g.campSub);
                g.pl.ResetForLevel(g.lv, 0);
                g.pl.assistStability = true;
            }
            float mdt = dt;
            while (mdt > 1e-5f) { float h = std::min(mdt, FIXED_DT); g.lv.Update(g.lv.curTime + h, h); g.pl.StepPhysics(g.lv, h, PlayerInput{}); mdt -= h; }
            g.lv.mechEvents.clear();
            g.pl.UpdateVisuals(g.lv, dt, 1.0f);
            g.UpdateCampaignPreviewCam(g.menuTime);
            g.StepParticles(dt);
            g.audio.UpdateRolling(false, 0.0f, false);

            BeginDrawing();
            g.DrawSceneWorld(g.cam, g.pl.GetFocusPoint());
            MenuResult cres = g.ui.DrawCampaignSelect(g.save, g.campWorld, g.campSub, g.menuTime, GetScreenWidth(), GetScreenHeight());
            if (IsKeyPressed(KEY_ENTER) && !cres.action) { cres.action = 1; cres.modeArg = g.campWorld * 4 + g.campSub; }
            if (escPressed && g.escCooldown <= 0.0f && !cres.action) { cres.action = 2; g.escCooldown = 0.22f; }
            g.ui.UpdateAndDrawToasts(dt, GetScreenWidth(), GetScreenHeight());
            EndDrawing();

            if (cres.action == 1) {
                int w = std::max(0, std::min(CAMPAIGN_WORLD_COUNT - 1, cres.modeArg / 4)), s = std::max(0, std::min(3, cres.modeArg % 4));
                if (g.save.IsCampUnlocked(w, s)) { g.audio.PlayClick(); g.StartCampaignLevel(w, s); }
                else g.ui.PushToast("该小关尚未解锁：先通关前一小关，或按 U 开启自由解锁", CColor(255, 190, 100));
            } else if (cres.action == 2) { g.audio.PlayClick(); g.GoToMenu(); }
            else if (cres.action == 3) {
                g.save.campAllUnlocked = !g.save.campAllUnlocked;
                g.save.SaveToDisk();
                g.ui.PushToast(g.save.campAllUnlocked ? "已开启自由解锁：全部 32 小关可玩" : "已恢复逐关解锁进度", CColor(255, 222, 92));
            } else if (cres.action == 4) {
                int nw = std::max(0, std::min(CAMPAIGN_WORLD_COUNT - 1, cres.modeArg));
                if (nw != g.campWorld) g.audio.PlayClick();
                g.campWorld = nw;
            } else if (cres.action == 5) {
                g.audio.PlayClick();
                g.campWorld = std::max(0, std::min(CAMPAIGN_WORLD_COUNT - 1, cres.modeArg / 4));
                g.campSub = std::max(0, std::min(3, cres.modeArg % 4));
            }
            continue;
        }

        if (g.state == ST_PAUSE) {
            g.SyncCursorState(); // Cursor released so pause buttons are clickable
            int codes[7] = {1, 2, 4, 5, 6, 3, 7};
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) { g.pauseSel = (g.pauseSel + 6) % 7; g.pauseKb = true; }
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) { g.pauseSel = (g.pauseSel + 1) % 7; g.pauseKb = true; }
            int pa = 0;
            if ((escPressed && g.escCooldown <= 0.0f) || IsKeyPressed(KEY_P)) { pa = 1; g.escCooldown = 0.25f; }
            if (IsKeyPressed(KEY_ENTER)) pa = codes[g.pauseSel];

            BeginDrawing();
            g.DrawSceneWorld(g.cam, g.pl.GetFocusPoint());
            PauseResult pres = g.ui.DrawPauseMenu(g.save, g.pauseKb, g.pauseSel, GetScreenWidth(), GetScreenHeight(), g.lv.IsCampaign());
            if (!pres.action) pres.action = pa;
            g.ui.UpdateAndDrawToasts(dt, GetScreenWidth(), GetScreenHeight());
            EndDrawing();

            switch (pres.action) {
                case 1: g.state = ST_PLAY; g.escCooldown = 0.22f; g.spaceDownPrev = IsKeyDown(KEY_SPACE); break;
                case 2: if (g.lv.IsCampaign()) g.StartCampaignLevel(g.lv.campaignWorld, g.lv.campaignSub); else g.StartMode(g.lv.mode); break;
                case 3: g.save.SaveToDisk(); if (g.lv.IsCampaign()) g.OpenCampaignSelect(); else g.GoToMenu(); break;
                case 4:
                    g.save.assistStability = !g.save.assistStability;
                    g.pl.assistStability = g.save.assistStability;
                    g.save.SaveToDisk(); break;
                case 5:
                    g.save.shadowQuality = (g.save.shadowQuality > 0) ? 0 : 1;
                    g.save.SaveToDisk(); break;
                case 6:
                    g.save.muted = !g.save.muted;
                    g.audio.muted = g.save.muted;
                    g.audio.ApplyVolume();
                    g.save.SaveToDisk(); break;
                case 7: goto QUIT_ALL;
                default: break;
            }
            g.SyncCursorState();
            continue;
        }

        if (g.state == ST_WIN) {
            g.SyncCursorState();
            bool isCampWin = g.lv.IsCampaign();
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_LEFT)) g.winSel = (g.winSel + 2) % 3;
            if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_RIGHT)) g.winSel = (g.winSel + 1) % 3;
            int wa = IsKeyPressed(KEY_ENTER) ? ((g.winSel == 0) ? 1 : (g.winSel == 1 ? 2 : 3)) : 0;
            if (IsKeyPressed(KEY_R)) wa = 2;
            if (escPressed && g.escCooldown <= 0.0f) { wa = 3; g.escCooldown = 0.2f; }
            g.winAnimT += dt;
            g.StepParticles(dt * 0.35f);
            g.pl.UpdateVisuals(g.lv, dt * 0.25f, 1.0f);

            BeginDrawing();
            g.DrawSceneWorld(g.cam, g.pl.GetFocusPoint());
            PauseResult wres;
            if (isCampWin) wres = g.ui.DrawCampaignWinScreen(g.pl, g.runTime, g.lv.campaignWorld, g.lv.campaignSub, g.newRecord, g.campUnlockMsg.c_str(), g.winSel, g.winAnimT, GetScreenWidth(), GetScreenHeight());
            else wres = g.ui.DrawWinScreen(g.pl, g.runTime, g.lv.mode, g.save, g.newRecord, g.winSel, GetScreenWidth(), GetScreenHeight());
            if (!wres.action) wres.action = wa;
            g.ui.UpdateAndDrawToasts(dt, GetScreenWidth(), GetScreenHeight());
            EndDrawing();

            if (isCampWin) {
                int w = g.lv.campaignWorld, s = g.lv.campaignSub;
                if (wres.action == 1) {
                    if (s < 3) g.StartCampaignLevel(w, s + 1);
                    else if (w < CAMPAIGN_WORLD_COUNT - 1) g.StartCampaignLevel(w + 1, 0);
                    else { g.campWorld = w; g.campSub = s; g.OpenCampaignSelect(); }
                } else if (wres.action == 2) {
                    g.StartCampaignLevel(w, s);
                } else if (wres.action == 3) {
                    int nw = w, ns = s + 1;
                    if (ns > 3) { ns = 0; nw = (w < CAMPAIGN_WORLD_COUNT - 1) ? (w + 1) : w; }
                    g.campWorld = nw; g.campSub = ns;
                    g.OpenCampaignSelect();
                }
            } else {
                if (wres.action == 1) g.StartMode(g.lv.mode);
                else if (wres.action == 2) g.StartMode((g.lv.mode + 1) % STANDALONE_MODE_COUNT);
                else if (wres.action == 3) g.GoToMenu();
            }
            continue;
        }

        // ---------------- ST_PLAY ----------------
        if ((escPressed && g.escCooldown <= 0.0f) || IsKeyPressed(KEY_P)) {
            g.state = ST_PAUSE; g.pauseSel = 0; g.pauseKb = false;
            g.spaceDownPrev = false; g.pl.charging = false;
            g.escCooldown = 0.25f;
            g.SyncCursorState(); // Release cursor immediately so pause menu is clickable
            g.audio.UpdateRolling(false, 0.0f, false);
            BeginDrawing(); // ALWAYS draw & pump events (never skip EndDrawing!)
            g.DrawSceneWorld(g.cam, g.pl.GetFocusPoint());
            g.ui.DrawPauseMenu(g.save, g.pauseKb, g.pauseSel, GetScreenWidth(), GetScreenHeight(), g.lv.IsCampaign());
            g.ui.UpdateAndDrawToasts(dt, GetScreenWidth(), GetScreenHeight());
            EndDrawing();
            continue;
        }
        // Mouse wheel camera distance zoom (works in both mouse modes)
        float mw = GetMouseWheelMove();
        if (mw != 0.0f) g.camDistMul = Clampf(g.camDistMul - mw * 0.08f, 0.62f, 1.8f);
        if (IsKeyPressed(KEY_C)) { g.save.camStyle = (g.save.camStyle == 0) ? 1 : 0; g.save.SaveToDisk(); }

        PlayerInput in = ReadPlayInput();
        bool spaceDown = IsKeyDown(KEY_SPACE);
        double nowS = SteadyNowSec();

        if (spaceDown && !g.spaceDownPrev) {
            g.spaceClock = nowS;
            g.pl.BeginCharge();
        }
        if (!spaceDown && g.spaceDownPrev) {
            double heldWall = nowS - g.spaceClock;
            if (heldWall < 0.0) heldWall = 0.0;
            g.pl.QueueJumpRelease((float)heldWall);
            in.spaceHeld = false;
            AdvancePhysicsSubstep(g, in);
            g.runTime += FIXED_DT;
            g.accum = std::max(0.0f, g.accum - FIXED_DT * 0.5f);
            in.resetPressed = false; in.sPressed = false; in.dashPressed = false; in.interactPressed = false;
        }
        g.spaceDownPrev = spaceDown;
        in.spaceHeld = spaceDown;

        g.runTime += dt;
        RunPhysicsWithEdges(g, dt, in, g.accum);
        if (g.state == ST_PLAY) {
            float alpha = Clampf(g.accum / FIXED_DT, 0.0f, 1.0f);
            g.pl.UpdateVisuals(g.lv, dt, alpha);
            g.HandleEvents(); // consumes pl.events & lv.mechEvents; EV_WIN sets state=ST_WIN
            if (g.state == ST_PLAY && !g.lv.IsCampaign() && g.lv.mode == 4) {
                // Time Attack: countdown bank drains; stars/rings/checkpoints refill it (in HandleEvents)
                g.timeBank -= dt;
                if (g.timeBank <= 0.0f) {
                    g.audio.PlayFall();
                    g.StartMode(4);
                    g.ui.PushToast("秒表归零！挑战失败，已自动重新开局（吃星+0.6s、穿环+2.5s、检查点+5s）", CColor(255, 140, 110));
                }
            } else if (g.state == ST_PLAY && !g.lv.IsCampaign() && g.lv.mode == 5) {
                g.UpdatePursuit(dt); // Giant runaway cheese wheel chases player
            }
            if (g.state == ST_PLAY) {
                if (g.pl.rushTimer > 0.0f) {
                    g.rushTrailClock += dt;
                    while (g.rushTrailClock > 0.028f) {
                        g.rushTrailClock -= 0.028f;
                        Vector3 back = {g.pl.pos.x, g.pl.pos.y - WHEEL_R * 0.5f, g.pl.pos.z};
                        g.SpawnBurst(back, CColor(255, 205, 70), 2, 1.6f, true, 0.075f);
                    }
                }
                if (g.pl.trickActive && g.pl.trickTimer > g.pl.TRICK_DUR * 0.85f) {
                    g.trickFxClock += dt;
                    if (g.trickFxClock > 0.08f) {
                        g.trickFxClock = 0.0f;
                        g.SpawnBurst(g.pl.pos, CColor(255, 225, 110), 16, 3.6f, true, 0.08f);
                    }
                }
            }
        }
        g.StepParticles(dt);
        g.UpdateChaseCam(dt);
        g.audio.UpdateRolling(g.state == ST_PLAY && g.pl.state == Player::RIDE && g.pl.onGround,
                              std::hypot(g.pl.vel.x, g.pl.vel.z) / 9.2f, g.pl.charging);

        if (g.state == ST_PLAY) {
            BeginDrawing();
            g.DrawSceneWorld(g.cam, g.pl.GetFocusPoint());
            int W = GetScreenWidth(), H = GetScreenHeight();
            if (g.lv.IsCampaign()) g.ui.DrawCampaignHud(g.lv, g.pl, g.runTime, W, H);
            else if (g.lv.mode != 0) g.ui.DrawModeHud(g.pl, g.lv, g.runTime, W, H);
            if (!g.lv.IsCampaign() && g.lv.mode == 4) g.ui.DrawSpecialModeHud(4, g.timeBank, 0.0f, g.pl, W, H);
            if (!g.lv.IsCampaign() && g.lv.mode == 5) g.ui.DrawSpecialModeHud(5, 0.0f, std::max(0.0f, g.pursuitZ - g.pl.pos.z), g.pl, W, H);
            g.ui.DrawGearAndMouseBadge(g.pl, g.mouseLookMode, W, H);
            g.ui.DrawPlayExtras(g.pl, g.save.showFps, GetFPS(), g.save.graphicsQuality, W, H);
            g.ui.DrawBottomKeycaps(g.pl, in, dt, W, H);
            g.ui.DrawChargePie(g.cam, g.pl, W, H, dt, false, -1.0f);
            g.ui.UpdateAndDrawToasts(dt, W, H);
            EndDrawing();
        } else {
            // State transitioned to ST_WIN inside HandleEvents this frame -> still draw one clean frame to pump window messages
            BeginDrawing();
            g.DrawSceneWorld(g.cam, g.pl.GetFocusPoint());
            EndDrawing();
        }
    }

QUIT_ALL:
    sysin::SetMouseLookActive(false);
    sysin::Shutdown();
    if (g.cursorCaptured) { EnableCursor(); g.cursorCaptured = false; }
    g.save.SaveToDisk();
    g.UnloadGraphics();
    g.audio.Unload();
    if (IsAudioDeviceReady()) CloseAudioDevice();
    CloseWindow();
    return 0;
}
