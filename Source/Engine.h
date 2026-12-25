// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <cmath>

namespace kizami
{
constexpr int maxSlices = 32;
constexpr int maxBars = 8, maxStepsPerBar = 32;
constexpr int maxSteps = maxBars * maxStepsPerBar;
constexpr int numDrums = 10;                    // ドラムの行の数
constexpr int numSounds = 12;                   // 内蔵音の数。先頭の numDrums 個が最初の並び
constexpr int rest = -1, held = -2;           // マス目の値。held = 前のマスからつながっている

// 読み込んだ範囲の音。作った後は書き換えない。
struct Clip : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Clip>;
    juce::AudioBuffer<float> audio;   // 常に2ch
    double sampleRate = 44100.0;
    bool hat = false;                 // ハイハット同士は、後から鳴った方が前を止める
};

// Clip と切る位置の組。オーディオスレッドへ丸ごと渡す。
struct Kit : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Kit>;
    Clip::Ptr clip;
    int numSlices = 8;
    std::array<double, maxSlices + 1> bounds {};  // サンプル単位
    std::array<float, maxSlices> gains {};        // 音量を揃えるための倍率

    // 消した切れ端 (removed) は倍率 0 にする。倍率 0 の切れ端は休みとして扱う
    static Ptr create (Clip::Ptr, int numSlices, const std::array<double, maxSlices + 1>& fractions,
                       const std::array<bool, maxSlices>& removed = {});
    bool sounds (int slice) const { return slice >= 0 && slice < numSlices && gains[(size_t) slice] > 0.0f; }
};

// ドラム全行ぶんの音。Kit と同じく丸ごと差し替える
struct DrumKit : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<DrumKit>;
    std::array<Clip::Ptr, numDrums> clips;
};

// 計算で作る内蔵ドラム音 (録音素材は使わない)
extern const char* const drumNames[numSounds];
extern const float drumDefaultLevels[numSounds];
Clip::Ptr synthDrum (int type);

// 音の立ち上がりの候補。position は 0..1
struct Onset { double position; float strength; };
std::vector<Onset> findOnsets (const Clip&);

// サンプルとドラムのそれぞれに、この一式がある
struct LayerParams
{
    float pitch = 0, fine = 0;                    // 半音, セント
    float gate = 1, lowPass = 1, highPass = 0, pump = 0, drive = 0, reverb = 0;
    float volumeDb = 0;
    bool  mute = false;                           // パターンだけを止める
};
struct EngineParams { LayerParams sample, drums; };

struct Transport
{
    bool   running = false;
    double bpm = 120.0, ppq = 0.0, barStart = 0.0;
    double barLength = 4.0;                       // 4分音符いくつ分か (3/4 なら 3)
};

class Engine
{
public:
    void prepare (double sampleRate);
    void setKit (Kit::Ptr);                       // オーディオスレッド以外から
    void setDrums (DrumKit::Ptr);                 // 同上
    void collectGarbage();                        // 同上。定期的に呼ぶ
    void process (juce::AudioBuffer<float>&, const juce::MidiBuffer&, const EngineParams&, const Transport&);

    std::array<std::atomic<int>, maxSteps> steps; // 0以上 = 切れ端の番号。小節順に詰めて並べる
    std::atomic<int> bars { 1 }, drumBars { 1 };           // 小節数も
    std::atomic<int> stepsPerBar { 16 }, drumStepsPerBar { 16 };   // 1小節の分割数もレイヤーごと
    std::atomic<int> audition { -1 };             // 画面からの試聴
    std::atomic<int> shownStep { -1 }, shownDrumStep { -1 }, shownSlice { -1 };
    // ドラム: 音ごとのマス目 (1 = 鳴らす, 2 = 前からつながる) と、音量・高さ
    std::array<std::array<std::atomic<juce::uint8>, maxSteps>, numDrums> drumSteps;
    std::array<std::atomic<float>, numDrums> drumLevelDb, drumTune;
    std::atomic<int> auditionDrum { -1 };
    std::atomic<int> shownDrums { 0 };            // 鳴っている音のビット

    // ---- パッド ----
    void pad (bool drum, int row, bool down);     // 画面スレッドから。鳴らす / 指を離す
    std::atomic<bool> recording { false };        // 叩いた音 (MIDI も) を、いちばん近いマスへ書き込む
    std::atomic<bool> holdMode { false };         // 押していた長さを、つないだ音として書き込む
    std::atomic<bool> recorded { false };         // 書き込みがあったことを画面へ知らせる

    // 画面のスペクトラム用に、レイヤーごとに最後に出した音を残しておく
    static constexpr int scopeSize = 4096;
    struct Scope
    {
        std::array<std::atomic<float>, scopeSize> data;
        std::atomic<int> pos { 0 };
    };
    std::array<Scope, 2> scopes;                  // 0 = サンプル, 1 = ドラム
    float peakBeforeLimit = 0;                    // 書き出し時の確認用

    // フィルターの周波数。画面の曲線と音で同じ式を使う
    static float lowPassHz (float v)       { return 90.0f * std::pow (200.0f, v); }
    static float highPassHz (float v)      { return 20.0f * std::pow (300.0f, v); }
    static float lowPassDamping (float v)  { return 0.55f + 0.86f * v * v; }
    static constexpr float highPassDamping = 0.9f;
    static float lowPassDry (float v)      { return juce::jlimit (0.0f, 1.0f, (v - 0.95f) * 20.0f); }   // 効きなしの位置では素通し
    static float highPassWet (float v)     { return juce::jlimit (0.0f, 1.0f, v * 20.0f); }

    std::atomic<float> shownPos { 0.0f };         // Clip 内の再生位置 0..1

    Engine();

private:
    struct Voice
    {
        bool active = false, releasing = false;
        bool sustain = false;                     // つないだ音。切れ端の終わりを越えて鳴らし続ける
        int slice = 0, note = -1;
        double pos = 0, start = 0, end = 0;
        juce::int64 samplesLeft = -1;             // -1 = 長さ指定なし
        float gain = 1, env = 0;
    };
    struct Event { int offset, order, slice, note; juce::int64 length; bool off, drum, sustain; };
    struct DrumVoice { bool active = false, releasing = false, live = false; juce::int64 hold = -1; double pos = 0; float env = 1, decay = 1; };

    void trigger (int slice, int note, juce::int64 length, bool sustain);
    void render (float* l, float* r, int n, double inc);
    void triggerDrum (int track, juce::int64 hold, bool live);
    void renderDrums (float* l, float* r, int n, const LayerParams&);
    void addEvent (const Event&);

    double sr = 44100.0;
    juce::SpinLock kitLock;
    Kit::Ptr current, pending, trash;
    DrumKit::Ptr drums, drumsPending, drumsTrash;
    std::array<std::array<DrumVoice, 2>, numDrums> drumVoices;
    juce::AudioBuffer<float> drumBuffer;

    static constexpr int padNote = 1000;          // パッドの音につける番号 (MIDI ノートと重ならない)
    struct PadEvent { bool drum, down; int row; };
    juce::AbstractFifo padFifo { 128 };
    std::array<PadEvent, 128> padQueue;

    // 叩いた音を書き込むための覚え書き
    struct Take { int step = -1; juce::int64 abs = 0; double ppq = 0; };
    std::array<Take, maxSlices> sampleTakes;
    std::array<Take, numDrums> drumTakes;
    std::array<juce::int64, numDrums + 1> skip;   // 書き込んだ直後の二度鳴りを防ぐ。最後の1つはサンプル用
    void beginTake (bool drum, int row, double ppq, const Transport&);
    void endTake (bool drum, int row, double ppq, const Transport&);

    std::array<Voice, 8> voices;
    std::array<Event, 2048> events;
    int numEvents = 0;

    bool wasRunning = false;
    double expectedPpq = 0;
    struct Clock                                  // レイヤーごとの拍の刻み
    {
        juce::int64 next = 0;
        int lastPerBar = 0;
        double lastBarLength = 0;
    };
    std::array<Clock, 2> clocks;

    float attackInc = 0.01f, releaseInc = 0.01f;

    // 状態変数フィルター。low と high の2段
    struct Svf
    {
        float ic1[2] {}, ic2[2] {}, a1 = 0, a2 = 0, a3 = 0, k = 1;
        void set (float freq, float damping, double rate);
        void tick (float in, int ch, float& low, float& high);
    };
    // つまみの動きをなめらかに追う。2段かけるので、速さの変わり目も角が立たない
    struct Glide
    {
        float target = 0, mid = 0, now = 0, coef = 0.002f;
        bool moving = false;
        void jump (float v) { target = mid = now = v; moving = false; }
        void aim (float v)  { if (v != target) { target = v; moving = true; } }
        void step()
        {
            mid += (target - mid) * coef;
            now += (mid - now) * coef;
            if (std::abs (target - now) < 1.0e-5f && std::abs (target - mid) < 1.0e-5f) jump (target);
        }
    };
    // 強く歪ませても折り返しノイズが出にくい tanh (ADAA)
    struct Shaper { bool fresh = true; double lastX = 0, lastF = 0; float dcIn = 0, dcOut = 0; };

    // 残響。響きを混ぜ合わせる8本の遅延 (FDN)。つまみ1つで、量と長さが一緒に増える
    struct Reverb
    {
        struct Line { std::vector<float> data; int pos = 0; float tick (float in) { const float out = data[(size_t) pos]; data[(size_t) pos] = in; if (++pos == (int) data.size()) pos = 0; return out; } };
        void prepare (double rate);
        void setAmount (float);                   // 長さ
        void tick (float& l, float& r);           // 残響だけを返す
        void clear();
        double sr = 44100.0;
        bool ringing = false;
        std::array<Line, 2> pre;
        std::array<Line, 4> diffuse;
        std::array<Line, 8> lines;
        std::array<float, 8> damp {}, feedback {};
        float dampCoef = 0.5f, lowCoef = 0.02f, low[2] {};
    };

public:                                            // 単体で試せるように公開しておく
    // Drive → Low pass → High pass → Reverb → Pump → Output。レイヤーごとに独立している
    struct Chain
    {
        void prepare (double rate);
        void process (float* l, float* r, int n, const LayerParams&, const Transport&, double ppqPerSample, Scope&);
        double sr = 44100.0;
        bool firstBlock = true;
        juce::SmoothedValue<float> pumpSm, driveSm, volSm, revSm;
        float pumpGain = 1.0f, compEnv = 0.0f, pumpCoef = 0.01f, compAtk = 0.01f, compRel = 0.001f;
        Svf lpf, hpf;
        Glide lowGlide, highGlide;
        float lpDry = 1, hpWet = 0;
        void tuneLow();
        void tuneHigh();
        std::array<Shaper, 2> shapers;
        Reverb reverb;
    };
    std::array<Chain, 2> chains;
};
}
