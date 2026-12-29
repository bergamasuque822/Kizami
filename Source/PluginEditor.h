// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "PluginProcessor.h"
#include <juce_dsp/juce_dsp.h>
#include <map>

// 同梱フォント (Barlow)
struct KizamiFonts
{
    KizamiFonts();
    juce::Typeface::Ptr medium, bold;
    juce::String japanese;                         // 日本語のファイル名用
};

class KizamiLook : public juce::LookAndFeel_V4
{
public:
    KizamiLook();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
private:
    juce::SharedResourcePointer<KizamiFonts> fonts;
};

// 曲全体から使う範囲を選ぶ
class Overview : public juce::Component, private juce::ChangeListener
{
public:
    explicit Overview (KizamiProcessor&);
    ~Overview() override;
    void refresh();
    void zoomButton (double factor);
    juce::Range<double> visibleRange() const { return { viewStart, viewStart + viewLen }; }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }
    void zoom (double factor, double centre);
    void scroll (double seconds);
    double toTime (double x) const { return viewStart + x / juce::jmax (1, getWidth()) * viewLen; }
    double toX (double t) const    { return (t - viewStart) / viewLen * getWidth(); }
    enum Mode { none, left, right, move, create };
    Mode hit (int x) const;

    KizamiProcessor& proc;
    juce::AudioThumbnailCache cache { 2 };
    juce::AudioThumbnail thumb;
    juce::File shown;
    double viewStart = 0, viewLen = 1, selA = 0, selLen = 0, dragA = 0, dragLen = 0;
    Mode mode = none;
};

// 選んだ範囲と、切る位置
class SliceView : public juce::Component
{
public:
    explicit SliceView (KizamiProcessor& p) : proc (p) {}
    void refresh();
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
private:
    int boundAt (int x) const;
    KizamiProcessor& proc;
    KizamiProcessor::View view;
    std::vector<float> peaks;
    const kizami::Clip* peaksFor = nullptr;
    int peaksWidth = 0, dragging = -1, playing = -1;
    bool fresh = false;
    float pos = 0;
};

// 編集する小節を選ぶタブ。再生中の小節には印がつく
class BarTabs : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit BarTabs (KizamiProcessor& p) : proc (p) {}
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    int selected = 0;
    std::function<void()> onChange;
private:
    static constexpr int tabW = 34;
    KizamiProcessor& proc;
    int playing = -1;
};

// 1小節分のマス目。一度に1音だけのレイヤー (Sample, Sample2, Bass) で使う
class StepGrid : public juce::Component
{
public:
    explicit StepGrid (KizamiProcessor& p) : proc (p) {}
    void refresh();
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    int bar = 0;                                   // 表示している小節
    std::function<void (int)> onMenu;               // 名前の上で右クリック
private:
    static constexpr int padW = 48, maxRows = 16;  // ベースは行が多いので、16行ずつ見せて上下に送る
    struct Row { int value; juce::String label; juce::Colour colour; bool off, strong; };
    int shownRows() const   { return layer == kizami::bassLayer ? juce::jmin (maxRows, (int) rows.size()) : (int) rows.size(); }
    bool scrolls() const    { return shownRows() < (int) rows.size(); }
    int gridRight() const   { return getWidth() - (scrolls() ? 12 : 0); }
    void scrollTo (int);
    juce::Rectangle<float> cell (int step, int line) const;
    bool locate (juce::Point<int>, int& step, int& row) const;       // row は値 (切れ端の番号か音の高さ)
    KizamiProcessor& proc;
    std::vector<Row> rows;                         // 上から順に
    int layer = 0, perBar = 16, step = -1, playing = -1, beats = 4, top = 1000;
    float wheel = 0;
    bool erasing = false, linking = false, scrolling = false;
    int downStep = 0, downRow = 0;
    KizamiProcessor::Pattern before;
};

// 選んだベースの音の形
class BassView : public juce::Component
{
public:
    explicit BassView (KizamiProcessor& p) : proc (p) {}
    void refresh();
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    KizamiProcessor& proc;
    int sound = -1, note = 9, lit = -1;
    void build();
    std::vector<float> wave;                       // 横1画素ごとの下端と上端
    juce::Path line;                               // 描く線。音か大きさが変わったときだけ作り直す
    float lineScale = 0;
    int waveNote = -1, wide = 0;
};

// ドラムのマス目。行が音、列が時間
class DrumGrid : public juce::Component
{
public:
    explicit DrumGrid (KizamiProcessor& p) : proc (p) {}
    void refresh();
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    int trackAt (int y) const { return juce::jlimit (0, kizami::numDrums - 1, y * kizami::numDrums / juce::jmax (1, getHeight())); }
    int bar = 0, selected = 0;
    std::function<void()> onSelect;
    std::function<void (int)> onMenu;               // 名前の上で右クリック
private:
    static constexpr int padW = 120;
    juce::Rectangle<float> cell (int step, int track) const;
    bool locate (juce::Point<int>, int& step, int& track) const;
    KizamiProcessor& proc;
    KizamiProcessor::View view;
    int perBar = 16, step = -1, playing = 0, beats = 4;
    bool erasing = false, linking = false;
    int downStep = 0;
    KizamiProcessor::Pattern before;
};

// 叩いて鳴らすパッド
class PadGrid : public juce::Component
{
public:
    explicit PadGrid (KizamiProcessor& p) : proc (p) {}
    ~PadGrid() override { releaseAll(); }
    void refresh();
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void keys();                                   // キーボードの 1234 / QWER / ASDF / ZXCV
    void releaseAll();
    std::function<void (int)> onMenu;               // 名前の上で右クリック
private:
    juce::Rectangle<int> area (int pad) const;
    void press (int source, int pad);
    void release (int source);
    KizamiProcessor& proc;
    KizamiProcessor::View view;
    int count = 0, columns = 4, layer = 0, lit = 0;
    std::vector<int> notes;                        // ベースのとき、パッドごとの音
    int valueOf (int pad) const { return layer == kizami::bassLayer ? notes[(size_t) pad] : pad; }
    std::map<int, int> down;                       // 指やキーごとに、押しているパッド
    juce::Image waves;
};

// 選んだドラム音の波形と、その音だけの音量・高さ
class DrumView : public juce::Component
{
public:
    explicit DrumView (KizamiProcessor&);
    void refresh (int track);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    static constexpr int side = 270;
    KizamiProcessor& proc;
    KizamiProcessor::View::Drum drum;
    int track = 0;
    juce::Slider level { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Slider tune { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
};

// 出ている音のスペクトラムの上で、HIGH PASS と LOW PASS の点を動かす
class FilterView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit FilterView (KizamiProcessor&);
    void setLayer (int);
    void tick();
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    static juce::String describe (bool low, float value);
private:
    struct Band { juce::RangedAudioParameter* param; float shown = -1; };
    float xOf (float hz) const   { return std::log (hz / 20.0f) / std::log (1000.0f) * (float) getWidth(); }
    float hzOf (float x) const   { return 20.0f * std::pow (1000.0f, x / (float) juce::jmax (1, getWidth())); }
    juce::Point<float> node (int band) const;
    int nearest (juce::Point<float>) const;
    float gainAt (float hz) const;
    float yOf (float db) const   { return juce::jmap (db, 9.0f, -39.0f, 0.0f, (float) getHeight()); }

    KizamiProcessor& proc;
    std::array<Band, 2> bands;                     // 0 = high pass, 1 = low pass
    int hover = -1, drag = -1;
    float grab = 0;
    static constexpr int order = 12, size = 1 << order;
    juce::dsp::FFT fft { order };
    std::array<float, size * 2> work {};
    std::array<float, size> window {};
    std::array<float, size / 2> level {};
    bool quiet = true;
    int layer = 0;
    struct Column { float from, to, tilt; };       // 画面の横位置ごとの、読む周波数の範囲と補正
    std::vector<Column> columns;
    juce::Path curve, under;                       // つまみが動いたときだけ作り直す
    std::array<float, 5> curveKey {};
    float columnsRate = 0;
};

// XY ページの大きなパッド。触れている間、選んだエフェクトが全体にかかる
class XyPad : public juce::Component
{
public:
    explicit XyPad (KizamiProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::CrosshairCursor); }
    ~XyPad() override;
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent& e) override { release (e.source.getIndex()); }
    void release (int source = -1);                // -1 = 全部
    void set (int slot, const char* id, float value);
    std::function<bool()> shiftDown = [] { return juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown(); };
private:
    std::array<bool, kizami::xySlots> shiftHeld {};              // Shift を押している間だけ、離しても効かせている側
    juce::Rectangle<float> area (int slot) const;  // 2つ選ぶと、左右に半分ずつ
    void follow (const juce::MouseEvent&, int slot);
    void paintPane (juce::Graphics&, int slot);
    void paintTimeline (juce::Graphics&);
    static constexpr int timeline = 74;
    KizamiProcessor& proc;
    std::map<int, int> touching;                   // 指ごとの、触れている側
    void repaintMark (int slot, juce::uint32 at);  // 指の位置を示す線と丸のまわりだけ
    std::array<juce::uint32, kizami::xySlots> shown { 0u, 0u };
    float playing = -1;
    struct Block { juce::Rectangle<float> box; int type; juce::Path line; };
    std::vector<Block> blocks;                     // タイムラインに描くもの。記録が変わったときだけ作り直す
    std::array<bool, kizami::xySlots> used {};
    struct Trail { juce::Path line; int type; };
    std::array<std::vector<Trail>, kizami::xySlots> trails;     // パッドに重ねる、記録した動き
    juce::uint64 blocksKey = 0;
    std::array<juce::uint64, kizami::xySlots> trailsKey {};
};

// パッドの録音中に出すタイムライン
class PadTimeline : public juce::Component
{
public:
    explicit PadTimeline (KizamiProcessor& p) : proc (p) { setInterceptsMouseClicks (false, false); }
    void tick();
    void paint (juce::Graphics&) override;
private:
    KizamiProcessor& proc;
    int shown = -1;
};

// レイヤーごとのフェーダーと MUTE。下は、その動きを記録したタイムライン
class MixView : public juce::Component
{
public:
    explicit MixView (KizamiProcessor& p) : proc (p) {}
    ~MixView() override { release(); }
    void tick();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent& e) override { release (e.source.getIndex()); }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void release (int source = -1);
private:
    static constexpr int timeline = 122;
    struct Drag { int strip; float offset; };
    juce::RangedAudioParameter* param (int strip, const char* id) const;
    juce::Rectangle<float> strip (int) const, track (int) const, muteArea (int) const;
    float yOf (int strip, float db) const;
    void setDb (int strip, float db);
    KizamiProcessor& proc;
    std::map<int, Drag> drags;                     // 指ごとの、つかんでいるフェーダー
    std::array<float, kizami::numLayers> shownDb {}, levels {};
    std::array<bool, kizami::numLayers> shownMute {};
    float playing = -1;
    juce::Rectangle<float> meterArea (int strip) const;
    struct Move { juce::Path line, under; };
    struct Lane { std::vector<juce::Rectangle<float>> muted, open; std::vector<Move> moves; };
    std::array<Lane, kizami::numLayers> lanes;     // タイムラインに描くもの。記録が変わったときだけ作り直す
    juce::uint64 lanesKey = 0;
};

// 書き出しの設定。外側をクリックすると閉じる
class ExportPanel : public juce::Component
{
public:
    explicit ExportPanel (KizamiProcessor&);
    void open();
    void tick();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    void chooseTarget();
    juce::Rectangle<int> box() const { return { getWidth() - 14 - 306, 38, 306, 246 }; }
    KizamiProcessor& proc;
    juce::ComboBox type, quality, rate, repeats;
    void fillQuality();
    juce::TextButton save;
    juce::String info, status;
    juce::File folder;
    std::unique_ptr<juce::FileChooser> chooser;
};

// 版の番号とライセンス。外側をクリックすると閉じる
class AboutPanel : public juce::Component
{
public:
    AboutPanel();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    juce::Rectangle<int> box() const { return getLocalBounds().withSizeKeepingCentre (640, 600); }
    juce::TextEditor text;
    juce::TextButton close { "Close" };
};

// 単体版のウィンドウを、タイトルバーが画面の外へ出ない範囲だけで動かす。
// JUCE の枠は大きさの制限だけを見て、位置の制限を捨ててしまうので、その後に位置を整える
class KeepOnScreen : public juce::ComponentBoundsConstrainer
{
public:
    ~KeepOnScreen() override { detach(); }
    void attach (juce::ResizableWindow*);
    void detach();
    void checkBounds (juce::Rectangle<int>& bounds, const juce::Rectangle<int>& previous, const juce::Rectangle<int>& limits, bool top, bool left, bool bottom, bool right) override;
private:
    juce::Component::SafePointer<juce::ResizableWindow> window;
    juce::ComponentBoundsConstrainer* inner = nullptr;
};

class KizamiEditor : public juce::AudioProcessorEditor,
                     public juce::FileDragAndDropTarget,
                     private juce::ChangeListener,
                     private juce::Timer
{
public:
    explicit KizamiEditor (KizamiProcessor&);
    ~KizamiEditor() override;
    void parentHierarchyChanged() override;
    void paint (juce::Graphics&) override {}
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool) override;
    void updateView();
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { body.dragOver = true;  body.repaint(); }
    void fileDragExit (const juce::StringArray&) override            { body.dragOver = false; body.repaint(); }

private:
    KeepOnScreen keepOnScreen;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override;
    void refresh();
    void chooseFile();
    void togglePlay();
    void setLayer (int);
    void showSoundMenu (bool atMouse = false);
    void showSliceMenu (int slice);
    void chooseDrumFile();

    static constexpr int W = 980, H = 761;
    struct Body : juce::Component
    {
        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        bool dragOver = false, padHint = false, xy = false, mix = false;
        juce::String title, hint, gridHint, high, low;
        juce::Image logo;
        int layer = 0;
    } body;

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryVerticalDrag, juce::Slider::TextBoxBelow };
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };

    KizamiProcessor& proc;
    KizamiLook look;
    Overview overview;
    SliceView sliceView;
    StepGrid grid;
    BarTabs tabs;
    DrumGrid drumGrid;
    DrumView drumView;
    BassView bassView;
    PadGrid pads;
    FilterView filter;
    XyPad xyPad;
    MixView mixView;
    PadTimeline padTimeline;
    void fillBars();
    float highShown = -1, lowShown = -1;
    double bpmShown = -1;
    int playShown = -1;
    bool longBars = false;                          // 小節数の選択肢。FX とミックスは 32 まで
    std::array<juce::TextButton, kizami::numXy> xyButtons;
    void setView (bool pads, bool xy, bool mix = false);
    void chooseXy (int effect);
    int newerSlot = 0;                              // あとから選んだ側
    ExportPanel exportPanel;
    AboutPanel aboutPanel;
    juce::Label bpm;
    juce::ComboBox slicesBox, barsBox, stepsBox, bassBox, keyBox;
    juce::TextButton open, about, exportButton, play, zoomIn, zoomOut, even, snap, shuffle, undo, redo, clear, mute,
                     sampleTab, sample2Tab, bassTab, drumTab, allNotes, soundButton, loadButton, linkButton,
                     stepsTab, padsTab, xyTab, mixTab, rec, click, hold, xyHold;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAtt;
    std::array<Knob, 5> knobs;
    juce::Slider fine { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Slider output { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> fineAtt, outAtt;
    juce::TooltipWindow tooltips { this, 600 };
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KizamiEditor)
};
