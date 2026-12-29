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
enum Layer { sampleLayer, drumLayer, bassLayer, sample2Layer, numLayers };   // 0 と 1 は前の版からの番号
constexpr int bassNotes = 24, bassLowest = 24;  // ベースの音域。MIDI 24 から2オクターブ
constexpr int numBassSounds = 4;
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

// ベースの音源。1音ぶん。録音素材は使わず、すべて計算で作る
extern const char* const bassNames[numBassSounds];
struct BassVoice
{
    void start (int sound, double midi, double rate);
    void slideTo (double midi);                   // 弾き直さずに、音の高さだけなめらかに移す
    double tick (double tune);                    // tune は高さの倍率
    int sound = 0;
private:
    double saw (double& phase, double step);
    double lowpass (double in, double hz, double damping, int stage);
    double sr = 48000, freq = 55, target = 55, phase = 0, phase2 = 0, phase3 = 0, ic1[2] {}, ic2[2] {};
    double glide = 0, env[3] { 1, 1, 1 }, fall[3] { 1, 1, 1 };        // 減衰は、1サンプルごとに決まった倍率を掛けて進める
};
// 何度も使う計算の、軽くて十分に正確な版 (誤差は 1e-9 以下)
inline double floorOf (double v) { const double i = (double) (juce::int64) v; return i > v ? i - 1.0 : i; }
inline double sinTurns (double turns)             // sin (2πx)
{
    double x = turns - floorOf (turns + 0.5);      // -0.5..0.5
    if (x > 0.25) x = 0.5 - x; else if (x < -0.25) x = -0.5 - x;
    x *= juce::MathConstants<double>::twoPi;
    const double q = x * x;
    return x * (1 + q * (-1.0 / 6 + q * (1.0 / 120 + q * (-1.0 / 5040 + q * (1.0 / 362880 + q * (-1.0 / 39916800 + q / 6227020800.0))))));
}
inline double tanOf (double x)                     // 0 から 1.4 まで
{
    if (x > 0.5) return std::tan (x);
    const double q = x * x;
    return x * (945 + q * (q - 105)) / (945 + q * (15 * q - 420));
}
double midiHz (double midi);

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
// ---- XY ページ。全体にかけるエフェクト ----
enum Xy { xyFilter, xySlicer, xyLoop, xyReverb, xyDelay, xyFlanger, xyCrush, numXy };
extern const char* const xyNames[numXy];
struct XyPoint { int type = -1; float x = 0.5f, y = 0.5f; };      // type -1 = 触れていない
juce::String xyDescribeX (int type, double x);     // 画面に出す値
juce::String xyDescribeY (int type, double y);
juce::uint32 packXy (const XyPoint&);              // 指の動きは1点を32ビットに詰めて覚える
XyPoint unpackXy (juce::uint32);
constexpr int motionPerBar = 96, maxMotionBars = 32, maxMotion = maxMotionBars * motionPerBar;
constexpr int xySlots = 2;                        // 同時に2つまで。左右に並べる

// ---- ミックス画面。フェーダーと MUTE の動きの1点。0 = 記録なし ----
constexpr float faderLow = -36.0f, faderHigh = 12.0f;                 // いちばん下は無音
enum MixBits { mixFader = 1, mixMute = 2 };
inline float faderGain (float db) { return db <= faderLow + 0.05f ? 0.0f : std::pow (10.0f, db / 20.0f); }
inline juce::uint32 packFader (float db) { return 1u + (juce::uint32) juce::roundToInt (juce::jlimit (0.0f, 1.0f, (db - faderLow) / (faderHigh - faderLow)) * 16383.0f); }
inline juce::uint32 packMute (bool m) { return m ? 2u << 16 : 1u << 16; }
inline bool hasFader (juce::uint32 v) { return (v & 0xffffu) != 0; }
inline bool hasMute (juce::uint32 v) { return (v >> 16) != 0; }
inline float faderOf (juce::uint32 v) { return faderLow + (faderHigh - faderLow) * (float) ((v & 0xffffu) - 1u) / 16383.0f; }
inline bool muteOf (juce::uint32 v) { return (v >> 16) == 2u; }

struct EngineParams
{
    std::array<XyPoint, xySlots> xy;              // 今触れている位置 (Hold 中も)
    bool xyMute = false;                          // 記録した動きを止める
    LayerParams sample, drums, bass, sample2;
    LayerParams& at (int l) { return l == drumLayer ? drums : l == bassLayer ? bass : l == sample2Layer ? sample2 : sample; }
    const LayerParams& at (int l) const { return const_cast<EngineParams*> (this)->at (l); }
};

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
    void setKit (Kit::Ptr, int source = 0);       // オーディオスレッド以外から。source 1 = Sample2
    void setDrums (DrumKit::Ptr);                 // 同上
    void collectGarbage();                        // 同上。定期的に呼ぶ
    void process (juce::AudioBuffer<float>&, const juce::MidiBuffer&, const EngineParams&, const Transport&);

    struct Voice
    {
        bool active = false, releasing = false;
        bool sustain = false;                     // つないだ音。切れ端の終わりを越えて鳴らし続ける
        int slice = 0, note = -1;
        double pos = 0, start = 0, end = 0;
        juce::int64 samplesLeft = -1;             // -1 = 長さ指定なし
        float gain = 1, env = 0;
    };
    // 叩いた音を書き込むための覚え書き
    struct Take { int step = -1; juce::int64 abs = 0; };
    // 一度に1音だけ鳴るレイヤーのマス目。値は切れ端の番号か、ベースの音の高さ
    struct Lane
    {
        std::array<std::atomic<int>, maxSteps> steps;     // 小節順に詰めて並べる
        std::atomic<int> bars { 1 }, perBar { 16 };
        std::atomic<int> audition { -1 };         // 画面からの試聴
        std::atomic<int> shownStep { -1 }, shown { -1 };  // 今のマスと、鳴っている切れ端 (音)
        std::array<Take, maxSlices + bassNotes> takes;
        juce::int64 skip = 0;                     // 書き込んだ直後の二度鳴りを防ぐ
    };
    // 録音を刻んで鳴らすレイヤー。Sample と Sample2 で同じものを使う
    struct Sampler : Lane
    {
        std::atomic<float> shownPos { 0.0f };     // Clip 内の再生位置 0..1
        Kit::Ptr current, pending, trash;
        std::array<Voice, 8> voices;
        void trigger (int slice, int note, juce::int64 length, bool sustain);
        void render (float* l, float* r, int n, double inc, float attackInc, float releaseInc);
    };
    struct Bass : Lane
    {
        std::atomic<int> sound { 0 };
        struct Playing { bool active = false, releasing = false; int note = -1, pitch = 0; juce::int64 left = -1; double env = 0; BassVoice voice; };
        std::array<Playing, 4> voices;
        void trigger (int pitch, int note, juce::int64 length, bool slide, double sr);
        void render (float* l, float* r, int n, double tune, double sr);
    };
    std::array<Sampler, 2> samplers;              // 0 = Sample, 1 = Sample2
    Bass bass;
    Lane& lane (int layer) { return layer == bassLayer ? static_cast<Lane&> (bass) : samplers[layer == sample2Layer ? 1 : 0]; }
    const Lane& lane (int layer) const { return const_cast<Engine*> (this)->lane (layer); }
    // Sample の近道
    std::array<std::atomic<int>, maxSteps>& steps { samplers[0].steps };
    std::atomic<int>& bars { samplers[0].bars };
    std::atomic<int>& stepsPerBar { samplers[0].perBar };
    std::atomic<int>& audition { samplers[0].audition };
    std::atomic<int>& shownStep { samplers[0].shownStep };
    std::atomic<int>& shownSlice { samplers[0].shown };

    std::atomic<int> drumBars { 1 }, drumStepsPerBar { 16 }, shownDrumStep { -1 };
    // ドラム: 音ごとのマス目 (1 = 鳴らす, 2 = 前からつながる) と、音量・高さ
    std::array<std::array<std::atomic<juce::uint8>, maxSteps>, numDrums> drumSteps;
    std::array<std::atomic<float>, numDrums> drumLevelDb, drumTune;
    std::atomic<int> auditionDrum { -1 };
    std::atomic<int> shownDrums { 0 };            // 鳴っている音のビット

    // ---- XY ページで記録した指の動き ----
    std::array<std::array<std::atomic<juce::uint32>, maxMotion>, xySlots> motion;
    std::atomic<int> motionBars { 1 };
    std::array<std::atomic<juce::uint32>, xySlots> shownXy { 0u, 0u };      // 今かかっている位置
    std::atomic<float> shownMotion { -1.0f };     // 記録の中の再生位置 0..1

    // ---- ミックス画面で記録した、レイヤーごとの動き ----
    std::array<std::array<std::atomic<juce::uint32>, maxMotion>, numLayers> mix;
    std::atomic<int> mixBars { 1 };
    void refreshMixFlags();                       // mix を書き換えたあとに呼ぶ
    std::array<std::atomic<bool>, numLayers> mixHasFader, mixHasMute;
    std::array<std::atomic<int>, numLayers> mixTouch, mixHeld;           // 画面で動かした・つかんでいる (MixBits)
    std::array<std::atomic<float>, numLayers> takeDb;                    // 録音を始める前の値。触っていない所はこれで鳴らす
    std::array<std::atomic<bool>, numLayers> takeMute;
    std::array<std::atomic<float>, numLayers> shownDb, meter;            // 今の音量と、出ている音の大きさ
    std::array<std::atomic<bool>, numLayers> shownMute;
    std::atomic<float> shownMix { -1.0f };        // 記録の中の再生位置 0..1
    enum RecordTarget { recordNotes, recordFx, recordMix };
    std::atomic<int> recordTarget { recordNotes };       // Rec で何を書き込むか。音はどの画面でも書き込む

    // ---- パッド ----
    void pad (int layer, int row, bool down);     // 画面スレッドから。鳴らす / 指を離す
    std::atomic<int> keyLayer { sampleLayer };    // MIDI チャンネル1 で弾くレイヤー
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
    std::array<Scope, numLayers> scopes;
    float peakBeforeLimit = 0;                    // 書き出し時の確認用

    // フィルターの周波数。画面の曲線と音で同じ式を使う
    static float lowPassHz (float v)       { return 90.0f * std::pow (200.0f, v); }
    static float highPassHz (float v)      { return 20.0f * std::pow (300.0f, v); }
    static float lowPassDamping (float v)  { return 0.55f + 0.86f * v * v; }
    static constexpr float highPassDamping = 0.9f;
    static float lowPassDry (float v)      { return juce::jlimit (0.0f, 1.0f, (v - 0.95f) * 20.0f); }   // 効きなしの位置では素通し
    static float highPassWet (float v)     { return juce::jlimit (0.0f, 1.0f, v * 20.0f); }

    Engine();

private:
    struct Event { int offset, order, row, note; juce::int64 length; bool off; int layer; bool sustain; };   // layer -1 = 全部
    struct DrumVoice { bool active = false, releasing = false, live = false; juce::int64 hold = -1; double pos = 0; float env = 1, decay = 1; };

    void triggerDrum (int track, juce::int64 hold, bool live);
    void renderDrums (float* l, float* r, int n, const LayerParams&);
    void addEvent (const Event&);

    double sr = 44100.0;
    juce::SpinLock kitLock;
    DrumKit::Ptr drums, drumsPending, drumsTrash;
    std::array<std::array<DrumVoice, 2>, numDrums> drumVoices;
    juce::AudioBuffer<float> work;                // レイヤーごとの音を作る場所
    std::array<int, numLayers> quiet {};          // 音が途切れてからの長さ。長く続いたら計算を休む

    static constexpr int padNote = 1000;          // パッドの音につける番号 (MIDI ノートと重ならない)
    struct PadEvent { int layer; bool down; int row; };
    juce::AbstractFifo padFifo { 128 };
    std::array<PadEvent, 128> padQueue;

    std::array<Take, numDrums> drumTakes;
    std::array<juce::int64, numDrums> drumSkip;
    void beginTake (int layer, int row, double ppq, const Transport&);
    void endTake (int layer, int row, double ppq, const Transport&);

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
    std::array<Clock, numLayers> clocks;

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
        float amountSet = -1;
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
        float driveSet = -1, pre = 1, post = 1, bias = 0, driveMix = 0, driveRest = 0, compAt = 1, compGain = 1, compDrive = -1;      // DRIVE が動いたときだけ計算し直す
        float revSet = -1, revDry = 1, revWet = 0;
        Reverb reverb;
    };
    std::array<Chain, numLayers> chains;

    // XY ページのエフェクト。混ぜたあとの音にかかる
    struct Master
    {
        void prepare (double rate);
        void tick (float& l, float& r, const XyPoint&, double beat, double samplesPerBeat);
        bool resting() const { return gate <= 0 && now < 0 && reverbQuiet >= asleep && echoQuiet >= asleep; }
        void listen (const float* l, const float* r, int n);      // 休んでいる間は、Loop のために音を覚えておくだけ
        static double lowHz (double x)         { return 18000.0 * std::pow (80.0 / 18000.0, juce::jmax (0.0, (0.5 - x) * 2.0)); }
        static double highHz (double x)        { return 20.0 * std::pow (450.0, juce::jmax (0.0, (x - 0.5) * 2.0)); }
        static double dampingOf (double y)     { return 1.3 * std::pow (0.07, y); }      // Q は 0.8 から 11 まで。上へ行くほど鋭い
        static double reverbSeconds (double x) { return 0.9 + 1.9 * (2.6 * x - 0.2); }
        static double flangerHz (double x)     { return 0.06 * std::pow (100.0, x); }
        static double crushHz (double x)       { return 20000.0 * std::pow (0.03, x); }
        static double crushBits (double y)     { return 12.0 - 9.5 * y; }
    private:
        struct Svf2 { double a = 0, b = 0, a1 = 0, a2 = 0, a3 = 0; };
        void begin (const XyPoint&, double beat, double samplesPerBeat);
        static double filter (Svf2&, double in, bool high, double k);
        double sr = 44100, gate = 0, gateStep = 0, follow = 0, x = 0.5, y = 0.5, rawX = 0.5, rawY = 0.5;
        int now = -1, asleep = 0;
        Svf2 svf[4];                              // 左右のローパス、左右のハイパス
        double lpX = -1, lpY = -1, damping = 1;
        double slice = 1, sliceCoef = 0;
        std::vector<float> ring[2], grab[2], echo[2], comb[2];
        int ringPos = 0, grabbed = 0, loopLength = 0;
        juce::int64 since = 0;
        double loopRatio = 1, loopPos = 0, join[2] {}, last[2] {}, joinCoef = 0;
        double lfo = 0, crushPhase = 1, crushed[2] {}, speedX = -1, speed = 0;
        int combPos = 0;
        Reverb reverb;
        double reverbX = -1;
        int reverbQuiet = 0, echoQuiet = 0, echoPos = 0, echoTime = 0, echoOld = 0, echoZone = 0;
        double echoFade = 1, echoBack = 0, echoLow = 0, echoHigh = 0, echoDamp[2] {}, echoCut[2] {};
    };
    std::array<Master, xySlots> masters;          // 左のエフェクトのあとに、右のエフェクト

private:
    struct MixState { int latched = 0; juce::int64 lastPoint = -1; float gain = 1; bool fresh = true, wasMuted = false; };
    std::array<MixState, numLayers> mixState;
    float mixCoef = 0.005f;
    bool wasMixing = false;
    void mixLayer (int layer, float* l, float* r, int n, const LayerParams&, const Transport&, bool rec, bool mixing);
    double freeBeat = 0;                          // 止まっている間も、XY の拍は進める
    void applyMaster (float* l, float* r, int n, const EngineParams&, const Transport&, bool rec);
};
}
