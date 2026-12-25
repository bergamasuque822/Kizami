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
    double getTailLengthSeconds() const override { return 3.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- 画面から使う操作 ----
    struct View                                    // 画面表示用の写し
    {
        juce::File file;
        double start = 0, length = 0;              // 選択範囲 (秒)
        int numSlices = 8;
        std::array<double, kizami::maxSlices + 1> bounds {};
        kizami::Clip::Ptr clip;
        juce::String error;
        bool loading = false;
        struct Drum
        {
            juce::String name;
            int builtIn = -1;                      // -1 = 自分で読み込んだ音, -2 = 消した (空)
            kizami::Clip::Ptr clip;
        };
        std::array<Drum, kizami::numDrums> drums;
        std::array<bool, kizami::maxSlices> removed {};               // 消した切れ端
        int clipId = 0;                            // 切り出すたびに増える番号
    };
    View getView() const;

    void openFile (const juce::File&);
    void setSelection (double startSec, double lengthSec);
    void setNumSlices (int);
    void setBound (int index, double fraction);
    void evenSlices();
    void snapToOnsets();

    void setBars (int layer, int bars);            // 小節数はレイヤーごとに違ってよい
    int getBars (int l) const { return l == 1 ? engine.drumBars.load() : engine.bars.load(); }
    int getStep (int l) const { return l == 1 ? engine.shownDrumStep.load() : engine.shownStep.load(); }
    void setStepsPerBar (int layer, int steps);
    int getStepsPerBar (int l) const { return l == 1 ? engine.drumStepsPerBar.load() : engine.stepsPerBar.load(); }
    struct Pattern
    {
        int bars = 1, drumBars = 1, perBar = 16, drumPerBar = 16;
        std::vector<int> steps;                                      // 切れ端の番号, rest, held
        std::array<std::vector<int>, kizami::numDrums> drums;        // 1, rest, held
        std::vector<int>& lane (int l, int row) { return l == 1 ? drums[(size_t) row] : steps; }
        bool operator== (const Pattern& o) const
        {
            return bars == o.bars && drumBars == o.drumBars && perBar == o.perBar && drumPerBar == o.drumPerBar
                && steps == o.steps && drums == o.drums;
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

    void setStep (int step, int slice);            // step はパターン全体での番号
    void shuffle();
    void clearSteps();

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
    std::atomic<int> layer { 0 };                  // 画面に出しているレイヤー (0 = サンプル, 1 = ドラム)

    void undoSteps();
    void redoSteps();
    bool isPatternEmpty() const;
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
        juce::File file;
        double start = 0, length = 0;              // start < 0 なら自動で決める
        int id = 0;
    };
    void requestLoad (const juce::File&, double start, double length);
    void runJob (const Job&);
    kizami::EngineParams readParams() const;
    void rebuildDrums();                           // 同上
    void setDrum (int track, View::Drum);
    void rebuildKit();                             // lock を持って呼ぶ
    void timerCallback() override;
    static void fillEven (View&);

    mutable juce::CriticalSection lock;
    View model;
    std::atomic<int> jobId { 0 };
    std::atomic<bool> closing { false };
    std::atomic<bool> dirty { false };

    juce::MemoryBlock encoded;                     // 保存用に圧縮した音
    kizami::Clip::Ptr encodedFor;

    // Undo / Redo の1回ぶん。打ち込みのほか、切る位置とドラムの音も覚える
    struct Snapshot
    {
        Pattern pattern;
        int numSlices = 8;
        std::array<double, kizami::maxSlices + 1> bounds {};
        std::array<bool, kizami::maxSlices> removed {};
        int clipId = 0;                            // 録音そのものは抱えず、同じものかどうかだけ見る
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
    std::array<Raw, 2> raw;                        // 0 = サンプル, 1 = ドラム
    juce::ThreadPool pool { 1 };                   // 最後に宣言 = 最初に破棄

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KizamiProcessor)
};
