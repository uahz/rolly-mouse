#pragma once
#include "raylib.h"

class AudioSys {
public:
    bool ready = false;
    bool muted = false;
    float masterVol = 0.65f;
    float rollTimer = 0.0f;

    Sound sJump{}, sLand{}, sWood{}, sStar{}, sRing{}, sCheck{}, sWin{}, sBounce{}, sDash{}, sRespawn{}, sRoll{}, sClick{}, sFall{};

    void Init();
    void Unload();
    void ToggleMute() { muted = !muted; ApplyVolume(); }
    void SetVolume(float v) { masterVol = ClampfAudio(v); ApplyVolume(); }
    void ApplyVolume();
    void UpdateRolling(bool rolling, float speedNorm, bool charging);

    void PlayJump(float power01);
    void PlayLand(float impact);
    void PlayWood(float impact);
    void PlayStar();
    void PlayRing(int combo);
    void PlayCheck();
    void PlayWin();
    void PlayBounce();
    void PlayDash();
    void PlayRespawn();
    void PlayClick();
    void PlayFall();

private:
    float ClampfAudio(float v) const { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
    float ClampfAudio(float v, float lo, float hi) const { return v < lo ? lo : (v > hi ? hi : v); }
    bool CanPlay() const { return ready && !muted && IsAudioDeviceReady(); }
    void PlayPitch(Sound s, float pitch, float volScale);
};
