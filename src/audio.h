// Small synthesised sound set played through XAudio2, so there are no sound files to install.
#pragma once
#include "core.h"
#include <algorithm>
#include <array>
#include <vector>
#include <xaudio2.h>
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "ole32.lib")

namespace acl {

enum Sound { S_LEFT, S_RIGHT, S_NOROLL, S_SOON, S_COUNT, S_GO, S_LOCK, S_HOLD, S_BEAT, S_DANGER, S_HIT, S_FAIL, S_MILESTONE, S_LEVELUP, S_TOUCH, SOUNDS };

constexpr int SR = 44100;
using Clip = std::vector<float>; // interleaved stereo

// One plucked note mixed into a clip. pan -1 left .. +1 right; f1 lets the pitch glide.
inline void note(Clip& c, float at, float f0, float f1, float dur, float vol, float pan, float bright) {
    size_t start = size_t(at * SR), n = size_t(dur * SR);
    if (c.size() < (start + n) * 2) c.resize((start + n) * 2);
    float ph = 0, gl = std::cos((pan + 1) * PI / 4), gr = std::sin((pan + 1) * PI / 4);
    for (size_t i = 0; i < n; i++) {
        float t = float(i) / SR, k = t / dur;
        ph += 2 * PI * lerp(f0, f1, k) / SR;
        float env = std::min(1.f, t / .004f) * std::exp(-5.f * k) * std::min(1.f, (1 - k) * 12);
        float s = std::sin(ph) + bright * .35f * std::sin(2 * ph) * std::exp(-6 * k) + bright * .15f * std::sin(3 * ph) * std::exp(-10 * k);
        c[(start + i) * 2] += s * env * vol * gl;
        c[(start + i) * 2 + 1] += s * env * vol * gr;
    }
}

inline std::array<Clip, SOUNDS> makeSounds() {
    std::array<Clip, SOUNDS> s;
    note(s[S_LEFT], 0, 660, 660, .10f, .34f, -.85f, 1);  note(s[S_LEFT], .08f, 440, 440, .20f, .38f, -.85f, 1);   // falls, left speaker
    note(s[S_RIGHT], 0, 440, 440, .10f, .34f, .85f, 1);  note(s[S_RIGHT], .08f, 660, 660, .20f, .38f, .85f, 1);   // rises, right speaker
    note(s[S_NOROLL], 0, 520, 520, .22f, .34f, 0, .4f);
    note(s[S_SOON], 0, 990, 990, .07f, .28f, 0, .6f);
    note(s[S_COUNT], 0, 392, 392, .10f, .25f, 0, .5f);
    note(s[S_GO], 0, 784, 784, .22f, .32f, 0, .7f);
    note(s[S_LOCK], 0, 700, 880, .06f, .22f, 0, .3f);
    note(s[S_HOLD], 0, 880, 880, .05f, .20f, 0, .3f);
    note(s[S_BEAT], 0, 210, 150, .06f, .42f, 0, .8f);
    note(s[S_DANGER], 0, 300, 260, .10f, .30f, 0, 1.5f);
    note(s[S_HIT], 0, 523.25f, 523.25f, .16f, .32f, 0, .8f); note(s[S_HIT], .06f, 784, 784, .34f, .32f, 0, .8f);
    note(s[S_FAIL], 0, 196, 130, .26f, .42f, 0, .8f);
    { float f[] = {523.25f, 659.25f, 784, 1046.5f}; for (int i = 0; i < 4; i++) note(s[S_MILESTONE], i * .06f, f[i], f[i], .32f, .26f, -.5f + i * .33f, 1); }
    { float f[] = {392, 523.25f, 659.25f, 784, 1046.5f, 1318.5f}; for (int i = 0; i < 6; i++) note(s[S_LEVELUP], i * .08f, f[i], f[i], .5f, .24f, 0, 1); }
    note(s[S_TOUCH], 0, 330, 247, .09f, .40f, 0, 1.2f);
    for (auto& c : s) for (auto& v : c) v = std::tanh(v);
    return s;
}

// Success climbs a pentatonic scale with the combo, up to an octave and a half.
inline float comboPitch(int combo) {
    static const int semis[] = {0, 2, 4, 7, 9, 12, 14, 16, 19};
    return std::pow(2.f, semis[std::clamp(combo - 1, 0, 8)] / 12.f);
}

class Audio {
    std::array<Clip, SOUNDS> clips_ = makeSounds();
    bool com_ = false;
    IXAudio2* xa_ = nullptr;
    IXAudio2MasteringVoice* master_ = nullptr;
    std::array<IXAudio2SourceVoice*, 12> voices_{};

public:
    bool init() {
        com_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)); // fails harmlessly if the game already chose another mode
        if (FAILED(XAudio2Create(&xa_, 0, XAUDIO2_DEFAULT_PROCESSOR))) return false;
        if (FAILED(xa_->CreateMasteringVoice(&master_, 2, SR))) return false;
        WAVEFORMATEX f{WAVE_FORMAT_IEEE_FLOAT, 2, SR, SR * 8, 8, 32, 0};
        for (auto& v : voices_) {
            if (FAILED(xa_->CreateSourceVoice(&v, &f, 0, 4.f))) { v = nullptr; return false; }
            v->Start();
        }
        return true;
    }
    ~Audio() {
        for (auto v : voices_) if (v) v->DestroyVoice();
        if (master_) master_->DestroyVoice();
        if (xa_) xa_->Release();
        if (com_) CoUninitialize();
    }
    void volume(float v) { if (master_) master_->SetVolume(std::clamp(v, 0.f, 1.f)); }
    void play(Sound s, float pitch = 1) {
        for (auto v : voices_) {
            if (!v) continue;
            XAUDIO2_VOICE_STATE st;
            v->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (st.BuffersQueued) continue;
            XAUDIO2_BUFFER b{};
            b.Flags = XAUDIO2_END_OF_STREAM;
            b.AudioBytes = UINT32(clips_[s].size() * sizeof(float));
            b.pAudioData = reinterpret_cast<const BYTE*>(clips_[s].data());
            v->SetFrequencyRatio(pitch);
            v->SubmitSourceBuffer(&b);
            return;
        }
    }
    void onEvents(const Trainer& t, bool beat) {
        unsigned e = t.events;
        if (e & EV_LEVELUP) play(S_LEVELUP);
        else if (e & EV_MILESTONE) play(S_MILESTONE);
        else if (e & EV_SUCCESS) play(S_HIT, comboPitch(t.combo));
        if (e & EV_FAIL) play(S_FAIL);
        if (e & EV_LEFT) play(S_LEFT);
        if (e & EV_RIGHT) play(S_RIGHT);
        if (e & EV_NOROLL) play(S_NOROLL);
        if (e & EV_SWITCH_SOON) play(S_SOON);
        if (e & EV_COUNT) play(S_COUNT);
        if (e & EV_GO) play(S_GO);
        if (e & EV_LOCK) play(S_LOCK);
        if (e & EV_HOLD) play(S_HOLD, 1.f + .5f * std::min(1.f, t.holdT / (t.drill == CATCH ? catchP(t.skill[CATCH][ANY].level).hold : aimP(t.skill[t.drill][t.rollMode].level).hold)));
        if (e & EV_TOUCH) play(S_TOUCH);
        if (e & EV_DANGER) play(S_DANGER);
        if (beat && (e & EV_BEAT)) play(S_BEAT);
    }
};

} // namespace acl
