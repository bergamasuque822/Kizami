// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"

class KizamiProcessor : public juce::AudioProcessor,
                        public juce::ChangeBroadcaster,
                        private juce::Timer
{
public:
    KizamiProcessor();
    ~KizamiProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Kizami"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 6.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- 画面から使う操作 ----
    struct Source                                  // 録音と、その刻み方。Sample と Sample2 に1つずつ
    {
        juce::File file;
        double start = 0, length = 0;              // 選択範囲 (秒)
        int numSlices = 8;
        std::array<double, kizami::maxSlices + 1> bounds {};
        kizami::Clip::Ptr clip;
        juce::String error;
        bool loading = false;
        std::array<bool, kizami::maxSlices> removed {};               // 消した切れ端
        int clipId = 0;                            // 切り出すたびに増える番号
    };
    struct View : Source                           // 画面表示用の写し
    {
        struct Drum
        {
            juce::String name;
            int builtIn = -1;                      // -1 = 自分で読み込んだ音, -2 = 消した (空)
            kizami::Clip::Ptr clip;
        };
        std::array<Drum, kizami::numDrums> drums;
    };
    View getView (int source = -1) const;          // -1 = 画面に出しているほう
    int source() const { return layer == kizami::sample2Layer ? 1 : 0; }

    // ---- ここから setSliceRemoved までは、画面に出しているほうの録音に効く ----
    void openFile (const juce::File&);
    void setSelection (double startSec, double lengthSec);
    void setNumSlices (int);
    void setBound (int index, double fraction);
    void evenSlices();
    void snapToOnsets();

    void setBars (int layer, int bars);            // 小節数はレイヤーごとに違ってよい
    int getBars (int l) const { return l == kizami::drumLayer ? engine.drumBars.load() : engine.lane (l).bars.load(); }
    int getStep (int l) const { return l == kizami::drumLayer ? engine.shownDrumStep.load() : engine.lane (l).shownStep.load(); }
    void setStepsPerBar (int layer, int steps);
    int getStepsPerBar (int l) const { return l == kizami::drumLayer ? engine.drumStepsPerBar.load() : engine.lane (l).perBar.load(); }
    struct Pattern
    {
        std::array<int, kizami::numLayers> bars { 1, 1, 1, 1 }, perBar { 16, 16, 16, 16 };
        std::vector<int> steps, bass, steps2;                        // 切れ端の番号か音の高さ, rest, held
        std::array<std::vector<int>, kizami::numDrums> drums;        // 1, rest, held
        std::array<std::vector<juce::uint32>, kizami::xySlots> motion { std::vector<juce::uint32> ((size_t) kizami::motionPerBar, 0u), std::vector<juce::uint32> ((size_t) kizami::motionPerBar, 0u) };      // XY ページの指の動き
        std::array<std::vector<juce::uint32>, kizami::numLayers> mix { std::vector<juce::uint32> ((size_t) kizami::motionPerBar, 0u), std::vector<juce::uint32> ((size_t) kizami::motionPerBar, 0u), std::vector<juce::uint32> ((size_t) kizami::motionPerBar, 0u), std::vector<juce::uint32> ((size_t) kizami::motionPerBar, 0u) };      // ミックス画面の動き
        std::vector<int>& lane (int l, int row = 0) { return l == kizami::drumLayer ? drums[(size_t) row] : l == kizami::bassLayer ? bass : l == kizami::sample2Layer ? steps2 : steps; }
        bool operator== (const Pattern& o) const
        {
            return bars == o.bars && perBar == o.perBar && steps == o.steps && bass == o.bass && steps2 == o.steps2 && drums == o.drums && motion == o.motion && mix == o.mix;
        }
    };
    Pattern getPattern() const;
    void applyPattern (const Pattern&);

    // 画面からの打ち込み。row は切れ端の番号かドラムの行
    enum class Cell { empty, start, held };
    static Cell cellAt (Pattern&, int layer, int row, int step);
    static void place (Pattern&, int layer, int row, int step);      // 新しく1マス置く
    static void erase (Pattern&, int layer, int row, int step);      // つながった音は丸ごと消す
    static void link (Pattern&, int layer, int row, int step);       // 前のマスとつなぐ / 切り離す
    static void drawLong (Pattern&, int layer, int row, int from, int to);
    std::atomic<bool> linkMode { false };
    std::atomic<bool> padView { false };           // マス目の代わりにパッドを出す
    void setRecording (bool);

    // ---- XY ページ ----
    std::atomic<bool> xyView { false };            // マス目とつまみの代わりに、大きなパッドを出す
    std::atomic<bool> xyHold { false };            // 離しても効かせたままにする
    static const char* const xyPrefix[kizami::xySlots];            // "xy_" と "xy2_"
    int xyEffect (int slot) const;                 // 選んでいるエフェクト。-1 = なし
    void setMotionBars (int);                      // 記録の長さ
    void clearMotion();

    // ---- ミックス画面 ----
    std::atomic<bool> mixView { false };
    void setMixBars (int);
    void clearMix();
    bool isMixEmpty() const;
    void touchMix (int layer, int bits) { engine.mixTouch[(size_t) layer].fetch_or (bits); }      // 画面で動かしたことを伝える
    bool isMotionEmpty() const;

    void setStep (int step, int slice, int layer = 0);     // step はパターン全体での番号
    void shuffle (int layer = 0);
    void clearSteps (int layer = 0);

    // ---- ベース ----
    struct BassSettings
    {
        int sound = 1, root = 0;                   // root は C = 0
        bool minor = false, allNotes = false;      // allNotes = キーに関係なく半音すべてを並べる
        bool operator== (const BassSettings& o) const { return sound == o.sound && root == o.root && minor == o.minor && allNotes == o.allNotes; }
    };
    BassSettings getBass() const { const juce::ScopedLock sl (lock); return bass; }
    void setBass (BassSettings);                   // キーを変えると、打ち込んだ音も同じ度数へ移る
    static bool inKey (const BassSettings&, int note);
    static int moveToKey (int note, const BassSettings& from, const BassSettings& to);
    std::vector<int> bassRows (bool withUsed) const;       // 並べる音。低いほうから
    static juce::String noteName (int note, int majorRoot = 0);      // そのキーの調号に合わせて # か b で書く
    static bool usesFlats (int majorRoot);
    static juce::String keyName (int majorRoot);            // "Eb major (C minor)"

    // ---- ドラム ----
    void setDrumStep (int track, int step, bool on);
    void shuffleDrums();
    void clearDrums();
    bool areDrumsEmpty() const;
    void setDrumBuiltIn (int track, int type);
    void setDrumFromSlice (int track, int slice);
    void removeDrum (int track);                   // 音を消して空にする。打ち込んだマス目は残す
    void setSliceRemoved (int slice, bool);
    void loadDrum (int track, const juce::File&);  // 長くても10秒まで
    std::atomic<int> layer { 0 };                  // 画面に出しているレイヤー (kizami::Layer)

    void undoSteps();
    void redoSteps();
    bool isPatternEmpty (int layer = 0) const;
    bool canUndo() const { return ! undo.empty(); }
    bool canRedo() const { return ! redo.empty(); }
    void pushUndo();

    // ---- 書き出し (WAV / MP3) ----
    struct ExportInfo { int bars; double bpm, seconds; };        // seconds は1周の長さ
    bool hasSomethingToExport() const;
    ExportInfo getExportInfo() const;
    struct ExportFormat { bool mp3 = false; int bits = 24, kbps = 320, rate = 48000, repeats = 1; };
    void exportAudio (const juce::File&, ExportFormat);          // 裏で処理し、終わると exportState が変わる
    enum class ExportState { idle, busy, done, failed };
    std::atomic<ExportState> exportState { ExportState::idle };
    std::atomic<float> exportPeakDb { -100.0f };
    std::atomic<int> exportMp3 { 0 }, exportBits { 24 }, exportKbps { 320 }, exportRate { 48000 }, exportRepeats { 1 };    // 最後に選んだ形式

    kizami::Engine engine;
    static const char* const prefix[kizami::numLayers];    // つまみの ID の頭につく文字
    juce::AudioFormatManager formats;
    juce::AudioProcessorValueTreeState params;
    std::atomic<bool> preview { false };
    std::atomic<bool> hostPlaying { false };
    std::atomic<double> shownBpm { 120.0 };
    std::atomic<int> beatsPerBar { 4 };
    std::atomic<double> shownBarLength { 4.0 };
    std::atomic<double> ownBpm { 120.0 };          // スタンドアローンで使うテンポ
    bool isStandalone() const { return wrapperType == wrapperType_Standalone; }

    static constexpr double minLength = 0.25, maxLength = 60.0;

private:
    struct Job
    {
        int source = 0;
        juce::File file;
        double start = 0, length = 0;              // start < 0 なら自動で決める
        int id = 0;
    };
    void requestLoad (int source, const juce::File&, double start, double length);
    void runJob (const Job&);
    kizami::EngineParams readParams() const;
    void rebuildDrums();                           // 同上
    void setDrum (int track, View::Drum);
    void rebuildKit (int source);                  // lock を持って呼ぶ
    bool sounds (int layer, const kizami::EngineParams&) const;      // 何か鳴るか
    void timerCallback() override;
    static void fillEven (Source&);

    mutable juce::CriticalSection lock;
    std::array<Source, 2> sources;
    std::array<View::Drum, kizami::numDrums> drums;
    BassSettings bass;
    std::array<std::atomic<int>, 2> jobId { 0, 0 };
    std::atomic<bool> closing { false };
    std::atomic<bool> dirty { false };

    std::array<juce::MemoryBlock, 2> encoded;      // 保存用に圧縮した音
    std::array<kizami::Clip::Ptr, 2> encodedFor;

    // Undo / Redo の1回ぶん。打ち込みのほか、切る位置とドラムの音も覚える
    struct Snapshot
    {
        Pattern pattern;
        struct Cuts                                // 録音そのものは抱えず、同じものかどうかだけ見る
        {
            int numSlices = 8, clipId = 0;
            std::array<double, kizami::maxSlices + 1> bounds {};
            std::array<bool, kizami::maxSlices> removed {};
            bool operator== (const Cuts& o) const { return numSlices == o.numSlices && clipId == o.clipId && bounds == o.bounds && removed == o.removed; }
        };
        std::array<Cuts, 2> cuts;
        BassSettings bass;
        std::array<View::Drum, kizami::numDrums> drums;
        std::array<float, kizami::numDrums> levels {}, tunes {};
        bool operator== (const Snapshot&) const;
    };
    Snapshot takeSnapshot() const;
    void restore (const Snapshot&);
    std::vector<Snapshot> undo, redo;
    juce::Random random;
    double previewPpq = 0;
    bool previewWasOn = false;

    struct Raw { std::atomic<float> *pitch, *fine, *gate, *low, *high, *pump, *drive, *reverb, *vol, *mute; };
    std::array<Raw, kizami::numLayers> raw;
    struct RawXy { std::atomic<float> *on, *type, *x, *y, *unused; };
    std::array<RawXy, kizami::xySlots> rawXy;
    std::atomic<float>* rawXyMute = nullptr;
    juce::ThreadPool pool { 1 };                   // 最後に宣言 = 最初に破棄

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KizamiProcessor)
};
