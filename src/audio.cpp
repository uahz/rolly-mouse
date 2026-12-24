#include "audio.h"
#include <cmath>
#include <vector>

namespace {
constexpr float TAU_A = 6.28318530718f;

struct Lcg { unsigned int s = 12345u; float Next() { s = s * 1664525u + 1013904223u; return ((s >> 8) & 0xFFFF) / 65535.0f * 2.0f - 1.0f; } };

Sound MakeSynthSound(int kind, float dur) {
    const int sr = 44100;
    int frames = (int)(dur * sr);
    std::vector<short> buf(frames);
    Lcg rng;
    float phase = 0.0f, phase2 = 0.0f;

    for (int i = 0; i < frames; ++i) {
        float t = (float)i / sr;
        float u = t / dur;
        float env = std::exp(-t * (kind == 6 ? 2.2f : 7.5f));
        float v = 0.0f;
        switch (kind) {
            case 0: // Jump: cute rising boing "whee-up" squeak + spring
            {
                float f = 320.0f + 520.0f * std::pow(u, 0.65f);
                phase += TAU_A * f / sr;
                v = std::sin(phase) * 0.65f + std::sin(phase * 2.0f) * 0.18f;
                v *= std::sin(std::min(1.0f, u * 6.0f) * 1.5708f) * std::exp(-t * 4.2f);
            } break;
            case 1: // Land: soft plush thump + wooden wheel knock
            {
                float f = 165.0f * std::exp(-t * 14.0f) + 58.0f;
                phase += TAU_A * f / sr;
                v = std::sin(phase) * 0.8f * std::exp(-t * 13.0f) + rng.Next() * 0.20f * std::exp(-t * 60.0f);
            } break;
            case 2: // Wood knock / bollard bump
            {
                float f1 = 240.0f, f2 = 610.0f;
                phase += TAU_A * f1 / sr; phase2 += TAU_A * f2 / sr;
                v = (std::sin(phase) * 0.7f + std::sin(phase2) * 0.35f) * std::exp(-t * 34.0f)
                  + rng.Next() * 0.35f * std::exp(-t * 95.0f);
            } break;
            case 3: // Cheese star pickup: bright sparkly bell arpeggio
            {
                float f = (u < 0.3f) ? 1046.5f : (u < 0.6f ? 1318.5f : 1568.0f);
                phase += TAU_A * f / sr;
                v = (std::sin(phase) + 0.3f * std::sin(phase * 2.5f)) * std::exp(-t * 6.0f) * 0.6f;
            } break;
            case 4: // Star ring: airy whoosh + chime chord
            {
                float f = 587.3f + 240.0f * u;
                phase += TAU_A * f / sr;
                v = (std::sin(phase) * 0.45f + std::sin(phase * 1.5f) * 0.35f + std::sin(phase * 2.0f) * 0.2f)
                  * std::sin(u * PI) * 0.65f + rng.Next() * 0.12f * std::exp(-t * 10.0f);
            } break;
            case 5: // Checkpoint: warm marimba two-note chime
            {
                float f = (t < 0.11f) ? 659.25f : 987.77f;
                phase += TAU_A * f / sr;
                float lt = (t < 0.11f) ? t : (t - 0.11f);
                v = (std::sin(phase) + 0.22f * std::sin(phase * 3.0f)) * std::exp(-lt * 14.0f) * 0.6f;
            } break;
            case 6: // Win fanfare: bright C-E-G-C arpeggio
            {
                float f = 523.25f;
                if (t > 0.12f) f = 659.25f;
                if (t > 0.24f) f = 783.99f;
                if (t > 0.36f) f = 1046.5f;
                phase += TAU_A * f / sr;
                float lt = t;
                if (t < 0.12f) lt = t; else if (t < 0.24f) lt = t - 0.12f; else if (t < 0.36f) lt = t - 0.24f; else lt = t - 0.36f;
                v = (std::sin(phase) * 0.7f + std::sin(phase * 2.0f) * 0.25f) * std::exp(-lt * 3.5f) * std::exp(-t * 1.2f);
            } break;
            case 7: // Bounce pad: springy boing
            {
                float f = 180.0f + 480.0f * std::sin(u * 3.14f);
                phase += TAU_A * f / sr;
                v = std::sin(phase) * 0.7f * std::exp(-t * 5.0f);
            } break;
            case 8: // Dash whoosh
            {
                float lp = rng.Next() * 0.5f;
                phase2 = phase2 * 0.8f + lp * 0.2f;
                v = (phase2 * 3.0f + rng.Next() * 0.25f) * std::sin(u * PI) * std::exp(-t * 4.0f);
                phase += TAU_A * (900.0f - 600.0f * u) / sr;
                v += std::sin(phase) * 0.15f * std::exp(-t * 12.0f);
            } break;
            case 9: // Respawn / pop-up
            {
                float f = 440.0f + 400.0f * u;
                phase += TAU_A * f / sr;
                v = std::sin(phase) * std::sin(u * PI) * 0.5f;
            } break;
            case 10: // Seamless wooden roll loop (1.0s exact integer harmonics of 55 Hz)
            {
                float l = 55.0f * t;
                float r = std::sin(TAU_A * l) * 0.42f + std::sin(TAU_A * l * 2.0f + 0.7f) * 0.26f + std::sin(TAU_A * l * 3.0f + 1.9f) * 0.14f;
                // Periodic wood-plank joints (5 joints per loop)
                float pulse = std::pow(std::max(0.0f, std::sin(TAU_A * 5.0f * t)), 18.0f);
                v = (r + pulse * 0.25f) * 0.55f;
            } break;
            case 11: // UI click
            {
                phase += TAU_A * 880.0f / sr;
                v = std::sin(phase) * std::exp(-t * 55.0f) * 0.5f;
            } break;
            case 12: // Fall off tumble (descending whistle + thud)
            {
                float f = 760.0f * std::exp(-t * 3.2f) + 140.0f;
                phase += TAU_A * f / sr;
                v = std::sin(phase) * 0.5f * std::exp(-t * 2.6f);
            } break;
        }
        float out = v * 0.9f;
        if (out > 1.0f) out = 1.0f; if (out < -1.0f) out = -1.0f;
        // Gentle fade-in first 2ms to avoid click
        if (i < 88) out *= (float)i / 88.0f;
        buf[i] = (short)(out * 30000.0f);
    }

    Wave w{};
    w.frameCount = (unsigned int)frames;
    w.sampleRate = sr;
    w.sampleSize = 16;
    w.channels = 1;
    w.data = buf.data();
    Sound s = LoadSoundFromWave(w);
    return s;
}
} // namespace

void AudioSys::Init() {
    ready = IsAudioDeviceReady();
    if (!ready) return;
    sJump = MakeSynthSound(0, 0.32f);
    sLand = MakeSynthSound(1, 0.25f);
    sWood = MakeSynthSound(2, 0.18f);
    sStar = MakeSynthSound(3, 0.45f);
    sRing = MakeSynthSound(4, 0.55f);
    sCheck = MakeSynthSound(5, 0.55f);
    sWin = MakeSynthSound(6, 1.4f);
    sBounce = MakeSynthSound(7, 0.45f);
    sDash = MakeSynthSound(8, 0.30f);
    sRespawn = MakeSynthSound(9, 0.35f);
    sRoll = MakeSynthSound(10, 1.0f);
    sClick = MakeSynthSound(11, 0.08f);
    sFall = MakeSynthSound(12, 0.65f);
    ApplyVolume();
}

void AudioSys::Unload() {
    if (!ready) return;
    Sound* arr[] = {&sJump, &sLand, &sWood, &sStar, &sRing, &sCheck, &sWin, &sBounce, &sDash, &sRespawn, &sRoll, &sClick, &sFall};
    for (Sound* s : arr) {
        if (s->frameCount > 0 || s->stream.buffer != nullptr) UnloadSound(*s);
        *s = Sound{};
    }
    ready = false;
}

void AudioSys::ApplyVolume() {
    if (!ready) return;
    float m = muted ? 0.0f : masterVol;
    SetSoundVolume(sJump, 0.75f * m);
    SetSoundVolume(sLand, 0.70f * m);
    SetSoundVolume(sWood, 0.65f * m);
    SetSoundVolume(sStar, 0.65f * m);
    SetSoundVolume(sRing, 0.75f * m);
    SetSoundVolume(sCheck, 0.75f * m);
    SetSoundVolume(sWin, 0.85f * m);
    SetSoundVolume(sBounce, 0.75f * m);
    SetSoundVolume(sDash, 0.70f * m);
    SetSoundVolume(sRespawn, 0.65f * m);
    SetSoundVolume(sClick, 0.55f * m);
    SetSoundVolume(sFall, 0.70f * m);
    SetSoundVolume(sRoll, 0.0f);
}

void AudioSys::PlayPitch(Sound s, float pitch, float volScale) {
    if (!CanPlay() || s.stream.buffer == nullptr) return;
    SetSoundPitch(s, pitch);
    float m = muted ? 0.0f : masterVol;
    SetSoundVolume(s, ClampfAudio(volScale) * m);
    PlaySound(s);
}

void AudioSys::PlayJump(float power01) { PlayPitch(sJump, 0.88f + power01 * 0.34f, 0.55f + 0.25f * power01); }
void AudioSys::PlayLand(float impact) {
    if (impact < 2.0f) return;
    PlayPitch(sLand, 0.9f + ClampfAudio(impact / 25.0f) * 0.3f, ClampfAudio(0.30f + impact * 0.05f));
}
void AudioSys::PlayWood(float impact) { PlayPitch(sWood, 0.85f + ClampfAudio(impact * 0.02f) * 1.17f, ClampfAudio(0.35f + impact * 0.05f)); }
void AudioSys::PlayStar() { PlayPitch(sStar, 1.0f, 0.75f); }
void AudioSys::PlayRing(int combo) { PlayPitch(sRing, ClampfAudio(0.95f + (combo % 8) * 0.05f, 0.8f, 1.5f), 0.8f); }
void AudioSys::PlayCheck() { PlayPitch(sCheck, 1.0f, 0.8f); }
void AudioSys::PlayWin() { PlayPitch(sWin, 1.0f, 0.9f); }
void AudioSys::PlayBounce() { PlayPitch(sBounce, 1.0f, 0.85f); }
void AudioSys::PlayDash() { PlayPitch(sDash, 1.0f, 0.8f); }
void AudioSys::PlayRespawn() { PlayPitch(sRespawn, 1.0f, 0.7f); }
void AudioSys::PlayClick() { PlayPitch(sClick, 1.0f, 0.7f); }
void AudioSys::PlayFall() { PlayPitch(sFall, 1.0f, 0.75f); }

void AudioSys::UpdateRolling(bool rolling, float speedNorm, bool charging) {
    if (!ready || sRoll.stream.buffer == nullptr) return;
    if (!CanPlay()) { if (IsSoundPlaying(sRoll)) StopSound(sRoll); return; }
    float targetVol = (rolling ? (0.12f + 0.30f * ClampfAudio(speedNorm)) : 0.0f) * masterVol;
    if (charging) targetVol *= 0.75f;
    if (targetVol > 0.015f) {
        if (!IsSoundPlaying(sRoll)) PlaySound(sRoll);
        SetSoundVolume(sRoll, targetVol);
        SetSoundPitch(sRoll, 0.72f + ClampfAudio(speedNorm, 0.0f, 1.6f) * 0.75f);
    } else {
        SetSoundVolume(sRoll, 0.0f);
        if (IsSoundPlaying(sRoll)) StopSound(sRoll);
    }
}
