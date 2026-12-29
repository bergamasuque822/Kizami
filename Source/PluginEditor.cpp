// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginEditor.h"
#include <BinaryData.h>

using namespace kizami;

namespace
{
const juce::Colour cChrome (0xff22252a), cDisplay (0xff0e1012), cLine (0xff2c3036), cLineHi (0xff474d55),
                   cControl (0xff30343a), cText (0xffd3d6da), cDim (0xff8b919a), cWave (0xffa9afb7),
                   cAccent (0xffe2b04a), cMute (0xffc0503f);

// 切れ端の色。暗い背景で見分けがつく範囲で、彩度を抑える
juce::Colour sliceColour (int i, int n)
{
    static const juce::uint32 c[] = { 0xffc79a52, 0xffc87a55, 0xffb9606d, 0xff9a72ab,
                                      0xff6f82c2, 0xff579cb8, 0xff5da68b, 0xff93a65b };
    static const juce::uint32 drumRows[numDrums] = { 0xffc79a52, 0xffc87a55, 0xffb9606d, 0xffae6a94, 0xff8f76b5, 0xff6f82c2, 0xff579cb8, 0xff55a5a0, 0xff6ba678, 0xff98a758 };
    if (n == numDrums) return juce::Colour (drumRows[juce::jlimit (0, numDrums - 1, i)]);
    const auto base = juce::Colour (c[juce::jlimit (0, 7, i * 8 / juce::jmax (1, n))]);
    return n > 8 && (i & 1) ? base.brighter (0.25f) : base;
}

// ベースの音の色。同じ音名はオクターブが違っても同じ色
juce::Colour noteColour (int note) { return sliceColour (note % 12 * 8 / 12, 8); }

juce::Font font (float h, bool bold = false)
{
    juce::SharedResourcePointer<KizamiFonts> f;
    return juce::Font (bold ? f->bold : f->medium).withHeight (h);
}

// Barlow にない文字 (日本語など) を含む名前は、Windows の日本語フォントで描く
juce::Font fontFor (const juce::String& text, float h)
{
    for (auto p = text.getCharPointer(); ! p.isEmpty(); ++p)
        if (*p > 0x24f)
            return juce::Font (juce::SharedResourcePointer<KizamiFonts>()->japanese, h * 0.92f, juce::Font::plain);
    return font (h);
}
}

KizamiFonts::KizamiFonts()
    : medium (juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowMedium_ttf, BinaryData::BarlowMedium_ttfSize)),
      bold (juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowSemiBold_ttf, BinaryData::BarlowSemiBold_ttfSize)),
      japanese (juce::Font::getDefaultSansSerifFontName())
{
    const auto all = juce::Font::findAllTypefaceNames();
    for (auto* f : { "Yu Gothic UI", "Meiryo UI", "Meiryo", "Yu Gothic", "MS UI Gothic", "IPAexGothic" })
        if (all.contains (f)) { japanese = f; break; }
}

//==============================================================================
KizamiLook::KizamiLook()
{
    setColour (juce::ScrollBar::thumbColourId, cLineHi);
    const auto clearC = juce::Colours::transparentBlack;
    setColour (juce::Slider::textBoxTextColourId, cText);
    setColour (juce::Slider::textBoxOutlineColourId, clearC);
    setColour (juce::Slider::textBoxBackgroundColourId, clearC);
    setColour (juce::Slider::textBoxHighlightColourId, cLineHi);
    setColour (juce::Label::textColourId, cText);
    setColour (juce::Label::textWhenEditingColourId, cText);
    setColour (juce::Label::outlineWhenEditingColourId, cLineHi);
    setColour (juce::Label::backgroundWhenEditingColourId, cDisplay);
    setColour (juce::TextEditor::textColourId, cText);
    setColour (juce::TextEditor::backgroundColourId, cDisplay);
    setColour (juce::TextEditor::outlineColourId, clearC);
    setColour (juce::TextEditor::focusedOutlineColourId, clearC);
    setColour (juce::TextEditor::highlightedTextColourId, cText);
    setColour (juce::TextEditor::highlightColourId, cLineHi);
    setColour (juce::CaretComponent::caretColourId, cAccent);
    setColour (juce::TextButton::buttonColourId, cChrome);
    setColour (juce::TextButton::buttonOnColourId, cControl.brighter (0.15f));
    setColour (juce::TextButton::textColourOffId, cText);
    setColour (juce::TextButton::textColourOnId, cText);
    setColour (juce::ComboBox::textColourId, cText);
    setColour (juce::PopupMenu::backgroundColourId, cControl);
    setColour (juce::PopupMenu::textColourId, cText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, cLineHi);
    setColour (juce::PopupMenu::highlightedTextColourId, cText);
}

juce::Font KizamiLook::getComboBoxFont (juce::ComboBox&) { return font (15.0f); }
juce::Font KizamiLook::getPopupMenuFont()                { return font (15.0f); }

void KizamiLook::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& b)
{
    g.setColour (b.isMouseOver (true) ? cControl.brighter (0.1f) : cControl);
    g.fillRoundedRectangle (0, 0, (float) w, (float) h, 2.0f);
    juce::Path p;
    p.addTriangle ((float) w - 15, h * 0.5f - 2, (float) w - 7, h * 0.5f - 2, (float) w - 11, h * 0.5f + 3);
    g.setColour (cDim);
    g.fillPath (p);
}

void KizamiLook::positionComboBoxText (juce::ComboBox& b, juce::Label& l)
{
    l.setBounds (4, 0, b.getWidth() - 20, b.getHeight());
    l.setFont (getComboBoxFont (b));
}

juce::Label* KizamiLook::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (font (15.0f));
    return l;
}

void KizamiLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down)
{
    if (! b.isEnabled()) return;
    g.setColour (down ? c.brighter (0.2f) : over ? c.brighter (0.1f) : c);
    g.fillRoundedRectangle (b.getLocalBounds().toFloat(), 2.0f);
}

void KizamiLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool big = b.getProperties()["big"];
    g.setFont (big && b.getProperties()["small"] ? font (15.0f, true) : big ? font (20.0f, true) : fontFor (b.getButtonText(), 15.0f));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                  .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.35f));
    auto area = b.getLocalBounds().reduced (4, 0);
    if (b.getProperties()["dot"])                  // 録音の赤い丸。録音中はボタンが赤いので白にする
    {
        const auto dot = area.removeFromLeft (16).toFloat().withSizeKeepingCentre (9.0f, 9.0f).translated (1.0f, 0.0f);
        g.saveState();
        g.setColour (b.getToggleState() ? juce::Colours::white : juce::Colour (0xffe0503c));
        g.fillEllipse (dot);
        g.restoreState();
    }
    g.drawText (b.getButtonText(), area, juce::Justification::centred, true);
    if (b.getProperties()["menu"])
    {
        const float w = (float) b.getWidth(), h = (float) b.getHeight();
        juce::Path p;
        p.addTriangle (w - 15, h * 0.5f - 2, w - 7, h * 0.5f - 2, w - 11, h * 0.5f + 3);
        g.setColour (cDim);
        g.fillPath (p);
    }
}

juce::Rectangle<int> KizamiLook::getTooltipBounds (const juce::String& t, juce::Point<int> p, juce::Rectangle<int> area)
{
    const int w = juce::roundToInt (font (14.0f).getStringWidthFloat (t)) + 18, h = 24;
    return juce::Rectangle<int> (p.x > area.getCentreX() ? p.x - w - 8 : p.x + 14,
                                 p.y > area.getCentreY() ? p.y - h - 6 : p.y + 18, w, h).constrainedWithin (area);
}

void KizamiLook::drawTooltip (juce::Graphics& g, const juce::String& t, int w, int h)
{
    g.fillAll (cControl);
    g.setColour (cLineHi);
    g.drawRect (0, 0, w, h);
    g.setColour (cText);
    g.setFont (font (14.0f));
    g.drawText (t, 0, 0, w, h, juce::Justification::centred);
}

void KizamiLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                   juce::Slider::SliderStyle, juce::Slider& s)
{
    const float cy = (float) y + (float) h * 0.5f;
    const float zero = (float) x + (float) s.valueToProportionOfLength (0.0) * (float) w;
    g.setColour (cDisplay);
    g.fillRect ((float) x, cy - 1.5f, (float) w, 3.0f);
    g.setColour (cAccent);
    g.fillRect (juce::jmin (zero, pos), cy - 1.5f, std::abs (pos - zero), 3.0f);
    g.setColour (cText);
    g.fillRect (pos - 2.0f, cy - 7.0f, 4.0f, 14.0f);
}

void KizamiLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const auto c = juce::Rectangle<int> (x, y, w, h).toFloat().getCentre();
    const float rad = (float) juce::jmin (w, h) * 0.5f - 3.0f;
    const float ang = a0 + pos * (a1 - a0);
    const float zero = a0 + (float) s.valueToProportionOfLength (s.getDoubleClickReturnValue()) * (a1 - a0);   // 効きなしの位置から描く

    juce::Path back, val;
    back.addCentredArc (c.x, c.y, rad, rad, 0, a0, a1, true);
    g.setColour (cDisplay);
    g.strokePath (back, juce::PathStrokeType (3.0f));
    if (std::abs (ang - zero) > 0.01f)
    {
        val.addCentredArc (c.x, c.y, rad, rad, 0, juce::jmin (zero, ang), juce::jmax (zero, ang), true);
        g.setColour (cAccent);
        g.strokePath (val, juce::PathStrokeType (3.0f));
    }

    const float in = rad - 5.0f;
    const auto disc = juce::Rectangle<float> (in * 2, in * 2).withCentre (c);
    const float lift = s.isMouseOverOrDragging() ? 0.08f : 0.0f;
    g.setGradientFill ({ juce::Colour (0xff484d55).brighter (lift), c.x, disc.getY(),
                         juce::Colour (0xff2b2e33).brighter (lift), c.x, disc.getBottom(), false });
    g.fillEllipse (disc);
    g.setColour (juce::Colour (0xff14161a));
    g.drawEllipse (disc, 1.0f);
    g.setColour (cText);
    g.drawLine ({ c.getPointOnCircumference (in * 0.5f, ang), c.getPointOnCircumference (in - 3.0f, ang) }, 2.0f);
}

//==============================================================================
// 動いた所だけを描き直すための道具
static juce::Rectangle<int> around (juce::Rectangle<float> r, int margin = 1) { return r.getSmallestIntegerContainer().expanded (margin); }
static juce::Rectangle<int> headAt (juce::Rectangle<float> all, float position) { return position < 0 ? juce::Rectangle<int>() : around (all.withWidth (12).withX (all.getX() + all.getWidth() * position - 6)); }
static float scaleOf (juce::Graphics& g) { return g.getInternalContext().getPhysicalPixelScaleFactor(); }
template <typename Points> static juce::uint64 digest (const Points& points, int n, juce::uint64 key)
{
    for (int i = 0; i < n; ++i) key = (key ^ points[(size_t) i].load (std::memory_order_relaxed)) * 1099511628211ull;
    return key;
}
static juce::Path outline (const juce::Path& p, float width, float scale) { juce::Path o; juce::PathStrokeType (width).createStrokedPath (o, p, {}, scale); return o; }

//==============================================================================
Overview::Overview (KizamiProcessor& p) : proc (p), thumb (1024, p.formats, cache)
{
    thumb.addChangeListener (this);
}
Overview::~Overview() { thumb.removeChangeListener (this); }

void Overview::refresh()
{
    const auto v = proc.getView();
    if (v.file != shown)
    {
        shown = v.file;
        thumb.clear();
        if (shown.existsAsFile()) thumb.setSource (new juce::FileInputSource (shown));
        viewStart = 0;
        viewLen = juce::jmax (0.5, thumb.getTotalLength());
    }
    if (mode == none) { selA = v.start; selLen = v.length; }
    repaint();
}

void Overview::zoom (double factor, double centre)
{
    const double total = thumb.getTotalLength();
    if (total <= 0) return;
    const double ratio = (centre - viewStart) / viewLen;
    viewLen = juce::jlimit (juce::jmin (total, 2.0), total, viewLen * factor);
    viewStart = juce::jlimit (0.0, total - viewLen, centre - ratio * viewLen);
    repaint();
}

void Overview::scroll (double seconds)
{
    viewStart = juce::jlimit (0.0, juce::jmax (0.0, thumb.getTotalLength() - viewLen), viewStart + seconds);
    repaint();
}

void Overview::zoomButton (double factor)
{
    const double c = selA + selLen * 0.5;          // 選択範囲を中央へ
    viewStart = c - viewLen * 0.5;
    zoom (factor, c);
}

void Overview::paint (juce::Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight();
    g.fillAll (cDisplay);
    const double total = thumb.getTotalLength();
    if (total <= 0)
    {
        g.setColour (cDim);
        g.setFont (font (16.0f));
        g.drawText (proc.getView().clip != nullptr ? "Original file not found. Playing the saved range."
                                                   : "Drop a track here (WAV, AIFF, FLAC, MP3, OGG)",
                    getLocalBounds(), juce::Justification::centred);
        return;
    }
    const auto area = getLocalBounds().reduced (0, 5);
    const float z = 0.95f / juce::jlimit (0.05f, 1.0f, thumb.getApproximatePeak());
    const float a = (float) toX (selA), b = juce::jmax (a + 2.0f, (float) toX (selA + selLen));
    auto wave = [&] { for (int ch = 0; ch < thumb.getNumChannels(); ++ch) thumb.drawChannel (g, area, viewStart, viewStart + viewLen, ch, z); };

    g.setColour (juce::Colour (0xff4b5159));       // 選んでいない部分は沈める
    wave();
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (juce::Rectangle<float> (a, 0, b - a, h).getSmallestIntegerContainer());
        g.setColour (juce::Colour (0xff1d2024));
        g.fillAll();
        g.setColour (cWave);
        wave();
    }
    g.setColour (cAccent);
    g.fillRect (a - 0.5f, 0.0f, 1.0f, h);
    g.fillRect (b - 0.5f, 0.0f, 1.0f, h);
    if (viewLen < total * 0.999)                   // 拡大中は、どこを見ているかを下端に出す
    {
        g.setColour (cLineHi);
        g.fillRect ((float) (viewStart / total) * w, h - 2.0f, juce::jmax (8.0f, (float) (viewLen / total) * w), 2.0f);
    }
}

Overview::Mode Overview::hit (int x) const
{
    const double a = toX (selA), b = toX (selA + selLen);
    if (std::abs (x - a) < 6 && x < (a + b) * 0.5) return left;
    if (std::abs (x - b) < 6) return right;
    if (x > a && x < b && b - a > 24) return move;
    return create;
}

void Overview::mouseMove (const juce::MouseEvent& e)
{
    const auto m = hit (e.x);
    setMouseCursor (m == left || m == right ? juce::MouseCursor::LeftRightResizeCursor
                  : m == move ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::IBeamCursor);
}

void Overview::mouseDown (const juce::MouseEvent& e)
{
    if (thumb.getTotalLength() <= 0) return;
    mode = hit (e.x);
    dragA = selA; dragLen = selLen;
}

void Overview::mouseDrag (const juce::MouseEvent& e)
{
    if (mode == none || ! e.mouseWasDraggedSinceMouseDown()) return;
    const double total = thumb.getTotalLength();
    const double t = juce::jlimit (0.0, total, toTime (e.x));
    const double lo = juce::jmin (total, KizamiProcessor::minLength), hi = juce::jmin (total, KizamiProcessor::maxLength);
    if (mode == move)
        selA = juce::jlimit (0.0, juce::jmax (0.0, total - selLen), dragA + e.getDistanceFromDragStartX() * viewLen / getWidth());
    else
    {
        const double anchor = mode == left ? dragA + dragLen : mode == right ? dragA : toTime (e.getMouseDownX());
        selLen = juce::jlimit (lo, hi, std::abs (t - anchor));
        selA = juce::jlimit (0.0, juce::jmax (0.0, total - selLen), t < anchor ? anchor - selLen : anchor);
    }
    repaint();
}

void Overview::mouseUp (const juce::MouseEvent& e)
{
    if (mode == none) return;
    const bool dragged = e.mouseWasDraggedSinceMouseDown();
    if (! dragged && mode == create)               // クリックだけなら同じ長さでそこへ移動
        selA = juce::jlimit (0.0, juce::jmax (0.0, thumb.getTotalLength() - selLen), toTime (e.x));
    if (dragged || mode == create)
        proc.setSelection (selA, selLen);
    mode = none;
    repaint();
}

void Overview::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    // Shift+ホイール (または横スクロール) で左右へ、ホイールだけなら拡大・縮小
    const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        scroll (-d * viewLen * 0.5);
    else
        zoom (std::pow (0.3, (double) w.deltaY), toTime (e.x));
}

//==============================================================================
void SliceView::refresh()
{
    view = proc.getView();
    if (view.clip.get() != peaksFor || peaksWidth != getWidth())
    {
        peaksFor = view.clip.get();
        peaksWidth = getWidth();
        peaks.assign ((size_t) juce::jmax (1, peaksWidth), 0.0f);
        if (view.clip != nullptr)
        {
            const auto& a = view.clip->audio;
            const float norm = 1.0f / juce::jmax (0.001f, a.getMagnitude (0, a.getNumSamples()));
            for (int x = 0; x < peaksWidth; ++x)
            {
                const int s = (int) ((juce::int64) x * a.getNumSamples() / peaksWidth);
                const int e = (int) ((juce::int64) (x + 1) * a.getNumSamples() / peaksWidth);
                if (e > s) peaks[(size_t) x] = a.getMagnitude (s, e - s) * norm;
            }
        }
    }
    repaint();
}

void SliceView::tick()
{
    const auto& s = proc.engine.samplers[(size_t) proc.source()];
    const int p = s.shown;
    const float q = s.shownPos;
    if (p == playing && (p < 0 || q == pos)) return;
    const float w = (float) getWidth();
    auto line = [&] (float at) { repaint ((int) (at * w) - 1, 0, 4, getHeight()); };
    auto slice = [&] (int i) { if (juce::isPositiveAndBelow (i, view.numSlices)) { const int a = (int) (view.bounds[(size_t) i] * w); repaint (a - 1, 0, (int) (view.bounds[(size_t) i + 1] * w) - a + 3, getHeight()); } };
    if (playing >= 0) line (pos);
    if (p >= 0) line (q);
    if (p != playing) { slice (playing); slice (p); }
    playing = p;
    pos = q;
}

int SliceView::boundAt (int x) const
{
    for (int i = 1; i < view.numSlices; ++i)
        if (std::abs (x - view.bounds[(size_t) i] * getWidth()) < 6) return i;
    return -1;
}

void SliceView::paint (juce::Graphics& g)
{
    const float h = (float) getHeight(), w = (float) getWidth(), top = 20.0f;
    g.fillAll (cDisplay);
    if (view.clip == nullptr) return;
    const float mid = top + (h - top) * 0.5f;
    g.setColour (cLine);
    g.fillRect (0.0f, mid, w, 1.0f);

    for (int i = 0; i < view.numSlices; ++i)
    {
        const float a = (float) view.bounds[(size_t) i] * w, b = (float) view.bounds[(size_t) i + 1] * w;
        const auto c = sliceColour (i, view.numSlices);
        const bool on = i == playing;
        if (on) { g.setColour (c.withAlpha (0.13f)); g.fillRect (a, 0.0f, b - a, h); }
        const bool gone = view.removed[(size_t) i];
        g.setColour (gone ? cLine : on ? c.brighter (0.2f) : cWave.withAlpha (0.8f));
        const auto clip = g.getClipBounds();
        for (int x = juce::jmax ((int) a, clip.getX()); x < (int) b && x < (int) peaks.size() && x < clip.getRight(); ++x)
        {
            const float v = juce::jmax (1.0f, peaks[(size_t) x] * (h - top - 8.0f));
            g.fillRect ((float) x, mid - v * 0.5f, 1.0f, v);
        }
        g.setColour (gone ? cLineHi : c);
        g.fillRect (a + (i > 0 ? 1.0f : 0.0f), 0.0f, b - a - 1.0f, 3.0f);
        g.setFont (font (13.0f));
        g.drawText (juce::String (i + 1), juce::Rectangle<float> (a + 5.0f, 4.0f, 26.0f, 15.0f), juce::Justification::centredLeft);
        if (i > 0) { g.setColour (cDim); g.fillRect (a - 0.5f, 0.0f, 1.0f, h); }
    }
    if (playing >= 0) { g.setColour (cText); g.fillRect (pos * w, 3.0f, 1.0f, h - 3.0f); }
}

void SliceView::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (boundAt (e.x) > 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::PointingHandCursor);
}

void SliceView::mouseDown (const juce::MouseEvent& e)
{
    dragging = boundAt (e.x);
    fresh = true;
    if (dragging > 0 || view.clip == nullptr) return;
    for (int i = 0; i < view.numSlices; ++i)
        if (e.x < view.bounds[(size_t) i + 1] * getWidth()) { proc.engine.samplers[(size_t) proc.source()].audition = i; break; }
}

void SliceView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging > 0)
    {
        if (fresh) proc.pushUndo();                // 動かし始めたときに1回だけ覚える
        fresh = false;
        proc.setBound (dragging, (double) e.x / getWidth());
        refresh();
    }
}

//==============================================================================
void BarTabs::tick()
{
    const int s = proc.getStep (proc.layer);
    const int p = s < 0 ? -1 : s / juce::jmax (1, proc.getStepsPerBar (proc.layer));
    if (p != playing) { playing = p; repaint(); }
}

void BarTabs::paint (juce::Graphics& g)
{
    const int n = proc.getBars (proc.layer);
    if (n < 2) return;
    for (int i = 0; i < n; ++i)
    {
        const auto r = juce::Rectangle<int> (getWidth() - (n - i) * tabW, 0, tabW - 2, getHeight()).toFloat();
        g.setColour (i == selected ? cLineHi : cControl);
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (i == selected ? cText : cDim);
        g.setFont (font (15.0f));
        g.drawText (juce::String (i + 1), r, juce::Justification::centred);
        if (i == playing) { g.setColour (cAccent); g.fillRect (r.withTop (r.getBottom() - 2.0f)); }
    }
}

void BarTabs::mouseDown (const juce::MouseEvent& e)
{
    const int n = proc.getBars (proc.layer), first = getWidth() - n * tabW;
    if (n < 2 || e.x < first) return;
    selected = juce::jlimit (0, n - 1, (e.x - first) / tabW);
    if (onChange) onChange();
}

//==============================================================================
juce::Rectangle<float> StepGrid::cell (int st, int line) const
{
    const float cw = (float) (gridRight() - padW) / (float) perBar, ch = (float) getHeight() / (float) juce::jmax (1, shownRows());
    return { (float) padW + (float) st * cw, (float) (line - top) * ch, cw, ch };
}

bool StepGrid::locate (juce::Point<int> p, int& st, int& row) const
{
    if (rows.empty()) return false;
    row = rows[(size_t) juce::jlimit (0, (int) rows.size() - 1, top + juce::jlimit (0, shownRows() - 1, p.y * shownRows() / juce::jmax (1, getHeight())))].value;
    st = (int) std::floor ((float) (p.x - padW) * (float) perBar / (float) (gridRight() - padW));
    return p.x >= padW && st < perBar;
}

void StepGrid::scrollTo (int t)
{
    t = juce::jlimit (0, (int) rows.size() - shownRows(), t);
    if (t != top) { top = t; repaint(); }
}

void StepGrid::refresh()
{
    const int was = layer;
    const int below = was == bassLayer && proc.layer == bassLayer && ! rows.empty() ? (int) rows.size() - top : 0;
    layer = proc.layer == drumLayer ? (int) sampleLayer : proc.layer.load();
    rows.clear();
    if (layer == bassLayer)
    {
        const auto b = proc.getBass();
        for (int n : proc.bassRows (true))
            rows.insert (rows.begin(), { n, KizamiProcessor::noteName (n, b.root), noteColour (n), false, n % 12 == b.root || n % 12 == (b.root + 9) % 12 });    // 長調と短調、両方の主音
    }
    else
    {
        const auto v = proc.getView (layer == sample2Layer ? 1 : 0);
        for (int i = 0; i < v.numSlices; ++i) rows.push_back ({ i, juce::String (i + 1), sliceColour (i, v.numSlices), v.removed[(size_t) i], false });
    }
    // 行が増えても、下から数えた位置を保つ。はじめは一番低い音から見せる
    top = juce::jlimit (0, (int) rows.size() - shownRows(), below > 0 ? (int) rows.size() - below : (int) rows.size());
    perBar = proc.engine.lane (layer).perBar;
    repaint();
}

void StepGrid::tick()
{
    const auto& ln = proc.engine.lane (layer);
    const int s = ln.shownStep - bar * perBar, p = ln.shown, b = proc.beatsPerBar;
    const int now = juce::isPositiveAndBelow (s, perBar) ? s : -1;
    if (b != beats) { beats = b; repaint(); }
    auto column = [this] (int st) { if (st >= 0) repaint (around (cell (st, top).withHeight ((float) getHeight()), 4)); };
    if (now != step) { column (step); column (now); step = now; }
    if (p != playing) { playing = p; repaint (0, 0, padW, getHeight()); }
}

void StepGrid::paint (juce::Graphics& g)
{
    const float w = (float) gridRight(), h = (float) getHeight();
    const int group = perBar % beats == 0 ? perBar / beats : perBar % 4 == 0 ? perBar / 4 : juce::jmax (1, perBar / 2);   // 拍の区切り
    const bool muted = proc.params.getRawParameterValue (juce::String (KizamiProcessor::prefix[layer]) + "mute")->load() > 0.5f;
    g.fillAll (cDisplay);
    if (scrolls())
    {
        const float full = (float) rows.size(), y = (float) top / full * h, len = (float) shownRows() / full * h;
        g.setColour (cChrome);
        g.fillRect (w, 0.0f, 12.0f, h);
        g.setColour (scrolling ? cDim : cLineHi);
        g.fillRoundedRectangle (w + 3.0f, y + 2.0f, 6.0f, len - 4.0f, 3.0f);
    }
    g.reduceClipRegion (0, 0, gridRight(), getHeight());

    for (int st = 0; st < perBar; st += group * 2) // 1拍おきに少し明るく
    {
        g.setColour (juce::Colour (0xff15181b));
        g.fillRect (cell (st, top).withHeight (h).withWidth (cell (0, 0).getWidth() * (float) group));
    }
    if (step >= 0) { g.setColour (cText.withAlpha (0.07f)); g.fillRect (cell (step, top).withHeight (h)); }

    for (int k = 0; k <= shownRows(); ++k) { g.setColour (cLine.withAlpha (0.75f)); g.fillRect (0.0f, cell (0, top + k).getY(), w, 1.0f); }
    for (int st = 0; st < perBar; ++st)
    {
        g.setColour (st % group == 0 ? cLineHi : cLine);
        g.fillRect (cell (st, 0).getX(), 0.0f, 1.0f, h);
    }

    for (int k = top; k < top + shownRows(); ++k)
    {
        const auto& r = rows[(size_t) k];
        const auto area = cell (0, k);
        auto pad = juce::Rectangle<float> (0, area.getY() + 1.0f, (float) padW, area.getHeight() - 1.0f);
        g.setColour (r.value == playing ? r.colour.withAlpha (0.45f) : r.strong ? cControl : cChrome.darker (0.15f));   // キーの主音の行は少し明るく
        g.fillRect (pad);
        g.setColour (r.colour);
        g.fillRect (pad.withWidth (3.0f));
    }
    for (int k = top; k < top + shownRows(); ++k)
    {
        const auto& r = rows[(size_t) k];
        const float rh = cell (0, k).getHeight();
        if (rh < 12.0f && k % 2 != 0) continue;    // 行が細いときは1つおきに番号を出す
        g.setColour (r.off ? cLineHi : r.value == playing || r.strong ? cText : cDim);
        g.setFont (font (rh >= 16.0f ? 14.0f : 12.0f));
        g.drawText (r.label, juce::Rectangle<float> (34.0f, 14.0f).withCentre ({ 27.0f, juce::jmax (7.0f, cell (0, k).getCentreY()) }),
                    juce::Justification::centredLeft);
    }

    const auto& steps = proc.engine.lane (layer).steps;
    for (int st = 0; st < perBar; ++st)
    {
        int at = bar * perBar + st;
        const bool tail = steps[(size_t) at] == held;
        while (at > 0 && steps[(size_t) at] == held) --at;    // つながった音の先頭を探す
        const int value = steps[(size_t) at];
        const auto it = std::find_if (rows.begin(), rows.end(), [value] (const Row& r) { return r.value == value; });
        if (value < 0 || it == rows.end()) continue;
        const auto r = cell (st, (int) (it - rows.begin())).withTrimmedLeft (1.0f).withTrimmedTop (1.0f);
        const auto c = tail ? it->colour.darker (0.25f) : it->colour;
        g.setColour (muted || it->off ? c.withMultipliedSaturation (0.3f).withAlpha (0.35f) : st == step ? c.brighter (0.55f) : c);
        auto box = r.reduced (juce::jmin (1.0f, r.getHeight() * 0.1f));
        g.fillRect (tail ? box.withLeft (box.getX() - 3.0f) : box);
    }
}

void StepGrid::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& d)
{
    if (! scrolls()) return;
    wheel += d.deltaY * 8.0f;
    const int lines = (int) wheel;
    wheel -= (float) lines;
    if (lines != 0) scrollTo (top - lines);
}

void StepGrid::mouseDown (const juce::MouseEvent& e)
{
    int st, sl;
    scrolling = scrolls() && e.x >= gridRight();
    if (scrolling) { mouseDrag (e); return; }
    if (e.mods.isPopupMenu())
    {
        if (! locate (e.getPosition(), st, sl) && onMenu && layer != bassLayer) onMenu (sl);
        return;
    }
    if (rows.empty()) return;
    auto& audition = proc.engine.lane (layer).audition;
    if (! locate (e.getPosition(), st, sl)) { audition = sl; erasing = false; return; }
    using P = KizamiProcessor;
    proc.pushUndo();
    st += bar * perBar;
    before = proc.getPattern();
    downStep = st; downRow = sl;
    linking = proc.linkMode || e.mods.isShiftDown();
    auto p = before;
    erasing = ! linking && P::cellAt (p, layer, sl, st) != P::Cell::empty;
    if (linking)      P::link (p, layer, sl, st);
    else if (erasing) P::erase (p, layer, sl, st);
    else              P::place (p, layer, sl, st);
    proc.applyPattern (p);
    if (! erasing && ! proc.preview && ! proc.hostPlaying) audition = sl;
    repaint();
}

void StepGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (scrolling)
    {
        scrollTo (juce::roundToInt ((float) e.y / (float) juce::jmax (1, getHeight()) * (float) rows.size() - (float) shownRows() * 0.5f));
        return;
    }
    if (e.mods.isPopupMenu()) return;
    using P = KizamiProcessor;
    int st, sl;
    if (e.getMouseDownX() < padW || ! locate (e.getPosition(), st, sl)) return;
    st += bar * perBar;
    if (linking)                                   // 押したマスから今のマスまでを1つの音にする
    {
        if (st == downStep && ! e.mouseWasDraggedSinceMouseDown()) return;
        auto p = before;
        if (st == downStep) P::link (p, layer, downRow, st); else P::drawLong (p, layer, downRow, downStep, st);
        proc.applyPattern (p);
    }
    else
    {
        auto p = proc.getPattern();
        if (erasing) P::erase (p, layer, sl, st);
        else if (P::cellAt (p, layer, sl, st) != P::Cell::start) P::place (p, layer, sl, st);
        proc.applyPattern (p);
    }
    repaint();
}

//==============================================================================
void BassView::refresh()
{
    const int s = proc.getBass().sound;
    if (s == sound && waveNote == note && ! wave.empty()) return;
    sound = s;
    waveNote = note;
    build();
    repaint();
}

// 0.5秒ぶんを実際に鳴らして、横1画素ごとの幅にまとめる
void BassView::build()
{
    constexpr int length = 12000;
    wide = juce::jmax (1, getWidth());
    BassVoice v;
    v.start (sound, bassLowest + note, 24000.0);
    wave.assign ((size_t) wide * 2, 0.0f);
    float last = 0;
    for (int i = 0, x = -1; i < length; ++i)
    {
        const float s = (float) v.tick (1.0);
        const int to = (int) ((juce::int64) i * wide / length);
        auto &lo = wave[(size_t) to * 2], &hi = wave[(size_t) to * 2 + 1];
        if (to != x) { x = to; lo = juce::jmin (last, s); hi = juce::jmax (last, s); }      // 前の列とつなげる
        lo = juce::jmin (lo, s);
        hi = juce::jmax (hi, s);
        last = s;
    }
    lineScale = 0;
}

void BassView::tick()
{
    const int now = proc.engine.bass.shown;
    if (now == lit) return;
    lit = now;
    if (now >= 0 && now != note) { note = now; refresh(); }
    repaint();
}

void BassView::paint (juce::Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight(), mid = h * 0.5f;
    g.fillAll (cDisplay);
    g.setColour (cLine);
    g.fillRect (0.0f, mid, w, 1.0f);
    if (wide != getWidth()) { build(); }
    if (const float scale = scaleOf (g); scale != lineScale)      // 列ごとの幅を、上の縁と下の縁にして塗る
    {
        lineScale = scale;
        line.clear();
        auto y = [&] (float v) { return mid - juce::jlimit (-1.0f, 1.0f, v * 1.35f) * (h * 0.5f - 6.0f); };
        for (int x = 0; x < wide; ++x) { const float at = y (wave[(size_t) x * 2 + 1]) - 0.65f; if (x == 0) line.startNewSubPath (0.0f, at); else line.lineTo ((float) x + 0.5f, at); }
        for (int x = wide; --x >= 0;) line.lineTo ((float) x + 0.5f, y (wave[(size_t) x * 2]) + 0.65f);
        line.closeSubPath();
    }
    g.setColour (lit >= 0 ? noteColour (note).brighter (0.2f) : noteColour (note).withMultipliedAlpha (0.8f));
    g.fillPath (line);
    g.setColour (cDim);
    g.setFont (font (13.0f));
    g.drawText (KizamiProcessor::noteName (note, proc.getBass().root), getWidth() - 70, 4, 62, 16, juce::Justification::centredRight);
}

void BassView::mouseDown (const juce::MouseEvent&) { proc.engine.bass.audition = note; }

//==============================================================================
juce::Rectangle<float> DrumGrid::cell (int st, int t) const
{
    const float cw = (float) (getWidth() - padW) / (float) perBar, ch = (float) getHeight() / (float) numDrums;
    return { (float) padW + (float) st * cw, (float) t * ch, cw, ch };
}

bool DrumGrid::locate (juce::Point<int> p, int& st, int& t) const
{
    t = trackAt (p.y);
    st = (int) std::floor ((float) (p.x - padW) * (float) perBar / (float) (getWidth() - padW));
    return p.x >= padW && st < perBar;
}

void DrumGrid::refresh()
{
    view = proc.getView();
    perBar = proc.engine.drumStepsPerBar;
    repaint();
}

void DrumGrid::tick()
{
    const int s = proc.engine.shownDrumStep - bar * perBar, p = proc.engine.shownDrums, b = proc.beatsPerBar;
    const int now = juce::isPositiveAndBelow (s, perBar) ? s : -1;
    if (b != beats) { beats = b; repaint(); }
    auto column = [this] (int st) { if (st >= 0) repaint (around (cell (st, 0).withHeight ((float) getHeight()), 4)); };
    if (now != step) { column (step); column (now); step = now; }
    for (int t = 0; t < numDrums; ++t) if (((p ^ playing) >> t) & 1) repaint (around (cell (0, t).withX (0).withWidth ((float) padW)));
    playing = p;
}

void DrumGrid::paint (juce::Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight();
    const int group = perBar % beats == 0 ? perBar / beats : perBar % 4 == 0 ? perBar / 4 : juce::jmax (1, perBar / 2);
    const bool muted = proc.params.getRawParameterValue ("d_mute")->load() > 0.5f;
    g.fillAll (cDisplay);
    for (int st = 0; st < perBar; st += group * 2)
    {
        g.setColour (juce::Colour (0xff15181b));
        g.fillRect (cell (st, 0).withHeight (h).withWidth (cell (0, 0).getWidth() * (float) group));
    }
    if (step >= 0) { g.setColour (cText.withAlpha (0.07f)); g.fillRect (cell (step, 0).withHeight (h)); }
    for (int t = 0; t <= numDrums; ++t) { g.setColour (cLine.withAlpha (0.75f)); g.fillRect (0.0f, cell (0, t).getY(), w, 1.0f); }
    for (int st = 0; st < perBar; ++st) { g.setColour (st % group == 0 ? cLineHi : cLine); g.fillRect (cell (st, 0).getX(), 0.0f, 1.0f, h); }

    for (int t = 0; t < numDrums; ++t)
    {
        const auto c = sliceColour (t, numDrums);
        const auto row = cell (0, t);
        const auto pad = juce::Rectangle<float> (0, row.getY() + 1.0f, (float) padW, row.getHeight() - 1.0f);
        const bool on = (playing >> t) & 1;
        g.setColour (on ? c.withAlpha (0.45f) : t == selected ? cLineHi : cChrome.darker (0.15f));
        g.fillRect (pad);
        g.setColour (c);
        g.fillRect (pad.withWidth (3.0f));
        g.setColour (on || t == selected ? cText : cDim);
        const auto& name = view.drums[(size_t) t].name;
        g.setFont (fontFor (name, 14.0f));
        g.drawText (name, pad.withTrimmedLeft (11.0f).withTrimmedRight (4.0f), juce::Justification::centredLeft, true);
        for (int st = 0; st < perBar; ++st)
        {
            const int v = proc.engine.drumSteps[(size_t) t][(size_t) (bar * perBar + st)];
            if (v == 0) continue;
            const auto cc = v == 2 ? c.darker (0.25f) : c;
            g.setColour (muted || view.drums[(size_t) t].clip == nullptr ? cc.withMultipliedSaturation (0.3f).withAlpha (0.35f) : st == step ? cc.brighter (0.55f) : cc);
            const auto box = cell (st, t).withTrimmedLeft (1.0f).withTrimmedTop (1.0f).reduced (1.0f);
            g.fillRect (v == 2 ? box.withLeft (box.getX() - 3.0f) : box);
        }
    }
}

void DrumGrid::mouseDown (const juce::MouseEvent& e)
{
    int st, t;
    const bool inGrid = locate (e.getPosition(), st, t);
    selected = t;
    if (e.mods.isPopupMenu())
    {
        if (! inGrid && onMenu) onMenu (t);
        return;
    }
    if (inGrid)
    {
        using P = KizamiProcessor;
        proc.pushUndo();
        st += bar * perBar;
        before = proc.getPattern();
        downStep = st;
        linking = proc.linkMode || e.mods.isShiftDown();
        auto p = before;
        erasing = ! linking && P::cellAt (p, 1, t, st) != P::Cell::empty;
        if (linking)      P::link (p, 1, t, st);
        else if (erasing) P::erase (p, 1, t, st);
        else              P::place (p, 1, t, st);
        proc.applyPattern (p);
    }
    if (! inGrid || (! erasing && ! proc.preview && ! proc.hostPlaying)) proc.engine.auditionDrum = t;
    if (onSelect) onSelect();
    repaint();
}

void DrumGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    int st, t;                                     // なぞって打ち込む。行は押し始めた音のまま
    if (e.getMouseDownX() < padW || ! locate (e.getPosition(), st, t)) return;
    using P = KizamiProcessor;
    st += bar * perBar;
    auto p = linking ? before : proc.getPattern();
    if (linking && st == downStep) P::link (p, 1, selected, st);
    else if (linking) P::drawLong (p, 1, selected, downStep, st);
    else if (erasing) P::erase (p, 1, selected, st);
    else if (P::cellAt (p, 1, selected, st) != P::Cell::start) P::place (p, 1, selected, st);
    proc.applyPattern (p);
    repaint();
}

//==============================================================================
juce::Rectangle<int> PadGrid::area (int i) const
{
    const int rowsN = (count + columns - 1) / juce::jmax (1, columns), gap = 6, m = 10;
    const float w = (float) (getWidth() - 2 * m + gap) / (float) columns, h = (float) (getHeight() - 8 + gap) / (float) juce::jmax (1, rowsN);
    const int c = i % columns, r = layer == bassLayer ? rowsN - 1 - i / columns : i / columns;    // ベースは低い音を下に
    return juce::Rectangle<float> ((float) m + (float) c * w, 2.0f + (float) r * h, w - (float) gap, h - (float) gap).toNearestInt();
}

void PadGrid::refresh()
{
    if (layer != proc.layer || (layer == bassLayer && notes != proc.bassRows (false))) releaseAll();
    view = proc.getView();
    layer = proc.layer;
    notes = proc.bassRows (false);
    count = layer == drumLayer ? (int) numDrums : layer == bassLayer ? (int) notes.size() : view.clip != nullptr ? view.numSlices : 0;
    columns = layer == bassLayer ? count / 2 : count <= 4 ? 2 : count <= 6 ? 3 : count <= 8 ? 4 : count <= 10 ? 5 : count <= 16 ? 4 : count <= 24 ? 6 : 8;
    waves = {};
    repaint();
}

void PadGrid::tick()
{
    if (! isVisible()) return;
    const int now = layer == drumLayer ? proc.engine.shownDrums.load() : proc.engine.lane (layer).shown.load();
    if (now == lit) return;
    for (int i = 0; i < count; ++i)
    {
        auto on = [&] (int value) { return layer == drumLayer ? ((value >> i) & 1) != 0 : value == valueOf (i); };
        if (on (now) != on (lit)) repaint (area (i));
    }
    lit = now;
}

void PadGrid::paint (juce::Graphics& g)
{
    g.fillAll (cChrome);
    if (count == 0)
    {
        g.setColour (cDim);
        g.setFont (font (16.0f));
        g.drawText ("Open a recording, or switch to Drums.", getLocalBounds(), juce::Justification::centred);
        return;
    }
    if (! waves.isValid() && layer != bassLayer)   // 音の形は変わったときだけ描き直す
    {
        waves = juce::Image (juce::Image::ARGB, juce::jmax (1, getWidth()), juce::jmax (1, getHeight()), true);
        juce::Graphics w (waves);
        for (int i = 0; i < count; ++i)
        {
            const auto* clip = layer == 1 ? view.drums[(size_t) i].clip.get() : view.clip.get();
            if (clip == nullptr || (layer != drumLayer && view.removed[(size_t) i])) continue;
            const auto r = area (i).withTrimmedLeft (4);
            const int len = clip->audio.getNumSamples();
            const int a = layer == 1 ? 0 : (int) (view.bounds[(size_t) i] * len), b = layer == 1 ? len : (int) (view.bounds[(size_t) i + 1] * len);
            if (b - a < 2) continue;
            const float top = juce::jmax (0.001f, clip->audio.getMagnitude (a, b - a));
            w.setColour (sliceColour (i, count).withAlpha (0.5f));
            for (int x = 0; x < r.getWidth(); ++x)
            {
                const int s0 = a + (int) ((juce::int64) x * (b - a) / r.getWidth()), s1 = juce::jmin (b, juce::jmax (s0 + 1, a + (int) ((juce::int64) (x + 1) * (b - a) / r.getWidth())));
                const float v = juce::jmax (1.0f, clip->audio.getMagnitude (s0, s1 - s0) / top * (float) r.getHeight() * 0.6f);
                w.fillRect ((float) (r.getX() + x), (float) r.getY() + (float) r.getHeight() * 0.58f - v * 0.5f, 1.0f, v);
            }
        }
    }
    for (int i = 0; i < count; ++i)
    {
        const auto r = area (i);
        const auto c = layer == bassLayer ? noteColour (notes[(size_t) i]) : sliceColour (i, count);
        const bool hit = std::any_of (down.begin(), down.end(), [i] (auto& d) { return d.second == i; });
        const bool now = layer == 1 ? ((lit >> i) & 1) != 0 : lit == valueOf (i);
        g.setColour (juce::Colour (0xff17191d).interpolatedWith (c, hit ? 0.7f : now ? 0.26f : 0.0f));
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
    }
    if (layer != bassLayer) g.drawImageAt (waves, 0, 0);
    for (int i = 0; i < count; ++i)
    {
        const auto r = area (i);
        g.setColour (cLine);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 4.0f, 1.0f);
        const bool empty = layer == drumLayer ? view.drums[(size_t) i].clip == nullptr : layer != bassLayer && view.removed[(size_t) i];
        g.setColour (empty ? cLineHi : layer == bassLayer ? noteColour (notes[(size_t) i]) : sliceColour (i, count));
        g.fillRect (r.withWidth (4));
        g.setColour (empty ? cDim : cText);
        const auto name = layer == drumLayer ? view.drums[(size_t) i].name : layer == bassLayer ? KizamiProcessor::noteName (notes[(size_t) i], proc.getBass().root) : juce::String (i + 1) + (empty ? "  Removed" : "");
        g.setFont (fontFor (name, 16.0f));
        g.drawText (name, r.withTrimmedLeft (11).withTrimmedRight (4).withHeight (juce::jmin (24, r.getHeight())), juce::Justification::centredLeft, true);
    }
}

void PadGrid::press (int source, int i)
{
    release (source);
    down[source] = i;
    proc.engine.pad (layer, valueOf (i), true);
    repaint();
}

void PadGrid::release (int source)
{
    const auto it = down.find (source);
    if (it == down.end()) return;
    if (proc.engine.holdMode) proc.engine.pad (layer, valueOf (juce::jlimit (0, count - 1, it->second)), false);   // Click では最後まで鳴らす
    down.erase (it);
    repaint();
}

void PadGrid::releaseAll() { while (! down.empty()) release (down.begin()->first); }

void PadGrid::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < count; ++i)
        if (area (i).contains (e.getPosition()))
        {
            if (! e.mods.isPopupMenu()) press (e.source.getIndex(), i);
            else if (onMenu) onMenu (i);
            return;
        }
}
void PadGrid::mouseUp (const juce::MouseEvent& e) { release (e.source.getIndex()); }

void PadGrid::keys()
{
    // ベースは、キーの音だけなら1段に1オクターブ。半音すべてならピアノと同じ並び
    const juce::String map = layer == drumLayer ? "1234567890" : layer != bassLayer ? "1234qwerasdfzxcv" : count == 14 ? "zxcvbnmasdfghj" : "zsxdcvgbhnjmq2w3er5t6y7u";
    if (! isVisible() || juce::ModifierKeys::getCurrentModifiers().isCommandDown()) return;
    for (int i = 0; i < map.length() && i < count; ++i)
    {
        const bool isDown = juce::KeyPress::isKeyCurrentlyDown (juce::CharacterFunctions::toUpperCase (map[i]));
        const bool was = down.count (100 + i) > 0;
        if (isDown && ! was) press (100 + i, i);
        if (! isDown && was) release (100 + i);
    }
}

//==============================================================================
DrumView::DrumView (KizamiProcessor& p) : proc (p)
{
    level.setRange (-40.0, 6.0, 0.1);
    tune.setRange (-24.0, 24.0, 1.0);
    level.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
    tune.textFromValueFunction  = [] (double v) { return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)) + " st"; };
    level.onValueChange = [this] { proc.engine.drumLevelDb[(size_t) track] = (float) level.getValue(); };
    tune.onValueChange  = [this] { proc.engine.drumTune[(size_t) track] = (float) tune.getValue(); };
    tune.setDoubleClickReturnValue (true, 0.0);
    level.setTooltip ("Level of this sound only");
    tune.setTooltip ("Pitch of this sound only");
    for (auto* s : { &level, &tune })
    {
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 20);
        s->setWantsKeyboardFocus (false);
        s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (s);
    }
}

void DrumView::resized()
{
    level.setBounds (getWidth() - side + 52, 28, side - 62, 24);
    tune.setBounds (getWidth() - side + 52, 66, side - 62, 24);
}

void DrumView::refresh (int t)
{
    track = t;
    drum = proc.getView().drums[(size_t) t];
    level.setValue (proc.engine.drumLevelDb[(size_t) t], juce::dontSendNotification);
    tune.setValue (proc.engine.drumTune[(size_t) t], juce::dontSendNotification);
    level.setDoubleClickReturnValue (true, drum.builtIn >= 0 ? drumDefaultLevels[drum.builtIn] : -4.0);
    level.updateText();
    tune.updateText();
    repaint();
}

void DrumView::paint (juce::Graphics& g)
{
    const int w = getWidth() - side;
    const float h = (float) getHeight(), mid = h * 0.5f;
    g.fillAll (cDisplay);
    g.setColour (cChrome);
    g.fillRect (w, 0, side, getHeight());
    g.setColour (cLine);
    g.fillRect (0.0f, mid, (float) w, 1.0f);
    if (drum.clip != nullptr)
    {
        const auto& a = drum.clip->audio;
        const int n = a.getNumSamples();
        g.setColour (sliceColour (track, numDrums));
        for (int x = 0; x < w; ++x)
        {
            const int s0 = (int) ((juce::int64) x * n / w), s1 = juce::jmax (s0 + 1, (int) ((juce::int64) (x + 1) * n / w));
            const float v = juce::jmax (1.0f, a.getMagnitude (s0, juce::jmin (s1, n) - s0) * (h - 24.0f));
            g.fillRect ((float) x, mid - v * 0.5f, 1.0f, v);
        }
        g.setColour (cDim);
        g.setFont (font (13.0f));
        g.drawText (juce::String (n / drum.clip->sampleRate, 2) + " s", w - 70, 4, 62, 16, juce::Justification::centredRight);
    }
    g.setColour (cDim);
    g.setFont (font (14.0f));
    g.drawText ("Level", w + 14, 28, 44, 24, juce::Justification::centredLeft);
    g.drawText ("Tune", w + 14, 66, 44, 24, juce::Justification::centredLeft);
}

void DrumView::mouseDown (const juce::MouseEvent& e) { if (e.x < getWidth() - side) proc.engine.auditionDrum = track; }

//==============================================================================
FilterView::FilterView (KizamiProcessor& p) : proc (p)
{
    setLayer (0);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
    level.fill (-100.0f);
}

void FilterView::setLayer (int l)
{
    layer = l;
    const juce::String pre = KizamiProcessor::prefix[l];
    bands[0] = { proc.params.getParameter (pre + "highpass") };
    bands[1] = { proc.params.getParameter (pre + "filter") };
    level.fill (-100.0f);
    quiet = true;
    repaint();
}

juce::String FilterView::describe (bool low, float v)
{
    if (low ? v > 0.999f : v < 0.001f) return "Off";
    const float hz = low ? Engine::lowPassHz (v) : Engine::highPassHz (v);
    return hz < 1000 ? juce::String (juce::roundToInt (hz)) + " Hz" : juce::String (hz / 1000, 2) + " kHz";
}

float FilterView::gainAt (float hz) const
{
    const float hv = bands[0].param->getValue(), lv = bands[1].param->getValue();
    auto mag = [hz] (float fc, float k, bool low)
    {
        const float w = hz / fc, re = 1.0f - w * w, im = k * w;
        return (low ? 1.0f : w * w) / std::sqrt (re * re + im * im);
    };
    const float dry = Engine::lowPassDry (lv), wet = Engine::highPassWet (hv);
    const float l = mag (Engine::lowPassHz (lv), Engine::lowPassDamping (lv), true);
    const float h = mag (Engine::highPassHz (hv), Engine::highPassDamping, false);
    return juce::Decibels::gainToDecibels ((l + (1.0f - l) * dry) * (1.0f + (h - 1.0f) * wet), -80.0f);
}

juce::Point<float> FilterView::node (int b) const
{
    const float v = bands[(size_t) b].param->getValue();
    const float hz = b == 1 ? Engine::lowPassHz (v) : Engine::highPassHz (v);
    return { juce::jlimit (9.0f, (float) getWidth() - 9.0f, xOf (hz)), yOf (0.0f) };
}

int FilterView::nearest (juce::Point<float> p) const
{
    const float a = std::abs (p.x - node (0).x), b = std::abs (p.x - node (1).x);
    return std::abs (a - b) < 1.0f ? (p.x < node (0).x ? 0 : 1) : a < b ? 0 : 1;
}

void FilterView::tick()
{
    if (! isVisible()) return;
    // 直近の音を周波数に分ける。画面を開いている間だけ計算する
    const auto& scope = proc.engine.scopes[(size_t) layer];
    const int end = scope.pos.load (std::memory_order_acquire);
    float peak = 0;
    for (int i = 0; i < size; ++i)
    {
        const float s = scope.data[(size_t) ((end + i) & (Engine::scopeSize - 1))].load (std::memory_order_relaxed);
        peak = juce::jmax (peak, std::abs (s));
        work[(size_t) i] = s * window[(size_t) i];
    }
    bool redraw = false;
    const bool idle = ! proc.preview && ! proc.hostPlaying && proc.engine.lane (0).shown < 0 && proc.engine.lane (bassLayer).shown < 0 && proc.engine.lane (sample2Layer).shown < 0 && proc.engine.shownDrums == 0;
    if (peak > 1.0e-5f && ! idle)
    {
        fft.performFrequencyOnlyForwardTransform (work.data(), true);
        for (size_t i = 0; i < level.size(); ++i)
        {
            const float db = juce::Decibels::gainToDecibels (work[i] * 4.0f / (float) size, -100.0f);
            level[i] = db > level[i] ? level[i] + (db - level[i]) * 0.6f : juce::jmax (db, level[i] - 2.0f);
        }
        quiet = false;
        redraw = true;
    }
    else if (! quiet)
    {
        quiet = true;
        for (auto& l : level) { l = juce::jmax (-100.0f, l - 4.0f); if (l > -99.0f) quiet = false; }
        redraw = true;
    }
    for (auto& b : bands)
        if (b.param->getValue() != b.shown) { b.shown = b.param->getValue(); redraw = true; }
    if (redraw) repaint();
}

void FilterView::paint (juce::Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight();
    g.fillAll (cDisplay);

    g.setFont (font (12.0f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const bool major = f == 100.0f || f == 1000.0f || f == 10000.0f;
        g.setColour (cLine.withAlpha (major ? 1.0f : 0.5f));
        g.fillRect (xOf (f), 0.0f, 1.0f, h);
        if (major)
        {
            g.setColour (cDim);
            g.drawText (f < 1000 ? "100" : f < 10000 ? "1k" : "10k", juce::Rectangle<float> (xOf (f) + 4.0f, h - 16.0f, 30.0f, 14.0f), juce::Justification::centredLeft);
        }
    }
    for (float d : { 0.0f, -12.0f, -24.0f }) { g.setColour (cLine.withAlpha (d == 0.0f ? 1.0f : 0.5f)); g.fillRect (0.0f, yOf (d), w, 1.0f); }

    if (! quiet)
    {
        const float rate = (float) juce::jmax (8000.0, proc.getSampleRate());
        if (rate != columnsRate || columns.size() != (size_t) ((int) w / 2 + 1))
        {
            columnsRate = rate;
            columns.clear();
            for (int i = 0; i <= (int) w / 2; ++i)
            {
                const float x = (float) i * 2.0f;
                columns.push_back ({ hzOf (x) / rate * (float) size, hzOf (x + 2.0f) / rate * (float) size, 4.5f * std::log2 (juce::jmax (20.0f, hzOf (x)) / 1000.0f) });      // 高域ほど持ち上げて見やすく
            }
        }
        juce::Path p;
        p.preallocateSpace ((int) columns.size() * 3 + 12);
        p.startNewSubPath (0, h);
        for (size_t c = 0; c < columns.size(); ++c)
        {
            const float x = (float) c * 2.0f, b0 = columns[c].from, b1 = columns[c].to;
            float db = -100.0f;
            if (b1 - b0 < 1.0f)
            {
                const int i = juce::jlimit (0, (int) level.size() - 2, (int) b0);
                db = level[(size_t) i] + (level[(size_t) i + 1] - level[(size_t) i]) * juce::jlimit (0.0f, 1.0f, b0 - (float) i);
            }
            else
                for (int i = (int) b0; i <= (int) b1 && i < (int) level.size(); ++i) db = juce::jmax (db, level[(size_t) i]);
            db += columns[c].tilt;
            p.lineTo (x, juce::jlimit (0.0f, h, juce::jmap (db, -6.0f, -78.0f, 0.0f, h)));
        }
        p.lineTo (w, h);
        p.closeSubPath();
        g.setColour (juce::Colour (0xff5d6b7a).withAlpha (0.45f));
        g.fillPath (p);
    }

    if (const std::array<float, 5> key { bands[0].param->getValue(), bands[1].param->getValue(), w, h, scaleOf (g) }; key != curveKey)
    {
        curveKey = key;
        juce::Path line;
        for (float x = 0; x <= w; x += 1.5f)
        {
            const float y = juce::jmin (h + 4.0f, yOf (gainAt (hzOf (x))));
            if (x == 0) line.startNewSubPath (x, y); else line.lineTo (x, y);
        }
        curve = outline (line, 1.6f, key[4]);
        under = line;
        under.lineTo (w, h + 4.0f);
        under.lineTo (0, h + 4.0f);
        under.closeSubPath();
    }
    g.setColour (cAccent.withAlpha (0.09f));
    g.fillPath (under);
    g.setColour (cAccent);
    g.fillPath (curve);

    for (int b = 0; b < 2; ++b)
    {
        const auto c = node (b);
        const bool hot = b == drag || (drag < 0 && b == hover);
        const float r = hot ? 7.0f : 5.5f;
        const auto dot = juce::Rectangle<float> (r * 2, r * 2).withCentre (c);
        g.setColour (hot ? cAccent : cDisplay);
        g.fillEllipse (dot);
        g.setColour (hot ? cText : cAccent);
        g.drawEllipse (dot, 1.6f);
    }
}

void FilterView::mouseMove (const juce::MouseEvent& e)
{
    const int b = nearest (e.position);
    const int now = node (b).getDistanceFrom (e.position) < 26.0f ? b : -1;
    setMouseCursor (now >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    if (now != hover) { hover = now; repaint(); }
}
void FilterView::mouseExit (const juce::MouseEvent&) { hover = -1; repaint(); }

void FilterView::mouseDown (const juce::MouseEvent& e)
{
    drag = nearest (e.position);
    grab = node (drag).x - e.position.x;
    if (std::abs (grab) > 26.0f) { drag = -1; return; }
    bands[(size_t) drag].param->beginChangeGesture();
    repaint();
}

void FilterView::mouseDrag (const juce::MouseEvent& e)
{
    if (drag < 0 || ! e.mouseWasDraggedSinceMouseDown()) return;
    const float base = drag == 1 ? Engine::lowPassHz (0) : Engine::highPassHz (0);
    const float top  = drag == 1 ? Engine::lowPassHz (1) : Engine::highPassHz (1);
    const float x = e.position.x + grab;
    float v = std::log (hzOf (juce::jlimit (0.0f, (float) getWidth(), x)) / base) / std::log (top / base);
    if (x <= 10.0f) v = 0.0f;                      // 端まで動かせば必ず Off に戻る
    if (x >= (float) getWidth() - 10.0f) v = 1.0f;
    bands[(size_t) drag].param->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
}

void FilterView::mouseUp (const juce::MouseEvent&)
{
    if (drag >= 0) bands[(size_t) drag].param->endChangeGesture();
    drag = -1;
    repaint();
}

void FilterView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int b = nearest (e.position);
    if (node (b).getDistanceFrom (e.position) < 26.0f)
        bands[(size_t) b].param->setValueNotifyingHost (b == 1 ? 1.0f : 0.0f);
}

//==============================================================================
AboutPanel::AboutPanel()
{
    text.setMultiLine (true, false);
    text.setReadOnly (true);
    text.setCaretVisible (false);
    text.setFont (font (15.0f));
    text.setColour (juce::TextEditor::backgroundColourId, cDisplay);
    text.setColour (juce::TextEditor::textColourId, cText);
    text.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    text.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    // 入力欄の文字は自動で別のフォントに替わらないので、漢字を含む行だけ日本語のフォントで入れる
    const auto all = juce::String::fromUTF8 (BinaryData::THIRDPARTYLICENSES_txt, BinaryData::THIRDPARTYLICENSES_txtSize).replace ("\r\n", "\n");
    text.setScrollbarsShown (true);
    for (int from = 0, line = 0; from < all.length(); ++line)
    {
        int to = all.indexOfChar (from, '\n') + 1;
        if (to <= 0 || line >= 3) to = all.length();   // 名前は2行目。残りはまとめて入れる
        const auto part = all.substring (from, to);
        text.setFont (fontFor (part, 15.0f));
        text.insertTextAtCaret (part);
        from = to;
    }
    text.setCaretPosition (0);
    close.onClick = [this] { setVisible (false); };
    close.setWantsKeyboardFocus (false);
    addAndMakeVisible (text);
    addAndMakeVisible (close);
    setVisible (false);
}

void AboutPanel::resized()
{
    const auto b = box();
    text.setBounds (b.getX() + 1, b.getY() + 48, b.getWidth() - 2, b.getHeight() - 100);
    close.setBounds (b.getRight() - 14 - 80, b.getBottom() - 40, 80, 28);
}

void AboutPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! box().contains (e.getPosition())) setVisible (false);
}

void AboutPanel::paint (juce::Graphics& g)
{
    const auto b = box();
    g.fillAll (juce::Colours::black.withAlpha (0.5f));
    g.setColour (cChrome);
    g.fillRect (b);
    g.setColour (cLineHi);
    g.drawRect (b);
    g.setColour (cText);
    g.setFont (font (17.0f, true));
    g.drawText (juce::String ("Kizami ") + KIZAMI_VERSION, b.getX() + 14, b.getY(), 300, 48, juce::Justification::centredLeft);
    g.setFont (font (15.0f));
    g.setColour (cDim);
    g.drawText ("Free software, GPL v3. No warranty.", b.getRight() - 314, b.getY(), 300, 48, juce::Justification::centredRight);
}

ExportPanel::ExportPanel (KizamiProcessor& p)
    : proc (p), folder (juce::File::getSpecialLocation (juce::File::userMusicDirectory))
{
    type.addItem ("WAV", 1);
    type.addItem ("MP3", 2);
    for (auto r : { 44100, 48000 }) rate.addItem (juce::String (r / 1000.0) + " kHz", r);
    type.onChange = [this] { proc.exportMp3 = type.getSelectedId() == 2 ? 1 : 0; fillQuality(); };
    quality.onChange = [this] { (proc.exportMp3 != 0 ? proc.exportKbps : proc.exportBits) = quality.getSelectedId(); };
    rate.onChange = [this] { proc.exportRate = rate.getSelectedId(); };
    for (int n : { 1, 2, 4, 8, 16, 32 }) repeats.addItem (n == 1 ? juce::String ("Once") : juce::String (n) + " times", n);
    repeats.onChange = [this] { proc.exportRepeats = repeats.getSelectedId(); };
    save.setButtonText ("Save as...");
    save.setColour (juce::TextButton::buttonColourId, cAccent);
    save.setColour (juce::TextButton::textColourOffId, cDisplay);
    save.onClick = [this] { chooseTarget(); };
    for (auto* c : std::initializer_list<juce::Component*> { &type, &quality, &rate, &repeats, &save })
    {
        c->setWantsKeyboardFocus (false);
        addAndMakeVisible (c);
    }
    setVisible (false);
}

void ExportPanel::fillQuality()
{
    quality.clear (juce::dontSendNotification);
    if (proc.exportMp3 != 0)
        for (int k : { 128, 192, 256, 320 }) quality.addItem (juce::String (k) + " kbps", k);
    else
    {
        for (int b : { 16, 24 }) quality.addItem (juce::String (b) + " bit", b);
        quality.addItem ("32 bit float", 32);
    }
    quality.setSelectedId (proc.exportMp3 != 0 ? proc.exportKbps : proc.exportBits, juce::dontSendNotification);
    if (quality.getSelectedId() == 0) quality.setSelectedId (proc.exportMp3 != 0 ? 320 : 24);
    repaint();
}

void ExportPanel::open()
{
    type.setSelectedId (proc.exportMp3 != 0 ? 2 : 1, juce::dontSendNotification);
    fillQuality();
    rate.setSelectedId (proc.exportRate, juce::dontSendNotification);
    repeats.setSelectedId (proc.exportRepeats, juce::dontSendNotification);
    if (repeats.getSelectedId() == 0) repeats.setSelectedId (1);
    if (rate.getSelectedId() == 0) rate.setSelectedId (48000);
    if (proc.exportState != KizamiProcessor::ExportState::busy) proc.exportState = KizamiProcessor::ExportState::idle;
    setVisible (true);
    tick();
}

void ExportPanel::resized()
{
    const auto b = box();
    int y = b.getY() + 14;
    for (auto* c : { &type, &quality, &rate, &repeats }) { c->setBounds (b.getX() + 120, y, 172, 26); y += 34; }
    save.setBounds (b.getRight() - 14 - 100, b.getBottom() - 40, 100, 28);
}

void ExportPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! box().contains (e.getPosition())) setVisible (false);
}

void ExportPanel::tick()
{
    if (! isVisible()) return;
    using S = KizamiProcessor::ExportState;
    const auto i = proc.getExportInfo();
    const auto newInfo = juce::String (i.bars) + (i.bars == 1 ? " bar at " : " bars at ") + juce::String (i.bpm, 1) + " BPM, " + juce::String (i.seconds * proc.exportRepeats, 2) + " s";
    const S s = proc.exportState;
    const float peak = proc.exportPeakDb;
    juce::String st;
    if (s == S::busy)        st = "Exporting...";
    else if (s == S::failed) st = "Could not write the file.";
    else if (s == S::done)   st = peak > 3.0f ? "Saved, but limited by " + juce::String (peak, 1) + " dB. Lower OUTPUT."
                                  : peak > 0.0f ? "Saved. Peaks softened by " + juce::String (peak, 1) + " dB"
                                              : "Saved. Peak " + juce::String (peak, 1) + " dB";
    const bool ready = proc.hasSomethingToExport();
    if (s != S::busy && ! ready) st = "Every layer is empty or muted.";
    save.setEnabled (s != S::busy && ready);
    if (newInfo != info || st != status) { info = newInfo; status = st; repaint(); }
}

void ExportPanel::paint (juce::Graphics& g)
{
    const auto b = box();
    g.fillAll (juce::Colours::black.withAlpha (0.35f));
    g.setColour (cChrome);
    g.fillRect (b);
    g.setColour (cLineHi);
    g.drawRect (b);
    g.setFont (font (15.0f));
    g.setColour (cText);
    int y = b.getY() + 14;
    for (auto* t : { "Format", proc.exportMp3 != 0 ? "Bitrate" : "Bit depth", "Sample rate", "Repeat" })
    {
        g.drawText (t, b.getX() + 14, y, 100, 26, juce::Justification::centredLeft);
        y += 34;
    }
    g.setColour (cDim);
    g.drawText (info, b.getX() + 14, b.getY() + 152, b.getWidth() - 28, 20, juce::Justification::centredLeft);
    g.setColour (proc.exportState == KizamiProcessor::ExportState::failed ? cMute.brighter (0.3f) : cText);
    g.drawText (status, b.getX() + 14, b.getY() + 174, b.getWidth() - 28, 20, juce::Justification::centredLeft);
}

void ExportPanel::chooseTarget()
{
    const auto v = proc.getView();
    const juce::String ext = proc.exportMp3 != 0 ? ".mp3" : ".wav";
    const auto base = v.file == juce::File() ? juce::String ("Kizami") : v.file.getFileNameWithoutExtension();
    const auto name = juce::File::createLegalFileName (base + " " + juce::String (juce::roundToInt (proc.getExportInfo().bpm)) + " BPM" + ext);
    chooser = std::make_unique<juce::FileChooser> ("Export", folder.getChildFile (name), "*" + ext);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, ext] (const juce::FileChooser& c)
                          {
                              auto f = c.getResult();
                              if (f == juce::File()) return;
                              if (! f.hasFileExtension (ext)) f = f.getSiblingFile (f.getFileName() + ext);
                              folder = f.getParentDirectory();
                              proc.exportAudio (f, { proc.exportMp3 != 0, proc.exportBits, proc.exportKbps, proc.exportRate, proc.exportRepeats });
                              tick();
                          });
}

//==============================================================================
//==============================================================================
// タイムラインの下地: 上に小節番号、下に拍の縞。FX、ミックス、パッドの録音で同じ見た目にする
static constexpr float rulerH = 18.0f;
static const juce::Colour cPlayhead (0xffe0503c);
static void paintRuler (juce::Graphics& g, juce::Rectangle<float> all, int bars, int beats)
{
    const float w = all.getWidth(), top = all.getY() + rulerH, bar = w / (float) bars, beat = bar / (float) beats;
    g.setColour (juce::Colour (0xff191b1f));
    g.fillRect (all);
    g.setColour (cDisplay);
    g.fillRect (all.withTop (top));
    const int every = bar >= 24.0f ? 1 : bar >= 12.0f ? 2 : 4;     // 狭いときは番号を間引く
    for (int i = 0; i < bars * beats; ++i)
    {
        const float x = all.getX() + (float) i * beat;
        const int n = i / beats;
        const bool first = i % beats == 0;
        if (beat >= 10.0f ? i % 2 == 0 : first && n % 2 == 0) { g.setColour (juce::Colour (0xff15181b)); g.fillRect (x, top, beat >= 10.0f ? beat : bar, all.getBottom() - top); }
        if (! first && beat < 10.0f) continue;
        g.setColour (first ? cLineHi : cLine);
        g.fillRect (x, first ? all.getY() : top - 5.0f, 1.0f, first ? all.getHeight() : all.getBottom() - top + 5.0f);
        if (! first || n % every != 0) continue;
        g.setColour (cDim);
        g.setFont (font (14.0f));
        g.drawText ((bar > 60.0f ? "Bar " : "") + juce::String (n + 1), juce::Rectangle<float> (x + 5, all.getY(), 60, rulerH), juce::Justification::centredLeft);
    }
}
static void paintPlayhead (juce::Graphics& g, juce::Rectangle<float> all, float position, bool recording)
{
    if (position < 0) return;
    const float x = all.getX() + all.getWidth() * position;
    g.setColour (recording ? cPlayhead : cText);
    g.fillRect (x - 1.0f, all.getY() + 6, 2.0f, all.getHeight() - 6);
    juce::Path head;
    head.addTriangle (x - 6, all.getY() + 2, x + 6, all.getY() + 2, x, all.getY() + 11);
    g.fillPath (head);
}

//==============================================================================
// パッドの録音中、波形の代わりに出す。叩いた音がどこに入ったかを見せる
void PadTimeline::tick()
{
    if (! isVisible()) return;
    const int layer = proc.layer;
    const int step = layer == drumLayer ? proc.engine.shownDrumStep.load() : proc.engine.lane (layer).shownStep.load();
    if (step != shown) { shown = step; repaint(); }      // 叩いた音が増えることもあるので、全体を描く
}

void PadTimeline::paint (juce::Graphics& g)
{
    const int layer = proc.layer, bars = proc.getBars (layer), total = bars * proc.getStepsPerBar (layer);
    const auto all = getLocalBounds().toFloat();
    paintRuler (g, all, bars, juce::jmax (1, proc.beatsPerBar.load()));
    const auto area = all.withTrimmedTop (rulerH).reduced (0, 2);
    const float cw = area.getWidth() / (float) total;
    auto block = [&] (int from, int cells, float row, float rows, juce::Colour c)
    {
        const float h = area.getHeight() / rows;
        g.setColour (c);
        g.fillRoundedRectangle (area.getX() + (float) from * cw + 1.0f, area.getY() + row * h + 0.5f, juce::jmax (2.0f, (float) cells * cw - 2.0f), juce::jmax (2.5f, h - 1.0f), 1.5f);
    };
    if (layer == drumLayer)
    {
        for (int d = 0; d < numDrums; ++d)
            for (int i = 0; i < total; ++i)
            {
                const auto& row = proc.engine.drumSteps[(size_t) d];
                if (row[(size_t) i] != 1) continue;
                int cells = 1;
                while (i + cells < total && row[(size_t) (i + cells)] == 2) ++cells;
                block (i, cells, (float) d, (float) numDrums, sliceColour (d, numDrums));
            }
    }
    else
    {
        const auto& steps = proc.engine.lane (layer).steps;
        const int count = layer == bassLayer ? (int) bassNotes : juce::jmax (1, proc.getView().numSlices);
        for (int i = 0; i < total; ++i)
        {
            const int v = steps[(size_t) i];
            if (v < 0) continue;
            int cells = 1;
            while (i + cells < total && steps[(size_t) (i + cells)] == held) ++cells;
            const int row = layer == bassLayer ? count - 1 - v : v;       // ベースは高い音を上に
            block (i, cells, (float) row, (float) count, layer == bassLayer ? noteColour (v) : sliceColour (v, count));
        }
    }
    if (shown >= 0) paintPlayhead (g, all, ((float) shown + 0.5f) / (float) total, true);
}

//==============================================================================
static const int mixOrder[numLayers] = { sampleLayer, drumLayer, sample2Layer, bassLayer };       // 上の切り替えと同じ並び
static const char* const mixNames[numLayers] = { "Sample", "Drums", "Sample2", "Bass" };
static juce::Colour mixColour (int strip) { static const int hues[] = { 0, 5, 3, 6 }; return sliceColour (hues[strip], 8); }      // MUTE の赤と紛れない色

juce::RangedAudioParameter* MixView::param (int strip, const char* id) const { return proc.params.getParameter (KizamiProcessor::prefix[mixOrder[strip]] + juce::String (id)); }
juce::Rectangle<float> MixView::strip (int i) const { const float w = (float) getWidth() / numLayers; return { w * (float) i, 0, w, (float) (getHeight() - timeline - 4) }; }
juce::Rectangle<float> MixView::track (int i) const { const auto s = strip (i); return { s.getCentreX() - 3.0f, 58.0f, 6.0f, s.getHeight() - 58.0f - 84.0f }; }
juce::Rectangle<float> MixView::muteArea (int i) const { const auto s = strip (i); return juce::Rectangle<float> (110, 32).withCentre ({ s.getCentreX(), s.getBottom() - 26.0f }); }
juce::Rectangle<float> MixView::meterArea (int i) const { const auto t = track (i); return { t.getCentreX() + 44.0f, t.getY(), 10.0f, t.getHeight() }; }
float MixView::yOf (int i, float db) const { const auto t = track (i); return t.getBottom() - (db - faderLow) / (faderHigh - faderLow) * t.getHeight(); }

void MixView::tick()
{
    if (! isVisible()) return;
    const float at = proc.engine.shownMix;
    const auto moves = getLocalBounds().removeFromBottom (timeline);
    if (at != playing)
    {
        if (proc.engine.recording) repaint (moves);
        else { repaint (headAt (moves.toFloat(), playing)); repaint (headAt (moves.toFloat(), at)); }
    }
    playing = at;
    for (int i = 0; i < numLayers; ++i)
    {
        const auto k = (size_t) mixOrder[i];
        // 鳴っている間は記録も含めた今の値、つかんでいる間と止まっている間は、つまみそのもの
        const bool own = at < 0 || proc.engine.mixHeld[k] != 0;
        const float db = own ? param (i, "volume")->convertFrom0to1 (param (i, "volume")->getValue()) : proc.engine.shownDb[k].load();
        const bool m = at < 0 ? param (i, "mute")->getValue() > 0.5f : proc.engine.shownMute[k].load();
        const float peak = proc.engine.meter[k].exchange (0.0f), level = peak > levels[(size_t) i] ? peak : levels[(size_t) i] * 0.86f;
        if (db != shownDb[(size_t) i] || m != shownMute[(size_t) i]) repaint (around (strip (i)));
        else if (std::abs (level - levels[(size_t) i]) > 1.0e-4f)      // メーターは、先が動いた所だけ
        {
            auto y = [&] (float v) { const auto a = meterArea (i); return v <= 0 ? a.getBottom() : juce::jlimit (a.getY(), a.getBottom(), yOf (i, 20.0f * std::log10 (v))); };
            const float a = y (level < 1.0e-4f ? 0.0f : level), b = y (levels[(size_t) i]);
            if (a != b) repaint (around (meterArea (i).withTop (juce::jmin (a, b)).withBottom (juce::jmax (a, b))));
        }
        shownDb[(size_t) i] = db;
        shownMute[(size_t) i] = m;
        levels[(size_t) i] = level < 1.0e-4f ? 0.0f : level;
    }
}

void MixView::setDb (int i, float db)
{
    auto* p = param (i, "volume");
    const float v = p->convertTo0to1 (juce::jlimit (faderLow, faderHigh, db));
    if (p->getValue() != v) p->setValueNotifyingHost (v);
    proc.touchMix (mixOrder[i], mixFader);
}

void MixView::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    const int i = juce::jlimit (0, numLayers - 1, (int) (e.position.x * (float) numLayers / (float) getWidth()));
    if (! strip (i).contains (e.position)) return;
    if (muteArea (i).expanded (0, 6).contains (e.position))
    {
        auto* p = param (i, "mute");
        const float to = shownMute[(size_t) i] ? 0.0f : 1.0f;
        p->beginChangeGesture();
        if (p->getValue() != to) p->setValueNotifyingHost (to);
        p->endChangeGesture();
        proc.touchMix (mixOrder[i], mixMute);
        repaint();
        return;
    }
    if (e.position.y < 34.0f) return;
    for (auto& d : drags) if (d.second.strip == i) return;       // もう別の指がつかんでいる
    const float y = yOf (i, shownDb[(size_t) i]);
    const bool onCap = std::abs (e.position.y - y) < 20.0f;       // つまみの上なら、そのままの位置からつかむ
    drags[e.source.getIndex()] = { i, onCap ? y - e.position.y : 0.0f };
    param (i, "volume")->beginChangeGesture();
    proc.engine.mixHeld[(size_t) mixOrder[i]] = mixFader;
    if (onCap) setDb (i, shownDb[(size_t) i]);
    mouseDrag (e);
}

void MixView::mouseDrag (const juce::MouseEvent& e)
{
    const auto it = drags.find (e.source.getIndex());
    if (it == drags.end()) return;
    const auto t = track (it->second.strip);
    setDb (it->second.strip, faderLow + (t.getBottom() - e.position.y - it->second.offset) / t.getHeight() * (faderHigh - faderLow));
}

void MixView::release (int source)
{
    for (auto it = drags.begin(); it != drags.end();)
    {
        if (source >= 0 && it->first != source) { ++it; continue; }
        proc.engine.mixHeld[(size_t) mixOrder[it->second.strip]] = 0;
        param (it->second.strip, "volume")->endChangeGesture();
        it = drags.erase (it);
    }
}

void MixView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int i = juce::jlimit (0, numLayers - 1, (int) (e.position.x * (float) numLayers / (float) getWidth()));
    if (strip (i).contains (e.position) && ! muteArea (i).expanded (0, 6).contains (e.position))
        setDb (i, param (i, "volume")->convertFrom0to1 (param (i, "volume")->getDefaultValue()));
}

void MixView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& d)
{
    const int i = juce::jlimit (0, numLayers - 1, (int) (e.position.x * (float) numLayers / (float) getWidth()));
    if (strip (i).contains (e.position) && d.deltaY != 0) setDb (i, shownDb[(size_t) i] + (d.deltaY > 0 ? 0.5f : -0.5f));
}

void MixView::paint (juce::Graphics& g)
{
    g.fillAll (cDisplay);
    for (int i = 0; i < numLayers; ++i)
    {
        const auto s = strip (i), t = track (i);
        if (! g.clipRegionIntersects (around (s))) continue;
        const auto c = mixColour (i);
        const bool m = shownMute[(size_t) i];
        const float db = shownDb[(size_t) i], y = yOf (i, db);
        g.setColour (i % 2 == 0 ? juce::Colour (0xff15181b) : cDisplay);
        g.fillRect (s);
        g.setColour (c.withMultipliedAlpha (m ? 0.35f : 1.0f));
        g.fillRect (s.withHeight (3.0f));
        if (i > 0) { g.setColour (cLineHi); g.fillRect (s.withWidth (1.0f)); }
        g.setColour (m ? cDim : cText);
        g.setFont (font (17.0f, true));
        g.drawText (mixNames[i], s.withHeight (28).translated (0, 6), juce::Justification::centred);

        g.setFont (font (13.0f));                  // 目盛り
        for (int mark : { 12, 6, 0, -6, -12, -18, -24, -30, -36 })
        {
            const float my = yOf (i, (float) mark);
            g.setColour (mark == 0 ? cDim : cLineHi);
            g.fillRect (t.getCentreX() - 26.0f, my - 0.5f, 52.0f, 1.0f);
            g.setColour (cDim);
            g.drawText (mark == -36 ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : mark > 0 ? "+" + juce::String (mark) : juce::String (mark), juce::Rectangle<float> (t.getCentreX() - 70.0f, my - 8.0f, 36.0f, 16.0f), juce::Justification::centredRight);
        }
        const auto meter = meterArea (i);          // 出ている音の大きさ
        g.setColour (cControl);
        g.fillRect (meter);
        const float level = levels[(size_t) i];
        if (level > 0)
        {
            const float ly = juce::jlimit (meter.getY(), meter.getBottom(), yOf (i, 20.0f * std::log10 (level)));
            g.setColour (c);
            g.fillRect (meter.withTop (ly));
            const float over = yOf (i, 0.0f);
            if (ly < over) { g.setColour (cPlayhead); g.fillRect (meter.withTop (ly).withBottom (over)); }
        }
        g.setColour (cControl);
        g.fillRoundedRectangle (t, 3.0f);
        g.setColour (c.withMultipliedAlpha (m ? 0.3f : 0.8f));
        g.fillRoundedRectangle (t.withTop (y), 3.0f);
        const auto cap = juce::Rectangle<float> (58, 28).withCentre ({ t.getCentreX(), y });               // つまみ
        g.setColour (cDisplay);
        g.fillRoundedRectangle (cap.expanded (2.0f), 5.0f);
        g.setColour (m ? cLineHi : juce::Colour (0xffc9ced6));
        g.fillRoundedRectangle (cap, 4.0f);
        g.setColour (cDisplay);
        g.fillRect (cap.withSizeKeepingCentre (46.0f, 2.0f));

        g.setColour (cText);
        g.setFont (font (15.0f));
        g.drawText (db <= faderLow + 0.05f ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e dB")) : juce::String (db, 1) + " dB", juce::Rectangle<float> (120, 18).withCentre ({ s.getCentreX(), muteArea (i).getY() - 15.0f }), juce::Justification::centred);
        g.setColour (m ? cMute : cControl);
        g.fillRoundedRectangle (muteArea (i), 3.0f);
        g.setColour (m ? juce::Colours::white : cText);
        g.setFont (font (16.0f, m));
        g.drawText ("MUTE", muteArea (i), juce::Justification::centred);
    }

    // 記録した動き。線がフェーダーの高さ、赤い所が MUTE
    const auto all = getLocalBounds().removeFromBottom (timeline).toFloat();
    if (! g.clipRegionIntersects (all.getSmallestIntegerContainer())) return;
    const int bars = proc.engine.mixBars, n = bars * motionPerBar, stride = juce::jmax (1, bars / 8);
    paintRuler (g, all, bars, juce::jmax (1, proc.beatsPerBar.load()));
    const float w = all.getWidth(), top = all.getY() + rulerH, row = (all.getBottom() - top) / (float) numLayers;
    juce::uint64 key = 14695981039346656037ull + (juce::uint64) bars + ((juce::uint64) getWidth() << 16) + ((juce::uint64) (scaleOf (g) * 1000) << 32);
    for (int l : mixOrder) key = digest (proc.engine.mix[(size_t) l], n, key);
    if (key != lanesKey)
    {
        lanesKey = key;
        for (int i = 0; i < numLayers; ++i)
        {
            const auto& track = proc.engine.mix[(size_t) mixOrder[i]];
            auto& lane = lanes[(size_t) i];
            lane = {};
            const float y = top + row * (float) i;
            auto x = [&] (int at) { return w * (float) at / (float) n; };
            for (int a = 0; a < n;)                // MUTE の帯
            {
                const auto kind = track[(size_t) a].load() >> 16;
                int b = a;
                while (b < n && (track[(size_t) b].load() >> 16) == kind) ++b;
                if (kind != 0) (kind == 2 ? lane.muted : lane.open).push_back ({ x (a), y + 1, x (juce::jmax (a + 1, b)) - x (a), row - 1 });
                a = juce::jmax (a + 1, b);
            }
            for (int a = 0; a < n;)                // フェーダーの線
            {
                if (! hasFader (track[(size_t) a])) { ++a; continue; }
                juce::Path line, under;
                int b = a;
                float ly = 0;
                for (; b < n && hasFader (track[(size_t) b]); b += (b + stride < n && hasFader (track[(size_t) (b + stride)])) ? stride : 1)
                {
                    ly = y + row - 2 - (faderOf (track[(size_t) b]) - faderLow) / (faderHigh - faderLow) * (row - 4);
                    if (b == a) { line.startNewSubPath (x (a), ly); under.startNewSubPath (x (a), y + row); }
                    line.lineTo (x (b), ly);
                    under.lineTo (x (b), ly);
                }
                if (b == a) { ++a; continue; }     // 描いている間に消された
                line.lineTo (x (b), ly);
                under.lineTo (x (b), ly);
                under.lineTo (x (b), y + row);
                under.closeSubPath();
                lane.moves.push_back ({ outline (line, 1.5f, scaleOf (g)), under });
                a = b;
            }
        }
    }
    for (int i = 0; i < numLayers; ++i)
    {
        const auto& lane = lanes[(size_t) i];
        const auto c = mixColour (i);
        const float y = top + row * (float) i;
        g.setColour (cLine);
        g.fillRect (0.0f, y, w, 1.0f);
        g.setColour (c.withAlpha (0.16f));
        for (auto& box : lane.open) g.fillRect (box);
        for (auto& box : lane.muted)
        {
            g.setColour (cMute.withAlpha (0.55f));
            g.fillRect (box);
            if (box.getWidth() > 44) { g.setColour (cText); g.setFont (font (13.0f)); g.drawText ("MUTE", box.withTrimmedRight (6), juce::Justification::centredRight); }
        }
        for (auto& m : lane.moves)
        {
            g.setColour (c.withAlpha (0.28f));
            g.fillPath (m.under);
            g.setColour (c);
            g.fillPath (m.line);
        }
        g.setColour (cDim);
        g.setFont (font (13.0f));
        g.drawText (mixNames[i], juce::Rectangle<float> (6, y, 80, row), juce::Justification::centredLeft);
    }
    paintPlayhead (g, all, playing, proc.engine.recording);
}

static const char* const xyAxisX[numXy] = { "LOW PASS / HIGH PASS", "RATE", "LENGTH", "LENGTH", "TIME", "SPEED", "SAMPLE RATE" };
static const char* const xyAxisY[numXy] = { "RESONANCE", "CHOP", "PITCH", "AMOUNT", "AMOUNT", "DEPTH", "BITS" };
static const int xyZonesX[numXy] = { 2, 6, 5, 4, 5, 4, 4 }, xyZonesY[numXy] = { 4, 4, 5, 4, 4, 4, 4 };
static juce::Colour xyColour (int type) { return sliceColour (type, numXy); }

void XyPad::repaintMark (int slot, juce::uint32 packed)
{
    const auto a = area (slot);
    const auto p = unpackXy (packed);
    if (a.isEmpty()) return;
    repaint (around (a.withTrimmedLeft (34).withHeight (22).translated (0, 10)));      // 左上の値
    if (p.type < 0) return;
    const juce::Point<float> at (a.getX() + p.x * a.getWidth(), a.getY() + (1.0f - p.y) * a.getHeight());
    repaint (around ({ at.x, a.getY(), 1.0f, a.getHeight() }).getIntersection (around (a)));
    repaint (around ({ a.getX(), at.y, a.getWidth(), 1.0f }).getIntersection (around (a)));
    repaint (around (juce::Rectangle<float> (24, 24).withCentre (at)).getIntersection (around (a)));
}

XyPad::~XyPad()
{
    release();
    for (int k = 0; k < xySlots; ++k) if (shiftHeld[(size_t) k] && ! proc.xyHold) set (k, "on", 0.0f);
}

void XyPad::tick()
{
    if ((shiftHeld[0] || shiftHeld[1]) && (proc.xyHold || ! shiftDown()))      // Shift を離したら、触れていない側を戻す
        for (int k = 0; k < xySlots; ++k) if (std::exchange (shiftHeld[(size_t) k], false) && ! proc.xyHold) set (k, "on", 0.0f);
    if (! isVisible()) return;
    // 触れている間は、音の処理を待たずに指の位置を描く
    std::array<juce::uint32, xySlots> now;
    for (int k = 0; k < xySlots; ++k)
    {
        auto value = [this, k] (const char* id) { return proc.params.getRawParameterValue (KizamiProcessor::xyPrefix[k] + juce::String (id))->load(); };
        now[(size_t) k] = value ("on") > 0.5f ? packXy ({ proc.xyEffect (k), value ("x"), value ("y") }) : proc.engine.shownXy[(size_t) k].load();
    }
    const float at = proc.engine.shownMotion;
    const auto moves = getLocalBounds().removeFromBottom (timeline);
    if (proc.engine.recording && (now != shown || at != playing)) repaint();      // 書き込んでいる間は、軌跡も伸びていく
    else
    {
        for (int k = 0; k < xySlots; ++k) if (now[(size_t) k] != shown[(size_t) k]) { repaintMark (k, shown[(size_t) k]); repaintMark (k, now[(size_t) k]); }
        if (at != playing) { repaint (headAt (moves.toFloat(), playing)); repaint (headAt (moves.toFloat(), at)); }
    }
    shown = now;
    playing = at;
}

void XyPad::set (int slot, const char* id, float v)
{
    auto* p = proc.params.getParameter (KizamiProcessor::xyPrefix[slot] + juce::String (id));
    v = p->convertTo0to1 (v);
    if (p->getValue() != v) p->setValueNotifyingHost (v);
}

juce::Rectangle<float> XyPad::area (int slot) const
{
    const auto all = getLocalBounds().withTrimmedBottom (timeline + 2).toFloat();
    if (proc.xyEffect (slot) < 0) return {};
    if (proc.xyEffect (1 - slot) < 0) return all;
    return slot == 0 ? all.withTrimmedRight (all.getWidth() * 0.5f + 2) : all.withTrimmedLeft (all.getWidth() * 0.5f + 2);
}

void XyPad::follow (const juce::MouseEvent& e, int slot)
{
    const auto a = area (slot);
    if (a.isEmpty()) return;
    set (slot, "x", juce::jlimit (0.0f, 1.0f, (e.position.x - a.getX()) / a.getWidth()));
    set (slot, "y", juce::jlimit (0.0f, 1.0f, 1.0f - (e.position.y - a.getY()) / a.getHeight()));
}

void XyPad::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    const int slot = proc.xyEffect (0) >= 0 && (proc.xyEffect (1) < 0 || e.position.x < (float) getWidth() * 0.5f) ? 0 : 1;
    if (area (slot).isEmpty() || ! area (slot).expanded (3).contains (e.position)) return;
    for (auto& t : touching) if (t.second == slot) return;       // その側は、もう別の指が触れている
    touching[e.source.getIndex()] = slot;
    shiftHeld[(size_t) slot] = false;
    for (auto* id : { "on", "x", "y" }) proc.params.getParameter (KizamiProcessor::xyPrefix[slot] + juce::String (id))->beginChangeGesture();
    follow (e, slot);
    set (slot, "on", 1.0f);
}

void XyPad::mouseDrag (const juce::MouseEvent& e)
{
    const auto it = touching.find (e.source.getIndex());
    if (it != touching.end()) follow (e, it->second);
}

void XyPad::release (int source)
{
    for (auto it = touching.begin(); it != touching.end();)
    {
        if (source >= 0 && it->first != source) { ++it; continue; }
        if (! proc.xyHold)
        {
            if (shiftDown()) shiftHeld[(size_t) it->second] = true; else set (it->second, "on", 0.0f);
        }
        for (auto* id : { "on", "x", "y" }) proc.params.getParameter (KizamiProcessor::xyPrefix[it->second] + juce::String (id))->endChangeGesture();
        it = touching.erase (it);
    }
}

void XyPad::paintPane (juce::Graphics& g, int slot)
{
    const auto a = area (slot);
    const int type = proc.xyEffect (slot);
    if (a.isEmpty() || ! g.clipRegionIntersects (a.getSmallestIntegerContainer())) return;
    g.saveState();
    g.reduceClipRegion (a.toNearestInt());
    g.setColour (cDisplay);
    g.fillRect (a);
    // 値が段で変わるエフェクトは、段の境目に線を引く
    const bool steps = type == xySlicer || type == xyLoop || type == xyDelay;
    for (int i = 0; i < xyZonesX[type]; ++i)
    {
        const float x = a.getX() + a.getWidth() * i / xyZonesX[type];
        if (steps && i % 2 == 0) { g.setColour (juce::Colour (0xff15181b)); g.fillRect (x, a.getY(), a.getWidth() / xyZonesX[type], a.getHeight()); }
        if (i > 0) { g.setColour (type == xyFilter ? cLineHi : cLine); g.fillRect (x, a.getY(), 1.0f, a.getHeight()); }
        if (! steps) continue;
        g.setColour (cDim);
        g.setFont (font (14.0f));
        g.drawText (xyDescribeX (type, (i + 0.5) / xyZonesX[type]), juce::Rectangle<float> (x, a.getBottom() - 44, a.getWidth() / xyZonesX[type], 16), juce::Justification::centred);
    }
    for (int i = 1; i < xyZonesY[type]; ++i) { g.setColour (cLine); g.fillRect (a.getX(), a.getY() + a.getHeight() * i / xyZonesY[type], a.getWidth(), 1.0f); }

    auto at = [&a] (const XyPoint& p) { return juce::Point<float> (a.getX() + p.x * a.getWidth(), a.getY() + (1.0f - p.y) * a.getHeight()); };
    const int n = proc.engine.motionBars * motionPerBar;
    const bool muted = proc.params.getRawParameterValue ("xy_mute")->load() > 0.5f;
    const int stride = juce::jmax (1, proc.engine.motionBars / 8);
    juce::uint64 key = 14695981039346656037ull + (juce::uint64) (a.getX() + a.getWidth() * 4096) + ((juce::uint64) (scaleOf (g) * 1000) << 32);
    for (int k = 0; k < xySlots; ++k) if (k == slot || proc.xyEffect (k) < 0) key = digest (proc.engine.motion[(size_t) k], n, key * 31 + (juce::uint64) k + 1);
    auto& trail = trails[(size_t) slot];
    if (key != trailsKey[(size_t) slot])           // 記録した動き。1つだけ出しているときは、もう片方の記録も薄く重ねる
    {
        trailsKey[(size_t) slot] = key;
        trail.clear();
        for (int k = 0; k < xySlots; ++k)
        {
            if (k != slot && proc.xyEffect (k) >= 0) continue;
            juce::Path line;
            int was = -1;
            auto finish = [&] { if (was >= 0 && ! line.isEmpty()) trail.push_back ({ outline (line, 1.6f, scaleOf (g)), was }); line.clear(); };
            for (int i = 0; i < n; i += stride)
            {
                const auto p = unpackXy (proc.engine.motion[(size_t) k][(size_t) i]);
                if (p.type != was) { finish(); was = p.type; if (was >= 0) line.startNewSubPath (at (p)); }
                else if (was >= 0) line.lineTo (at (p));
            }
            finish();
        }
    }
    for (auto& t : trail) { g.setColour (xyColour (t.type).withAlpha (muted ? 0.15f : t.type == type ? 0.55f : 0.25f)); g.fillPath (t.line); }
    g.setColour (cDim);
    g.setFont (font (14.0f));
    g.drawText (xyAxisX[type], juce::Rectangle<float> (a.getX(), a.getBottom() - 24, a.getWidth(), 18), juce::Justification::centred);
    g.saveState();
    const float side = a.getX() + 16.0f;
    g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, side, a.getCentreY()));
    g.drawText (xyAxisY[type], juce::Rectangle<float> (side - 80, a.getCentreY() - 9, 160, 18), juce::Justification::centred);
    g.restoreState();

    const auto now = unpackXy (shown[(size_t) slot]);
    if (now.type >= 0)
    {
        const auto p = at (now);
        const auto c = xyColour (now.type);
        g.setColour (c.withAlpha (0.35f));
        g.fillRect (p.x, a.getY(), 1.0f, a.getHeight());
        g.fillRect (a.getX(), p.y, a.getWidth(), 1.0f);
        g.setColour (c);
        g.fillEllipse (juce::Rectangle<float> (22, 22).withCentre (p));
        g.setColour (cText);
        g.drawEllipse (juce::Rectangle<float> (22, 22).withCentre (p), 1.5f);
    }
    g.setColour (now.type >= 0 ? cText : cDim);
    g.setFont (font (17.0f, true));
    g.drawText (now.type >= 0 ? juce::String (xyNames[now.type]) + "   " + xyDescribeX (now.type, now.x) + "   " + xyDescribeY (now.type, now.y) : juce::String (xyNames[type]),
                juce::Rectangle<float> (a.getX() + 34, a.getY() + 10, a.getWidth() - 40, 22), juce::Justification::centredLeft);
    g.restoreState();
}

// 記録した動きのタイムライン。目盛りは小節と拍。段は左右のエフェクトで、中の線は上下の動き
void XyPad::paintTimeline (juce::Graphics& g)
{
    const auto all = getLocalBounds().removeFromBottom (timeline).toFloat();
    const int bars = proc.engine.motionBars, n = bars * motionPerBar, beats = juce::jmax (1, proc.beatsPerBar.load());
    const bool muted = proc.params.getRawParameterValue ("xy_mute")->load() > 0.5f;
    const float w = all.getWidth(), top = all.getY() + rulerH;
    const int stride = juce::jmax (1, bars / 8);
    if (! g.clipRegionIntersects (all.getSmallestIntegerContainer())) return;
    paintRuler (g, all, bars, beats);
    juce::uint64 key = 14695981039346656037ull + (juce::uint64) bars + ((juce::uint64) getWidth() << 16) + ((juce::uint64) (scaleOf (g) * 1000) << 32);
    for (auto& track : proc.engine.motion) key = digest (track, n, key);
    if (key != blocksKey)
    {
        blocksKey = key;
        blocks.clear();
        for (size_t k = 0; k < xySlots; ++k) { used[k] = false; for (int i = 0; i < n && ! used[k]; ++i) used[k] = proc.engine.motion[k][(size_t) i] != 0; }
        const bool two = used[1] && used[0];       // 片方だけなら、1段を大きく使う
        const float row = (all.getBottom() - top) / (two ? 2.0f : 1.0f);
        for (int k = 0; k < xySlots; ++k)
        {
            const float y = top + (two ? row * k : 0.0f);
            for (int i = 0; i < n;)
            {
                const int type = unpackXy (proc.engine.motion[(size_t) k][(size_t) i]).type, from = i;
                juce::Path line;
                for (; i < n; ++i)
                {
                    const auto p = unpackXy (proc.engine.motion[(size_t) k][(size_t) i]);
                    if (p.type != type && i > from) break;
                    const juce::Point<float> at (w * (i + 0.5f) / n, y + 4.0f + (1.0f - p.y) * (row - 8.0f));
                    if (i == from) line.startNewSubPath (at); else if (i % stride == 0) line.lineTo (at);
                }
                if (type >= 0) blocks.push_back ({ { w * from / n, y + 1.0f, w * (i - from) / n, row - 2.0f }, type, outline (line, 1.4f, scaleOf (g)) });
            }
        }
    }
    for (auto& b : blocks)
    {
        const auto c = xyColour (b.type).withMultipliedAlpha (muted ? 0.4f : 1.0f);
        g.setColour (c.withMultipliedAlpha (0.38f));
        g.fillRoundedRectangle (b.box, 3.0f);
        g.setColour (c);
        g.fillRect (b.box.withWidth (juce::jmin (3.0f, b.box.getWidth())));
        g.fillPath (b.line);
        g.setColour (muted ? cDim : cText);
        g.setFont (font (14.0f));
        if (b.box.getWidth() > 46.0f) g.drawText (xyNames[b.type], b.box.withTrimmedLeft (8), juce::Justification::centredLeft);
    }
    if (! used[0] && ! used[1])
    {
        g.setColour (cDim);
        g.setFont (font (15.0f));
        g.drawText (proc.engine.recording ? "Move on the pad to record" : "Press Rec, then move on the pad. Your moves appear here", all.withTop (top), juce::Justification::centred);
    }
    paintPlayhead (g, all, playing, proc.engine.recording);
}

void XyPad::paint (juce::Graphics& g)
{
    g.fillAll (cChrome);
    if (proc.xyEffect (0) < 0 && proc.xyEffect (1) < 0)     // まだ選んでいない。左と右の場所だけ見せる
    {
        auto left = getLocalBounds().withTrimmedBottom (timeline + 2).toFloat();
        const auto right = left.removeFromRight (left.getWidth() * 0.5f - 2);
        g.setColour (cDisplay);
        g.fillRect (left.withTrimmedRight (4));
        g.fillRect (right);
        g.setColour (cLineHi);
        g.setFont (font (40.0f, true));
        g.drawText ("1", left, juce::Justification::centred);
        g.drawText ("2", right, juce::Justification::centred);
    }
    for (int k = 0; k < xySlots; ++k) paintPane (g, k);
    paintTimeline (g);
}

//==============================================================================
void KizamiEditor::Body::paint (juce::Graphics& g)
{
    g.fillAll (cChrome);
    g.setColour (juce::Colour (0xff191b1f));
    g.fillRect (0, 0, W, 42);

    g.setColour (cText);
    g.setFont (font (20.0f, true));
    g.drawImageWithin (logo, 12, 8, 26, 26, juce::RectanglePlacement::centred);
    g.setColour (cText);
    g.drawText ("Kizami", 46, 0, 70, 42, juce::Justification::centredLeft);
    g.setFont (fontFor (title, 16.0f));
    g.drawText (title, 190, 0, 318, 42, juce::Justification::centredLeft, true);

    auto text = [&] (const juce::String& t, int x, int y, int w, juce::Justification j, juce::Colour c, float size = 14.0f, bool bold = false)
    {
        g.setColour (c);
        g.setFont (font (size, bold));
        g.drawText (t, x, y, w, 20, j, true);
    };
    const auto L = juce::Justification::centredLeft, C = juce::Justification::centred;
    text ("Select", 14, 47, 60, L, cText, 15.0f, true);
    text (hint, 78, 47, 700, L, cDim);
    text (gridHint, xy ? 252 : mix ? 188 : padHint ? 216 : 334, xy || mix ? 189 : 326, 300, L, cDim);

    if (xy || mix) return;                                // XY ページには、つまみもマス目もない
    static const char* sampleNames[] = { "PITCH", "GATE", "PUMP", "DRIVE", "REVERB" };
    static const char* drumLabels[] = { "TUNE", "DECAY", "PUMP", "DRIVE", "REVERB" };
    const auto* names = layer == 1 ? drumLabels : sampleNames;
    for (int i = 0; i < 5; ++i)
        text (names[i], 362 + i * 86, 601, 86, C, cDim);
    text ("HIGH PASS", 14, 601, 70, L, cDim);
    text (high, 86, 601, 80, L, cText, 15.0f);
    text ("LOW PASS", 204, 601, 62, L, cDim);
    text (low, 266, 601, 80, juce::Justification::centredRight, cText, 15.0f);
    text ("FINE TUNE", 806, 601, 160, L, cDim);
    text ("OUTPUT", 806, 669, 160, L, cDim);
}

void KizamiEditor::Body::paintOverChildren (juce::Graphics& g)
{
    if (dragOver) { g.setColour (cAccent); g.drawRect (getLocalBounds(), 2); }
}

KizamiEditor::KizamiEditor (KizamiProcessor& p)
    : AudioProcessorEditor (p), proc (p), overview (p), sliceView (p), grid (p), tabs (p), drumGrid (p), drumView (p), bassView (p), pads (p), filter (p), xyPad (p), mixView (p), padTimeline (p), exportPanel (p)
{
    setLookAndFeel (&look);
    addAndMakeVisible (body);
    body.logo = juce::ImageCache::getFromMemory (BinaryData::icon512_png, BinaryData::icon512_pngSize);
    for (auto* c : std::initializer_list<juce::Component*> { &overview, &sliceView, &grid, &tabs, &filter, &bpm, &slicesBox, &barsBox, &stepsBox,
                                                            &open, &about, &exportButton, &play, &zoomIn, &zoomOut, &even, &snap, &shuffle, &undo, &redo, &clear, &mute, &fine, &output,
                                                            &drumGrid, &drumView, &bassView, &bassBox, &keyBox, &allNotes, &sampleTab, &sample2Tab, &bassTab, &drumTab, &soundButton, &loadButton, &linkButton,
                                                            &pads, &stepsTab, &padsTab, &xyTab, &mixTab, &xyPad, &mixView, &padTimeline, &rec, &click, &hold, &xyHold })
        body.addAndMakeVisible (c);

    // 自分の範囲をすべて塗る部品。後ろの画面まで描き直さずに済む
    for (auto* c : std::initializer_list<juce::Component*> { &body, &overview, &sliceView, &grid, &drumGrid, &drumView, &bassView, &pads, &filter, &xyPad, &mixView, &padTimeline }) c->setOpaque (true);

    auto setup = [] (juce::TextButton& b, const char* text, const char* tip, std::function<void()> f)
    {
        b.setButtonText (text);
        b.setTooltip (tip);
        b.setWantsKeyboardFocus (false);
        b.onClick = std::move (f);
    };
    setup (open, "Open", "Choose an audio file", [this] { chooseFile(); });
    setup (about, "About", "Version and licences", [this] { aboutPanel.setVisible (true); });
    setup (exportButton, "Export", "Save the loop as WAV or MP3", [this] { exportPanel.open(); });
    setup (play, "", proc.isStandalone() ? "Play or stop (space bar)" : "Play the pattern while the host is stopped", [this] { togglePlay(); });
    setup (zoomOut, "-", "Zoom out", [this] { overview.zoomButton (2.0); });
    setup (zoomIn, "+", "Zoom in on the selection", [this] { overview.zoomButton (0.5); });
    setup (even, "Even", "Space the cuts evenly", [this] { proc.evenSlices(); refresh(); });
    setup (snap, "Snap to attacks", "Move each cut to the strongest attack nearby", [this] { proc.snapToOnsets(); refresh(); });
    setup (shuffle, "Shuffle", "Suggest a new pattern", [this] { if (proc.layer == drumLayer) proc.shuffleDrums(); else proc.shuffle (proc.layer); refresh(); });
    setup (undo, "Undo", "Take back the last change", [this] { proc.undoSteps(); refresh(); });
    setup (redo, "Redo", "Do it again after Undo", [this] { proc.redoSteps(); refresh(); });
    setup (clear, "Clear", "Empty the pattern", [this] { if (proc.mixView) proc.clearMix(); else if (proc.xyView) proc.clearMotion(); else if (proc.layer == drumLayer) proc.clearDrums(); else proc.clearSteps (proc.layer); refresh(); });
    setup (mute, "MUTE", "Silence this layer's pattern. MIDI notes still play", nullptr);
    mute.setClickingTogglesState (true);
    mute.setColour (juce::TextButton::buttonColourId, cControl);
    mute.setColour (juce::TextButton::buttonOnColourId, cMute);
    mute.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    play.setColour (juce::TextButton::buttonColourId, cControl);
    play.setColour (juce::TextButton::buttonOnColourId, cAccent);
    play.setColour (juce::TextButton::textColourOnId, cDisplay);
    mute.onStateChange = [this] { grid.repaint(); drumGrid.repaint(); };
    setup (sampleTab, "Sample", "Chop a recording", [this] { proc.xyView = proc.mixView = false; setLayer (sampleLayer); });
    setup (sample2Tab, "Sample2", "Chop another recording and lay it on top", [this] { proc.xyView = proc.mixView = false; setLayer (sample2Layer); });
    setup (bassTab, "Bass", "Write a bass line. It has its own effects", [this] { proc.xyView = proc.mixView = false; setLayer (bassLayer); });
    setup (allNotes, "All notes", "Show all twelve notes instead of the notes in the key", [this] { auto b = proc.getBass(); b.allNotes = allNotes.getToggleState(); proc.setBass (b); refresh(); });
    allNotes.setClickingTogglesState (true);
    allNotes.setColour (juce::TextButton::buttonOnColourId, cAccent);
    allNotes.setColour (juce::TextButton::textColourOnId, cDisplay);
    setup (drumTab, "Drums", "Program a rhythm. It has its own effects", [this] { proc.xyView = proc.mixView = false; setLayer (drumLayer); });
    setup (soundButton, "", "Choose a sound for the selected row", [this] { showSoundMenu(); });
    setup (loadButton, "Load sample...", "Use your own sound. You can also drop a file on a row", [this] { chooseDrumFile(); });
    soundButton.setColour (juce::TextButton::buttonColourId, cControl);
    soundButton.getProperties().set ("menu", true);
    drumView.sendLookAndFeelChange();
    setup (linkButton, "Link", "Drag across steps to hold one long note, or click a step to join it to the one before. Shift + drag does the same", [this] { proc.linkMode = linkButton.getToggleState(); });
    linkButton.setClickingTogglesState (true);
    linkButton.setToggleState (proc.linkMode, juce::dontSendNotification);
    linkButton.setColour (juce::TextButton::buttonOnColourId, cAccent);
    linkButton.setColour (juce::TextButton::textColourOnId, cDisplay);
    setup (stepsTab, "Pattern", "Place notes on the grid", [this] { setView (false, false); });
    setup (padsTab, "Pads", "Play the sounds by hand", [this] { setView (true, false); });
    setup (xyTab, "FX", "Effects for the whole mix, played on a large pad", [this] { setView (proc.padView, ! proc.xyView); });
    setup (mixTab, "MIX", "Level and mute of every layer", [this] { setView (proc.padView, false, ! proc.mixView); });      // もう一度押すと、元のページに戻る
    setup (xyHold, "Hold", "Keep the effect on after you let go. Shift does the same while it is down", [this] { proc.xyHold = ! proc.xyHold; if (! proc.xyHold) for (int k = 0; k < xySlots; ++k) xyPad.set (k, "on", 0.0f); updateView(); });
    setup (rec, "Rec", "Record what you play into the pattern. Undo removes the whole take", [this] { proc.setRecording (! proc.engine.recording); updateView(); });
    setup (click, "Click", "Play each sound to its end, from pads and MIDI", [this] { pads.releaseAll(); proc.engine.holdMode = false; updateView(); });
    setup (hold, "Hold", "Play only while the pad or MIDI key is held down", [this] { pads.releaseAll(); proc.engine.holdMode = true; updateView(); });
    for (auto* b : { &sampleTab, &sample2Tab, &bassTab, &drumTab, &stepsTab, &padsTab, &xyTab, &mixTab, &click, &hold, &xyHold })
    {
        const bool view = b == &stepsTab || b == &padsTab || b == &xyTab;            // レイヤーは琥珀色、画面の種類は白で区別する
        b->setColour (juce::TextButton::buttonColourId, cControl);
        b->setColour (juce::TextButton::buttonOnColourId, view ? cText : cAccent);
        b->setColour (juce::TextButton::textColourOffId, cDim);
        b->setColour (juce::TextButton::textColourOnId, cDisplay);
        if (b != &click && b != &hold && b != &xyHold && b != &xyTab && b != &mixTab) b->getProperties().set ("big", true);
    }
    for (int i = 0; i < numXy; ++i)
    {
        auto& b = xyButtons[(size_t) i];
        static const char* const tips[] = { "Left closes the low pass, right opens the high pass", "Chop the mix in time with the beat", "Repeat the last moment", "Put the mix in a large space", "Echo in time with the beat", "Sweeping comb filter", "Lower the sample rate and the bits" };
        setup (b, xyNames[i], tips[i], [this, i] { chooseXy (i); });
        b.setColour (juce::TextButton::buttonColourId, cControl);
        b.setColour (juce::TextButton::buttonOnColourId, sliceColour (i, numXy));
        b.setColour (juce::TextButton::textColourOffId, cDim);
        b.setColour (juce::TextButton::textColourOnId, cDisplay);
        b.setBounds (14 + i * 136, 221, 134, 34);
        body.addAndMakeVisible (b);
    }
    drumGrid.onMenu = [this] (int row) { drumGrid.selected = row; refresh(); showSoundMenu (true); };
    grid.onMenu = [this] (int row) { showSliceMenu (row); };
    pads.onMenu = [this] (int row) { if (proc.layer == drumLayer) drumGrid.onMenu (row); else if (proc.layer != bassLayer) showSliceMenu (row); };
    rec.getProperties().set ("dot", true);
    rec.setColour (juce::TextButton::buttonColourId, cControl);
    rec.setColour (juce::TextButton::buttonOnColourId, cMute);
    rec.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    drumGrid.onSelect = [this] { refresh(); };

    auto fill = [] (juce::ComboBox& b, std::initializer_list<int> values, const char* one, const char* many, const char* tip)
    {
        for (int v : values) b.addItem (juce::String (v) + (v == 1 ? one : many), v);
        b.setTooltip (tip);
        b.setWantsKeyboardFocus (false);
    };
    fill (slicesBox, { 2, 4, 6, 8, 12, 16, 24, 32 }, "", " slices", "How many pieces to cut the selection into");
    barsBox.setWantsKeyboardFocus (false);
    fillBars();
    fill (stepsBox, { 4, 6, 8, 12, 16, 24, 32 }, "", " steps per bar", "Steps in one bar of this layer. In 4/4, choose 6, 12 or 24 for triplets");
    for (int i = 0; i < numBassSounds; ++i) bassBox.addItem (bassNames[i], i + 1);
    bassBox.setTooltip ("Choose the bass sound. With Acid, a linked note slides into the note right after it");
    for (int i = 0; i < 12; ++i)
        keyBox.addItem (KizamiProcessor::keyName (i), i + 1);
    keyBox.setTooltip ("Key of the bass line. Changing it moves the notes with it");
    for (auto* b : { &bassBox, &keyBox })
    {
        b->setWantsKeyboardFocus (false);
        b->onChange = [this]
        {
            auto s = proc.getBass();
            s.sound = bassBox.getSelectedId() - 1;
            s.root = keyBox.getSelectedId() - 1;
            proc.setBass (s);
            refresh();
        };
    }
    slicesBox.onChange = [this] { proc.setNumSlices (slicesBox.getSelectedId()); refresh(); };
    barsBox.onChange   = [this] { if (barsBox.getSelectedId() == 0) return; if (proc.mixView) proc.setMixBars (barsBox.getSelectedId()); else if (proc.xyView) proc.setMotionBars (barsBox.getSelectedId()); else proc.setBars (proc.layer, barsBox.getSelectedId()); refresh(); };
    stepsBox.onChange  = [this] { proc.setStepsPerBar (proc.layer, stepsBox.getSelectedId()); refresh(); };
    tabs.setTooltip ("Choose the bar to edit");
    tabs.onChange = [this] { refresh(); };
    filter.setTooltip ("Drag the left point for HIGH PASS, the right point for LOW PASS. Double-click to turn off");

    bpm.setFont (font (16.0f));
    bpm.setJustificationType (juce::Justification::centredRight);
    if (proc.isStandalone())
    {
        bpm.setEditable (true);
        bpm.setTooltip ("Click to type a tempo (40 to 220)");
        bpm.onTextChange = [this]
        {
            const double v = bpm.getText().getDoubleValue();
            if (v > 0) proc.ownBpm = juce::jlimit (40.0, 220.0, v);
            bpm.setText (juce::String (proc.ownBpm.load(), 1) + " BPM", juce::dontSendNotification);
        };
    }

    for (auto& k : knobs)
    {
        auto& s = k.slider;
        body.addAndMakeVisible (s);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 20);
        s.sendLookAndFeelChange();
        s.setWantsKeyboardFocus (false);
    }
    for (auto* s : { &fine, &output })
    {
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 20);
        s->setDoubleClickReturnValue (true, 0.0);
        s->setWantsKeyboardFocus (false);
    }

    body.setSize (W, H);
    open.setBounds (118, 8, 62, 26);
    about.setBounds (516, 8, 58, 26);
    exportButton.setBounds (580, 8, 70, 26);
    body.addChildComponent (exportPanel);         // いちばん手前に重ねる
    exportPanel.setBounds (0, 0, W, H);
    body.addChildComponent (aboutPanel);
    aboutPanel.setBounds (0, 0, W, H);
    bpm.setBounds (756, 8, 98, 26);
    play.setBounds (868, 8, 98, 26);
    zoomOut.setBounds (910, 45, 26, 24);
    zoomIn.setBounds (940, 45, 26, 24);
    overview.setBounds (0, 72, W, 62);
    // 大きな切り替え: 左がレイヤー、右が Pattern / Pads
    { int x = 14; for (auto* b : { &sampleTab, &drumTab, &sample2Tab, &bassTab }) { const int w = b == &sample2Tab || b == &bassTab ? 84 : 140; b->setBounds (x, 141, w, 38); x += w + 2; } }
    for (auto* b : { &sample2Tab, &bassTab }) b->getProperties().set ("small", true);
    stepsTab.setBounds (604, 141, 180, 38);
    padsTab.setBounds (786, 141, 180, 38);
    xyTab.setBounds (656, 8, 44, 26);
    mixTab.setBounds (704, 8, 46, 26);
    mixView.setBounds (0, 217, W, H - 217);
    padTimeline.setBounds (0, 217, W, 102);
    mute.onClick = [this] { if (! proc.xyView) proc.touchMix (proc.layer, mixMute); };
    output.onDragStart = [this] { proc.engine.mixHeld[(size_t) proc.layer.load()] = mixFader; };
    output.onDragEnd = [this] { for (auto& h : proc.engine.mixHeld) h = 0; };
    xyPad.setBounds (0, 262, W, H - 262);
    xyHold.setBounds (86, 187, 58, 24);
    slicesBox.setBounds (14, 187, 96, 24);
    even.setBounds (120, 187, 52, 24);
    snap.setBounds (176, 187, 112, 24);
    bassBox.setBounds (14, 187, 96, 24);
    keyBox.setBounds (120, 187, 164, 24);
    allNotes.setBounds (292, 187, 84, 24);
    bassView.setBounds (0, 217, W, 102);
    soundButton.setBounds (14, 187, 190, 24);
    loadButton.setBounds (212, 187, 112, 24);
    shuffle.setBounds (628, 187, 68, 24);
    undo.setBounds (700, 187, 54, 24);
    redo.setBounds (758, 187, 54, 24);
    clear.setBounds (816, 187, 54, 24);
    mute.setBounds (888, 187, 78, 24);
    sliceView.setBounds (0, 217, W, 102);
    drumView.setBounds (0, 217, W, 102);
    stepsBox.setBounds (120, 324, 142, 24);
    linkButton.setBounds (272, 324, 52, 24);
    tabs.setBounds (640, 324, 328, 24);
    click.setBounds (86, 324, 58, 24);
    hold.setBounds (144, 324, 58, 24);
    grid.setBounds (0, 353, W, 236);
    drumGrid.setBounds (0, 353, W, 236);
    pads.setBounds (0, 353, W, 236);
    filter.setBounds (14, 623, 332, 124);
    for (int i = 0; i < 5; ++i) knobs[(size_t) i].slider.setBounds (363 + i * 86, 625, 84, 112);
    fine.setBounds (800, 623, 170, 24);
    output.setBounds (800, 691, 170, 24);

    setWantsKeyboardFocus (proc.isStandalone());
    if (proc.isStandalone())                       // 窓枠と音声設定の画面も同じ色に揃える
        if (auto* v4 = dynamic_cast<juce::LookAndFeel_V4*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
            v4->setColourScheme ({ juce::Colour (0xff191b1f), cControl, cControl, cLineHi, cText, cLineHi, cText, cLineHi, cText });
    setResizable (true, true);
    setResizeLimits (W / 2, H / 2, W * 2, H * 2);
    getConstrainer()->setFixedAspectRatio ((double) W / H);
    double fits = 1.0;
    if (proc.isStandalone())                       // 画面に収まらないときは、縮めて開く
        if (const auto* screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            fits = juce::jlimit (0.5, 1.0, juce::jmin ((screen->userArea.getHeight() - 40) / (double) H, (screen->userArea.getWidth() - 10) / (double) W));
    setSize (juce::roundToInt (W * fits), juce::roundToInt (H * fits));

    proc.addChangeListener (this);
    setLayer (proc.layer);
    timerCallback();
    startTimerHz (30);
}

void KeepOnScreen::attach (juce::ResizableWindow* w)
{
    if (w == window.getComponent()) return;
    detach();
    if (w == nullptr) return;
    window = w;
    inner = w->getConstrainer();
    w->setConstrainer (this);
}

void KeepOnScreen::detach()
{
    if (window != nullptr && window->getConstrainer() == this) window->setConstrainer (inner);
    window = nullptr;
    inner = nullptr;
}

void KeepOnScreen::checkBounds (juce::Rectangle<int>& b, const juce::Rectangle<int>& previous, const juce::Rectangle<int>& limits, bool top, bool left, bool bottom, bool right)
{
    if (inner != nullptr) inner->checkBounds (b, previous, limits, top, left, bottom, right);
    if (top || left || bottom || right) return;
    constexpr int bar = 40, side = 160;            // 必ず残す、タイトルバーの高さと幅
    b.setY (juce::jlimit (limits.getY(), juce::jmax (limits.getY(), limits.getBottom() - bar), b.getY()));
    b.setX (juce::jlimit (limits.getX() + side - b.getWidth(), juce::jmax (limits.getX(), limits.getRight() - side), b.getX()));
}

void KizamiEditor::parentHierarchyChanged()
{
    juce::AudioProcessorEditor::parentHierarchyChanged();
    if (! proc.isStandalone()) return;
    auto* w = findParentComponentOfClass<juce::ResizableWindow>();
    if (w == nullptr) { keepOnScreen.detach(); return; }
    // ウィンドウを組み立てている途中で付けると、いちばん小さい大きさにされてしまう。できあがってから付ける
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<KizamiEditor> (this)]
    {
        if (safe != nullptr) safe->keepOnScreen.attach (safe->findParentComponentOfClass<juce::ResizableWindow>());
    });
}

KizamiEditor::~KizamiEditor()
{
    proc.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void KizamiEditor::resized() { body.setTransform (juce::AffineTransform::scale ((float) getWidth() / W)); }

void KizamiEditor::setLayer (int layer)
{
    proc.layer = layer;
    body.layer = layer;
    const bool drums = layer == drumLayer, bass = layer == bassLayer;
    // 下のつまみを、選んだレイヤーのエフェクトにつなぎ替える
    using APVTS = juce::AudioProcessorValueTreeState;
    const juce::String pre = KizamiProcessor::prefix[layer];
    static const char* ids[] = { "pitch", "gate", "pump", "drive", "reverb" };
    static const char* tips[3][5] = { { "Speed up or slow down, like a record", "Shorten each slice", "Duck the volume on every beat", "Compress and distort", "Add space. Turning up also lengthens the tail" },
                                      { "Move the whole bass line up or down", "Shorten each note", "Duck the volume on every beat", "Compress and distort", "Add space. Turning up also lengthens the tail" },
                                      { "Pitch of all drums", "Shorten all drums", "Duck the volume on every beat", "Compress and distort", "Add space. Turning up also lengthens the tail" } };
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& s = knobs[i].slider;
        knobs[i].att = nullptr;
        knobs[i].att = std::make_unique<APVTS::SliderAttachment> (proc.params, pre + ids[i], s);
        s.setTooltip (tips[drums ? 2 : bass ? 1 : 0][i]);
        s.setDoubleClickReturnValue (true, i == 1 ? 1.0 : 0.0);
        if (i == 0)
            s.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)) + " st"; };
        else
        {
            s.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100)) + "%"; };
            s.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() / 100.0; };
        }
        s.updateText();
        s.repaint();
    }
    fineAtt = nullptr; outAtt = nullptr;
    fineAtt = std::make_unique<APVTS::SliderAttachment> (proc.params, pre + "fine", fine);
    outAtt  = std::make_unique<APVTS::SliderAttachment> (proc.params, pre + "volume", output);
    fine.textFromValueFunction   = [] (double v) { return juce::String (juce::roundToInt (v)) + " ct"; };
    output.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
    fine.updateText();
    output.updateText();
    filter.setLayer (layer);
    updateView();
}

void KizamiEditor::fillBars()
{
    barsBox.clear (juce::dontSendNotification);
    for (int v : { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32 })
        if (v <= maxBars || longBars) barsBox.addItem (juce::String (v) + (v == 1 ? " bar" : " bars"), v);
}

void KizamiEditor::setView (bool padsOn, bool xyOn, bool mixOn)
{
    proc.padView = padsOn;
    proc.xyView = xyOn;
    proc.mixView = mixOn;
    updateView();
}

// 1つなら全面、2つなら左右。選んであるものを押すと外れ (両方外すと、次は左から埋まる)、3つめを押すと先に選んだほうと入れ替わる
void KizamiEditor::chooseXy (int effect)
{
    const int a = proc.xyEffect (0), b = proc.xyEffect (1), chosen = a == effect ? 0 : b == effect ? 1 : -1;
    if (chosen >= 0)
    {
        xyPad.set (chosen, "on", 0.0f);
        xyPad.set (chosen, "effect", (float) numXy);
        newerSlot = 1 - chosen;
    }
    else
    {
        newerSlot = a < 0 ? 0 : b < 0 ? 1 : 1 - newerSlot;
        xyPad.set (newerSlot, "effect", (float) effect);
    }
    updateView();
}

void KizamiEditor::updateView()
{
    using C = std::initializer_list<juce::Component*>;
    const int layer = proc.layer;
    const bool xy = proc.xyView, mix = proc.mixView, whole = xy || mix, p = proc.padView && ! whole, steps = ! p && ! whole, drums = layer == drumLayer, bass = layer == bassLayer;
    if (! p) pads.releaseAll();
    if (! xy) xyPad.release();
    if (! mix) mixView.release();
    if (steps || body.xy != xy || body.mix != mix) proc.setRecording (false);
    body.xy = xy;
    body.mix = mix;
    if (longBars != whole) { longBars = whole; fillBars(); }
    const bool timeline = p && proc.engine.recording;      // パッドの録音中は、波形の場所にタイムラインを出す
    sampleTab.setToggleState (! whole && layer == sampleLayer, juce::dontSendNotification);
    sample2Tab.setToggleState (! whole && layer == sample2Layer, juce::dontSendNotification);
    bassTab.setToggleState (! whole && bass, juce::dontSendNotification);
    drumTab.setToggleState (! whole && drums, juce::dontSendNotification);
    for (auto* c : C { &slicesBox, &even, &snap }) c->setVisible (! whole && ! drums && ! bass);
    for (auto* c : C { &bassBox, &keyBox, &allNotes }) c->setVisible (! whole && bass);
    for (auto* c : C { &soundButton, &loadButton }) c->setVisible (! whole && drums);
    sliceView.setVisible (! whole && ! timeline && ! drums && ! bass);
    bassView.setVisible (! whole && ! timeline && bass);
    drumView.setVisible (! whole && ! timeline && drums);
    padTimeline.setVisible (timeline);
    mixView.setVisible (mix);
    mute.setVisible (! mix);
    grid.setVisible (steps && ! drums);
    drumGrid.setVisible (steps && drums);
    pads.setVisible (p);
    for (auto* c : C { &stepsBox, &linkButton, &tabs }) c->setVisible (steps);
    barsBox.setVisible (! p);
    rec.setVisible (! steps);
    for (auto* c : C { &click, &hold }) c->setVisible (p);
    for (auto* c : C { &shuffle, &filter, &fine, &output }) c->setVisible (! whole);
    for (auto& k : knobs) k.slider.setVisible (! whole);
    for (auto* c : C { &xyPad, &xyHold }) c->setVisible (xy);
    for (int i = 0; i < numXy; ++i)
    {
        xyButtons[(size_t) i].setVisible (xy);
        xyButtons[(size_t) i].setToggleState (proc.xyEffect (0) == i || proc.xyEffect (1) == i, juce::dontSendNotification);
    }
    barsBox.setBounds (xy ? 152 : mix ? 86 : 14, whole ? 187 : 324, 92, 24);
    barsBox.setTooltip (whole ? "Length of the timeline. New bars repeat the recorded moves" : "Length of this layer. New bars repeat the current pattern");
    rec.setBounds (14, whole ? 187 : 324, 64, 24);
    rec.setTooltip (mix ? "Record fader and mute moves. Each one is written from where you touch it to the end of the timeline" : xy ? "Record your moves into the loop. Undo removes the whole take" : "Record what you play into the pattern. Undo removes the whole take");
    mute.setTooltip (xy ? "Silence the recorded motion" : "Silence this layer's pattern. MIDI notes still play");
    muteAtt = nullptr;
    muteAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.params, xy ? juce::String ("xy_mute") : KizamiProcessor::prefix[layer] + juce::String ("mute"), mute);
    stepsTab.setToggleState (steps, juce::dontSendNotification);
    padsTab.setToggleState (p, juce::dontSendNotification);
    xyTab.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffdde3ff));
    xyTab.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff46548f));     // ほかのボタンと見分けがつく青
    xyTab.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffa3b2f2));
    xyTab.setToggleState (xy, juce::dontSendNotification);
    mixTab.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd9f2ec));
    mixTab.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2f6a61));
    mixTab.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8ed3c5));
    mixTab.setToggleState (mix, juce::dontSendNotification);
    xyHold.setToggleState (proc.xyHold, juce::dontSendNotification);
    click.setToggleState (! proc.engine.holdMode, juce::dontSendNotification);
    hold.setToggleState (proc.engine.holdMode, juce::dontSendNotification);
    refresh();
}

void KizamiEditor::showSliceMenu (int slice)
{
    const auto v = proc.getView();
    if (v.clip == nullptr || ! juce::isPositiveAndBelow (slice, v.numSlices)) return;
    const bool gone = v.removed[(size_t) slice];
    juce::PopupMenu m;
    m.setLookAndFeel (&look);
    m.addItem (1, (gone ? "Bring back slice " : "Remove slice ") + juce::String (slice + 1));
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                     [safe = juce::Component::SafePointer<KizamiEditor> (this), slice, gone] (int id)
                     {
                         if (safe == nullptr || id == 0) return;
                         safe->proc.setSliceRemoved (slice, ! gone);
                         safe->refresh();
                     });
}

void KizamiEditor::showSoundMenu (bool atMouse)
{
    const auto v = proc.getView();
    const int track = drumGrid.selected;
    juce::PopupMenu m, slices;
    m.setLookAndFeel (&look);
    slices.setLookAndFeel (&look);
    if (atMouse && v.drums[(size_t) track].clip != nullptr)
    {
        m.addItem (300, "Remove " + v.drums[(size_t) track].name);
        m.addSeparator();
    }
    for (int i = 0; i < numSounds; ++i) m.addItem (1 + i, drumNames[i], true, v.drums[(size_t) track].builtIn == i);
    for (int i = 0; i < v.numSlices; ++i) slices.addItem (200 + i, "Slice " + juce::String (i + 1));
    m.addSeparator();
    m.addSubMenu ("From the sample layer", slices, v.clip != nullptr);
    m.addItem (100, "Load sample...");
    m.showMenuAsync (atMouse ? juce::PopupMenu::Options().withMousePosition() : juce::PopupMenu::Options().withTargetComponent (soundButton),
                     [safe = juce::Component::SafePointer<KizamiEditor> (this), track] (int id)
                     {
                         if (safe == nullptr || id == 0) return;
                         auto& p = safe->proc;
                         if (id == 300) { p.removeDrum (track); safe->refresh(); return; }
                         if (id == 100) { safe->chooseDrumFile(); return; }
                         if (id >= 200) p.setDrumFromSlice (track, id - 200); else p.setDrumBuiltIn (track, id - 1);
                         if (! p.preview && ! p.hostPlaying) p.engine.auditionDrum = track;
                         safe->refresh();
                     });
}

void KizamiEditor::chooseDrumFile()
{
    const int track = drumGrid.selected;
    chooser = std::make_unique<juce::FileChooser> ("Load sample", juce::File(), proc.formats.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, track] (const juce::FileChooser& c) { if (c.getResult().existsAsFile()) proc.loadDrum (track, c.getResult()); });
}

void KizamiEditor::togglePlay()
{
    proc.preview = ! proc.preview;
    timerCallback();
}

bool KizamiEditor::keyStateChanged (bool)
{
    if (! proc.isStandalone() || ! proc.padView || proc.xyView || proc.mixView || bpm.isBeingEdited()) return false;
    pads.keys();
    return false;
}

bool KizamiEditor::keyPressed (const juce::KeyPress& k)
{
    if (! proc.isStandalone()) return false;       // Cubase の中では、Cubase 側のキー操作を優先する
    const auto cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
    if (k == juce::KeyPress ('z', cmd, 0))         { proc.undoSteps(); refresh(); return true; }
    if (k == juce::KeyPress ('z', cmd | shift, 0)) { proc.redoSteps(); refresh(); return true; }
    if (k != juce::KeyPress::spaceKey) return false;
    togglePlay();
    return true;
}

void KizamiEditor::filesDropped (const juce::StringArray& f, int, int y)
{
    body.dragOver = false;
    body.repaint();
    if (f.isEmpty()) return;
    y = y * W / juce::jmax (1, getWidth());
    if (proc.layer == drumLayer && ! proc.xyView && ! proc.mixView && y >= 132)               // ドラムの上に落としたら、その行の音にする
    {
        if (drumGrid.getBounds().getY() <= y && y < drumGrid.getBottom()) drumGrid.selected = drumGrid.trackAt (y - drumGrid.getY());
        proc.loadDrum (drumGrid.selected, juce::File (f[0]));
    }
    else proc.openFile (juce::File (f[0]));
}

void KizamiEditor::chooseFile()
{
    const auto v = proc.getView();
    chooser = std::make_unique<juce::FileChooser> ("Open audio file", v.file.getParentDirectory(), proc.formats.getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& c) { if (c.getResult().existsAsFile()) proc.openFile (c.getResult()); });
}

void KizamiEditor::refresh()
{
    const auto v = proc.getView();
    body.title = v.loading ? juce::String ("Loading...") : v.file == juce::File() ? juce::String() : v.file.getFileName();
    body.hint = v.error.isNotEmpty() ? v.error
              : v.clip == nullptr ? juce::String()
              : juce::String (v.length, 2) + " s     Drag to select. Scroll to zoom, Shift + scroll to move.";
    body.padHint = proc.padView;
    if (proc.xyView || proc.mixView) body.gridHint = proc.engine.recording ? "Undo removes the take" : "";
    else if (proc.padView) body.gridHint = proc.engine.recording ? "Undo removes the take" : proc.engine.holdMode ? "Sounds while held" : "";
    else body.gridHint = {};
    const bool has = v.clip != nullptr;
    even.setEnabled (has); snap.setEnabled (has);
    slicesBox.setSelectedId (v.numSlices, juce::dontSendNotification);
    barsBox.setSelectedId (proc.mixView ? proc.engine.mixBars.load() : proc.xyView ? proc.engine.motionBars.load() : proc.getBars (proc.layer), juce::dontSendNotification);
    stepsBox.setSelectedId (proc.getStepsPerBar (proc.layer), juce::dontSendNotification);
    tabs.selected = juce::jlimit (0, proc.getBars (proc.layer) - 1, tabs.selected);
    grid.bar = drumGrid.bar = tabs.selected;
    drumGrid.refresh();
    pads.refresh();
    rec.setToggleState (proc.engine.recording, juce::dontSendNotification);
    drumView.refresh (drumGrid.selected);
    soundButton.setButtonText (v.drums[(size_t) drumGrid.selected].name);
    undo.setEnabled (proc.canUndo());
    redo.setEnabled (proc.canRedo());
    tabs.repaint();
    overview.refresh();
    sliceView.refresh();
    grid.refresh();
    bassView.refresh();
    xyPad.repaint();
    mixView.repaint();
    padTimeline.repaint();
    const auto b = proc.getBass();
    bassBox.setSelectedId (b.sound + 1, juce::dontSendNotification);
    keyBox.setSelectedId (b.root + 1, juce::dontSendNotification);
    allNotes.setToggleState (b.allNotes, juce::dontSendNotification);
    body.repaint();
}

void KizamiEditor::timerCallback()
{
    sliceView.tick();
    grid.tick();
    drumGrid.tick();
    bassView.tick();
    pads.tick();
    xyPad.tick();
    mixView.tick();
    padTimeline.tick();
    if (proc.xyView) xyHold.setToggleState (proc.xyHold || xyPad.shiftDown(), juce::dontSendNotification);
    if (proc.xyView)                               // DAW のオートメーションで替わることもある
        for (int i = 0; i < numXy; ++i) xyButtons[(size_t) i].setToggleState (proc.xyEffect (0) == i || proc.xyEffect (1) == i, juce::dontSendNotification);
    if (proc.engine.recording && ! proc.preview && ! proc.hostPlaying) { proc.setRecording (false); updateView(); }   // 止めたら録音も終わる
    tabs.tick();
    filter.tick();
    exportPanel.tick();
    const bool host = proc.hostPlaying, pv = proc.preview;
    if (host && pv) proc.preview = false;          // Cubase の再生を優先
    if (const int state = host ? 2 : pv ? 1 : 0; state != playShown)
    {
        playShown = state;
        play.setToggleState (pv && ! host, juce::dontSendNotification);
        play.setButtonText (host ? "Synced" : pv ? "Stop" : proc.isStandalone() ? "Play" : "Preview");
    }
    const auto& knob = proc.params;
    const juce::String pre = KizamiProcessor::prefix[proc.layer];
    const float highNow = knob.getParameter (pre + "highpass")->getValue(), lowNow = knob.getParameter (pre + "filter")->getValue();
    if (highNow != highShown || lowNow != lowShown)
    {
        highShown = highNow;
        lowShown = lowNow;
        body.high = FilterView::describe (false, highNow);
        body.low = FilterView::describe (true, lowNow);
        body.repaint (0, 599, 410, 24);
    }
    if (const double now = proc.isStandalone() ? proc.ownBpm.load() : proc.shownBpm.load(); ! bpm.isBeingEdited() && now != bpmShown)
    {
        bpmShown = now;
        bpm.setText (juce::String (now, 1) + " BPM", juce::dontSendNotification);
    }

    // モニターの同期信号が届かない環境 (リモートデスクトップなど) でも画面を更新する
    // 選択メニューや説明の吹き出しは別の窓なので、まとめて更新する
    for (int i = juce::ComponentPeer::getNumPeers(); --i >= 0;)
        if (auto* peer = juce::ComponentPeer::getPeer (i)) peer->performAnyPendingRepaintsNow();
}
