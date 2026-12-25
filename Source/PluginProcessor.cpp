// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <lame.h>
#include <numeric>
#include <algorithm>

using namespace kizami;

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    using F = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const char* s) { return juce::ParameterID (s, 1); };
    l.add (std::make_unique<F> (pid ("pitch"),  "Pitch",  R (-12.0f, 12.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("fine"),   "Fine",   R (-100.0f, 100.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("gate"),   "Gate",   R (0.05f, 1.0f), 0.85f),
           std::make_unique<F> (pid ("filter"), "Low Pass",  R (0.0f, 1.0f), 1.0f),   // ID は 0.1 との互換のため変えない
           std::make_unique<F> (pid ("highpass"), "High Pass", R (0.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("pump"),   "Pump",   R (0.0f, 1.0f), 0.5f),
           std::make_unique<F> (pid ("drive"),  "Drive",  R (0.0f, 1.0f), 0.2f),
           std::make_unique<F> (pid ("reverb"), "Reverb", R (0.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("volume"), "Output", R (-36.0f, 12.0f, 0.1f), 0.0f),
           std::make_unique<juce::AudioParameterBool> (pid ("mute"), "Mute", false));

    // ドラムは別系統。同じ並びで、頭に d_ がつく
    l.add (std::make_unique<F> (pid ("d_pitch"),  "Drum Tune",   R (-12.0f, 12.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("d_fine"),   "Drum Fine",   R (-100.0f, 100.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("d_gate"),   "Drum Decay",  R (0.05f, 1.0f), 1.0f),
           std::make_unique<F> (pid ("d_filter"), "Drum Low Pass",  R (0.0f, 1.0f), 1.0f),
           std::make_unique<F> (pid ("d_highpass"), "Drum High Pass", R (0.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("d_pump"),   "Drum Pump",   R (0.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("d_drive"),  "Drum Drive",  R (0.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("d_reverb"), "Drum Reverb", R (0.0f, 1.0f), 0.0f),
           std::make_unique<F> (pid ("d_volume"), "Drum Output", R (-36.0f, 12.0f, 0.1f), -3.0f),
           std::make_unique<juce::AudioParameterBool> (pid ("d_mute"), "Drum Mute", false));
    return l;
}

KizamiProcessor::KizamiProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "PARAMS", makeLayout())
{
    formats.registerBasicFormats();
    for (int i = 0; i < 2; ++i)
    {
        auto get = [this, i] (const char* id) { return params.getRawParameterValue (juce::String (i == 1 ? "d_" : "") + id); };
        raw[(size_t) i] = { get ("pitch"), get ("fine"), get ("gate"), get ("filter"), get ("highpass"),
                            get ("pump"), get ("drive"), get ("reverb"), get ("volume"), get ("mute") };
    }
    for (int i = 0; i < numDrums; ++i) model.drums[(size_t) i] = { drumNames[i], i, synthDrum (i) };
    rebuildDrums();
    fillEven (model);

    startTimer (100);
}

KizamiProcessor::~KizamiProcessor()
{
    stopTimer();
    closing = true;
    ++jobId;
    pool.removeAllJobs (true, 10000);
}

bool KizamiProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void KizamiProcessor::prepareToPlay (double sr, int) { engine.prepare (sr); }

EngineParams KizamiProcessor::readParams() const
{
    EngineParams p;
    for (auto* l : { &p.sample, &p.drums })
    {
        const auto& q = raw[l == &p.sample ? 0 : 1];
        l->pitch = *q.pitch;  l->fine = *q.fine;  l->gate = *q.gate;  l->lowPass = *q.low;  l->highPass = *q.high;
        l->pump = *q.pump;    l->drive = *q.drive; l->reverb = *q.reverb; l->volumeDb = *q.vol;
        l->mute = *q.mute > 0.5f;                  // MIDI で弾く音は止めない
    }
    return p;
}

void KizamiProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    Transport t;
    t.bpm = ownBpm;
    if (auto* ph = isStandalone() ? nullptr : getPlayHead())
        if (auto pos = ph->getPosition())
        {
            t.bpm = pos->getBpm().orFallback (120.0);
            if (! (t.bpm > 1.0)) t.bpm = 120.0;
            t.running = pos->getIsPlaying() && pos->getPpqPosition().hasValue();
            t.ppq = pos->getPpqPosition().orFallback (0.0);
            const auto sig = pos->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature { 4, 4 });
            if (sig.numerator > 0 && sig.denominator > 0)
            {
                t.barLength = sig.numerator * 4.0 / sig.denominator;
                beatsPerBar = sig.numerator;
            }
            t.barStart = pos->getPpqPositionOfLastBarStart().orFallback (std::floor (t.ppq / t.barLength) * t.barLength);
        }
    hostPlaying = t.running;
    shownBpm = t.bpm;
    shownBarLength = t.barLength;

    const bool pv = preview.load() && ! t.running;
    if (pv)
    {
        if (! previewWasOn) previewPpq = 0;
        t.running = true;
        t.ppq = previewPpq;
        t.barStart = std::floor (previewPpq / t.barLength) * t.barLength;
        previewPpq += buffer.getNumSamples() * t.bpm / 60.0 / getSampleRate();
    }
    previewWasOn = pv;

    engine.process (buffer, midi, readParams(), t);
    midi.clear();
}

juce::AudioProcessorEditor* KizamiProcessor::createEditor() { return new KizamiEditor (*this); }

//==============================================================================
void KizamiProcessor::fillEven (View& v)
{
    for (int i = 0; i <= maxSlices; ++i)
        v.bounds[(size_t) i] = juce::jmin (1.0, (double) i / v.numSlices);
}

KizamiProcessor::View KizamiProcessor::getView() const
{
    const juce::ScopedLock sl (lock);
    return model;
}

void KizamiProcessor::rebuildKit()
{
    if (auto kit = Kit::create (model.clip, model.numSlices, model.bounds, model.removed))
        engine.setKit (kit);
    dirty = true;
}

void KizamiProcessor::rebuildDrums()
{
    DrumKit::Ptr kit = new DrumKit();
    for (size_t i = 0; i < numDrums; ++i) kit->clips[i] = model.drums[i].clip;
    engine.setDrums (kit);
    dirty = true;
}

void KizamiProcessor::setRecording (bool on)
{
    if (on == engine.recording) return;
    if (on)
    {
        pushUndo();                                // Undo で、録音したぶんをまとめて消せる
        if (! hostPlaying) preview = true;         // 止まっていたら再生も始める
    }
    engine.recording = on;
    dirty = true;
}

void KizamiProcessor::timerCallback()
{
    if (engine.recorded.exchange (false)) dirty = true;
    engine.collectGarbage();
    if (dirty.exchange (false))
    {
        sendChangeMessage();
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }
}

void KizamiProcessor::openFile (const juce::File& f) { requestLoad (f, -1.0, 4.0); }

void KizamiProcessor::setSelection (double start, double length)
{
    juce::File f;
    { const juce::ScopedLock sl (lock); f = model.file; }
    if (f.existsAsFile())
        requestLoad (f, juce::jmax (0.0, start), juce::jlimit (minLength, maxLength, length));
}

void KizamiProcessor::requestLoad (const juce::File& f, double start, double length)
{
    Job job { f, start, length, ++jobId };
    { const juce::ScopedLock sl (lock); model.loading = true; model.error.clear(); }
    dirty = true;
    pool.addJob ([this, job] { runJob (job); });
}

void KizamiProcessor::runJob (const Job& job)
{
    if (job.id != jobId) return;                   // もっと新しい要求がある

    auto finish = [&] (juce::String error, Clip::Ptr clip, double start, double length)
    {
        const juce::ScopedLock sl (lock);
        if (job.id != jobId) return;
        model.loading = false;
        model.error = error;
        if (clip != nullptr)
        {
            model.file = job.file;
            model.start = start;
            model.length = length;
            model.clip = clip;
    ++model.clipId;
            fillEven (model);
            model.removed.fill (false);
            rebuildKit();
        }
        dirty = true;
    };

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (job.file));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples < 64)
        return finish ("Can't open this file. Use WAV, AIFF, FLAC, MP3 or OGG.", {}, 0, 0);

    const double total = (double) reader->lengthInSamples / reader->sampleRate;
    const double length = juce::jlimit (juce::jmin (minLength, total), juce::jmin (maxLength, total), job.length);
    // 自動のときは冒頭の無音を避けて、2割進んだあたりから
    const double start = juce::jlimit (0.0, juce::jmax (0.0, total - length), job.start < 0 ? total * 0.2 : job.start);

    Clip::Ptr clip = new Clip();
    clip->sampleRate = reader->sampleRate;
    const int num = juce::jmax (64, (int) (length * reader->sampleRate));
    clip->audio.setSize (2, num);
    clip->audio.clear();
    if (! reader->read (&clip->audio, 0, num, (juce::int64) (start * reader->sampleRate), true, true))
        return finish ("Something went wrong while reading this file.", {}, 0, 0);
    if (reader->numChannels == 1)
        clip->audio.copyFrom (1, 0, clip->audio, 0, 0, num);
    finish ({}, clip, start, length);
}

void KizamiProcessor::setNumSlices (int n)
{
    if (n == getView().numSlices) return;
    pushUndo();
    const juce::ScopedLock sl (lock);
    const int old = model.numSlices;
    model.numSlices = n;
    fillEven (model);
    model.removed.fill (false);
    // 8→16 などでは同じ場所の音が鳴るように番号を読み替える
    for (auto& s : engine.steps)
        if (s.load() >= 0) s = juce::jlimit (0, n - 1, s.load() * n / old);
    rebuildKit();
}

void KizamiProcessor::setBound (int i, double f)
{
    const juce::ScopedLock sl (lock);
    if (i <= 0 || i >= model.numSlices) return;
    const double gap = 0.005;
    const double lo = model.bounds[(size_t) i - 1] + gap, hi = model.bounds[(size_t) i + 1] - gap;
    if (hi <= lo) return;
    model.bounds[(size_t) i] = juce::jlimit (lo, hi, f);
    rebuildKit();
}

void KizamiProcessor::evenSlices()
{
    pushUndo();
    const juce::ScopedLock sl (lock);
    fillEven (model);
    rebuildKit();
}

void KizamiProcessor::snapToOnsets()
{
    const auto v = getView();
    if (v.clip == nullptr) return;
    pushUndo();
    const auto onsets = findOnsets (*v.clip);
    const juce::ScopedLock sl (lock);
    fillEven (model);
    const double reach = 0.45 / model.numSlices;
    for (int i = 1; i < model.numSlices; ++i)
    {
        const double here = (double) i / model.numSlices;
        double best = here, score = 0;
        for (auto& o : onsets)                     // 近さより、立ち上がりの強さを優先
        {
            const double dist = std::abs (o.position - here) / reach;
            const double sc = o.strength * (1.0 - 0.5 * dist);
            if (dist < 1.0 && sc > score) { score = sc; best = o.position; }
        }
        model.bounds[(size_t) i] = best;
    }
    rebuildKit();
}

//==============================================================================
static juce::uint8 drumValue (int v) { return v == held ? 2 : v > 0 ? 1 : 0; }

KizamiProcessor::Pattern KizamiProcessor::getPattern() const
{
    Pattern p;
    p.bars = engine.bars;
    p.drumBars = engine.drumBars;
    p.perBar = engine.stepsPerBar;
    p.drumPerBar = engine.drumStepsPerBar;
    for (int i = 0; i < p.bars * p.perBar; ++i) p.steps.push_back (engine.steps[(size_t) i]);
    for (size_t d = 0; d < numDrums; ++d)
        for (int i = 0; i < p.drumBars * p.drumPerBar; ++i) p.drums[d].push_back (engine.drumSteps[d][(size_t) i] == 0 ? rest : engine.drumSteps[d][(size_t) i] == 2 ? held : 1);
    return p;
}

void KizamiProcessor::applyPattern (const Pattern& p)
{
    for (int i = 0; i < maxSteps; ++i)
    {
        engine.steps[(size_t) i] = i < (int) p.steps.size() ? p.steps[(size_t) i] : -1;
        for (size_t d = 0; d < numDrums; ++d)
            engine.drumSteps[d][(size_t) i] = i < (int) p.drums[d].size() ? drumValue (p.drums[d][(size_t) i]) : (juce::uint8) 0;
    }
    engine.bars = p.bars;
    engine.drumBars = p.drumBars;
    engine.stepsPerBar = p.perBar;
    engine.drumStepsPerBar = p.drumPerBar;
    dirty = true;
}

bool KizamiProcessor::isPatternEmpty() const
{
    for (int i = 0; i < juce::jmin (maxSteps, engine.bars * engine.stepsPerBar); ++i)
        if (engine.steps[(size_t) i] >= 0) return false;
    return true;
}

bool KizamiProcessor::Snapshot::operator== (const Snapshot& o) const
{
    for (size_t i = 0; i < drums.size(); ++i) if (drums[i].clip != o.drums[i].clip) return false;
    return pattern == o.pattern && numSlices == o.numSlices && bounds == o.bounds && removed == o.removed && clipId == o.clipId;
}

KizamiProcessor::Snapshot KizamiProcessor::takeSnapshot() const
{
    Snapshot s;
    s.pattern = getPattern();
    for (size_t i = 0; i < numDrums; ++i) { s.levels[i] = engine.drumLevelDb[i]; s.tunes[i] = engine.drumTune[i]; }
    const juce::ScopedLock sl (lock);
    s.numSlices = model.numSlices;
    s.bounds = model.bounds;
    s.removed = model.removed;
    s.clipId = model.clipId;
    s.drums = model.drums;
    return s;
}

void KizamiProcessor::restore (const Snapshot& s)
{
    const juce::ScopedLock sl (lock);
    const bool sameClip = s.clipId == model.clipId;    // 選ぶ範囲を変えたあとなら、切る位置は今の録音に合わせる
    if (sameClip || s.numSlices != model.numSlices)
    {
        model.numSlices = s.numSlices;
        if (sameClip) { model.bounds = s.bounds; model.removed = s.removed; }
        else          { fillEven (model); model.removed.fill (false); }
        rebuildKit();
    }
    for (size_t i = 0; i < numDrums; ++i)
        if (s.drums[i].clip != model.drums[i].clip)
        {
            model.drums[i] = s.drums[i];
            engine.drumLevelDb[i] = s.levels[i];
            engine.drumTune[i] = s.tunes[i];
        }
    rebuildDrums();
    applyPattern (s.pattern);
}

void KizamiProcessor::pushUndo()
{
    redo.clear();                                  // 新しく編集したら、やり直しの先はなくなる
    const auto s = takeSnapshot();
    if (undo.empty() || ! (undo.back() == s)) undo.push_back (s);
    if (undo.size() > 50) undo.erase (undo.begin());
}

void KizamiProcessor::undoSteps()
{
    const auto now = takeSnapshot();
    while (! undo.empty() && undo.back() == now) undo.pop_back();   // 何も変わらなかった操作は飛ばす
    if (undo.empty()) { dirty = true; return; }
    redo.push_back (now);
    restore (undo.back());
    undo.pop_back();
}

void KizamiProcessor::redoSteps()
{
    if (redo.empty()) return;
    undo.push_back (takeSnapshot());
    restore (redo.back());
    redo.pop_back();
}

void KizamiProcessor::setBars (int l, int n)
{
    auto p = getPattern();
    n = juce::jlimit (1, maxBars, n);
    if (n == getBars (l)) return;
    pushUndo();
    auto repeat = [&] (std::vector<int>& v)        // 増えた小節には今の並びを繰り返す
    {
        const auto old = v;
        v.resize ((size_t) (n * getStepsPerBar (l)));
        for (size_t i = 0; i < v.size(); ++i) v[i] = old[i % old.size()];
    };
    if (l == 1) { p.drumBars = n; for (auto& d : p.drums) repeat (d); }
    else        { p.bars = n; repeat (p.steps); }
    applyPattern (p);
}

void KizamiProcessor::setStepsPerBar (int l, int n)
{
    auto p = getPattern();
    n = juce::jlimit (1, maxStepsPerBar, n);
    const int was = getStepsPerBar (l);
    if (n == was) return;
    pushUndo();
    auto remap = [&] (std::vector<int>& v)
    {
        const auto old = v;
        v.assign (old.size() / (size_t) was * (size_t) n, -1);
        // 鳴る位置をなるべく保つ。ぴったり合うものを先に置き、残りは近いマスが空いていれば置く
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < (int) old.size(); ++i)
            {
                const bool exact = (i * n) % was == 0;
                const int to = juce::jmin ((int) v.size() - 1, (i * n * 2 + was) / (was * 2));
                if (old[(size_t) i] >= 0 && exact == (pass == 0) && v[(size_t) to] < 0)
                    v[(size_t) to] = old[(size_t) i];
            }
        for (int i = 0; i < (int) old.size(); ++i) // つないだ長さも保つ
        {
            int cells = 1;
            while (i + cells < (int) old.size() && old[(size_t) (i + cells)] == held) ++cells;
            if (old[(size_t) i] < 0 || cells < 2) continue;
            const int a = (i * n * 2 + was) / (was * 2), b = juce::jmin ((int) v.size(), ((i + cells) * n * 2 + was) / (was * 2));
            for (int k = a + 1; k < b && v[(size_t) k] == rest; ++k) v[(size_t) k] = held;
        }
    };
    if (l == 1) { p.drumPerBar = n; for (auto& d : p.drums) remap (d); }
    else        { p.perBar = n; remap (p.steps); }
    applyPattern (p);
}

// ---- マス目の編集 ----
static void dropTail (std::vector<int>& v, int step)     // step より後ろの、つながった部分を消す
{
    for (size_t k = (size_t) step + 1; k < v.size() && v[k] == held; ++k) v[k] = rest;
}
static int headOf (const std::vector<int>& v, int step)  // つながった音の先頭。なければ -1
{
    while (step >= 0 && v[(size_t) step] == held) --step;
    return step >= 0 && v[(size_t) step] >= 0 ? step : -1;
}

KizamiProcessor::Cell KizamiProcessor::cellAt (Pattern& p, int l, int row, int step)
{
    auto& v = p.lane (l, row);
    if (! juce::isPositiveAndBelow (step, (int) v.size())) return Cell::empty;
    const int h = headOf (v, step);
    if (h < 0 || (l == 0 && v[(size_t) h] != row)) return Cell::empty;
    return h == step ? Cell::start : Cell::held;
}

void KizamiProcessor::place (Pattern& p, int l, int row, int step)
{
    auto& v = p.lane (l, row);
    if (! juce::isPositiveAndBelow (step, (int) v.size())) return;
    dropTail (v, step);
    v[(size_t) step] = l == 1 ? 1 : row;
}

void KizamiProcessor::erase (Pattern& p, int l, int row, int step)
{
    if (cellAt (p, l, row, step) == Cell::empty) return;
    auto& v = p.lane (l, row);
    const int h = headOf (v, step);
    dropTail (v, h);
    v[(size_t) h] = rest;
}

void KizamiProcessor::link (Pattern& p, int l, int row, int step)
{
    auto& v = p.lane (l, row);
    if (! juce::isPositiveAndBelow (step, (int) v.size())) return;
    const auto now = cellAt (p, l, row, step);
    const bool joins = step > 0 && cellAt (p, l, row, step - 1) != Cell::empty;
    if (now == Cell::held)      v[(size_t) step] = l == 1 ? 1 : row;     // 切り離す
    else if (joins)             { if (now == Cell::empty) dropTail (v, step); v[(size_t) step] = held; }
    else if (now == Cell::empty) place (p, l, row, step);
}

void KizamiProcessor::drawLong (Pattern& p, int l, int row, int from, int to)
{
    auto& v = p.lane (l, row);
    if (from > to) std::swap (from, to);
    from = juce::jlimit (0, (int) v.size() - 1, from);
    to   = juce::jlimit (from, (int) v.size() - 1, to);
    dropTail (v, to);
    v[(size_t) from] = l == 1 ? 1 : row;
    for (int k = from + 1; k <= to; ++k) v[(size_t) k] = held;
}

void KizamiProcessor::setStep (int step, int slice)
{
    if (juce::isPositiveAndBelow (step, maxSteps)) engine.steps[(size_t) step] = slice;
    dirty = true;
}

void KizamiProcessor::clearSteps()
{
    pushUndo();
    for (auto& s : engine.steps) s = -1;
    dirty = true;
}

void KizamiProcessor::shuffle()
{
    // 型も繰り返しも使わない。マスごとに独立に、鳴らすかどうかとどの切れ端かを決める
    pushUndo();
    auto p = getPattern();
    const int n = getView().numSlices;
    do
    {
        const float density = 0.15f + 0.8f * random.nextFloat();     // 詰まり具合も毎回ランダム
        for (auto& s : p.steps) s = random.nextFloat() < density ? random.nextInt (n) : rest;
    }
    while (std::all_of (p.steps.begin(), p.steps.end(), [] (int s) { return s < 0; }));
    applyPattern (p);
}

//==============================================================================
void KizamiProcessor::setDrumStep (int track, int step, bool on)
{
    if (juce::isPositiveAndBelow (track, numDrums) && juce::isPositiveAndBelow (step, maxSteps))
        engine.drumSteps[(size_t) track][(size_t) step] = on ? 1 : 0;
    dirty = true;
}

void KizamiProcessor::clearDrums()
{
    pushUndo();
    for (auto& t : engine.drumSteps) for (auto& s : t) s = 0;
    dirty = true;
}

bool KizamiProcessor::areDrumsEmpty() const
{
    const int total = juce::jmin (maxSteps, engine.drumBars * engine.drumStepsPerBar);
    for (auto& t : engine.drumSteps)
        for (int i = 0; i < total; ++i) if (t[(size_t) i] != 0) return false;
    return true;
}

void KizamiProcessor::shuffleDrums()
{
    pushUndo();
    auto p = getPattern();
    bool any = false;
    while (! any)
        for (auto& row : p.drums)
        {
            const float density = 0.5f * random.nextFloat();         // 音ごとの多さもランダム
            for (auto& s : row) { s = random.nextFloat() < density ? 1 : rest; any |= s > 0; }
        }
    applyPattern (p);
}

void KizamiProcessor::setDrum (int track, View::Drum d)
{
    if (! juce::isPositiveAndBelow (track, numDrums) || d.clip == nullptr) return;
    const juce::ScopedLock sl (lock);
    model.drums[(size_t) track] = std::move (d);
    rebuildDrums();
}

void KizamiProcessor::removeDrum (int track)
{
    if (! juce::isPositiveAndBelow (track, numDrums) || getView().drums[(size_t) track].clip == nullptr) return;
    pushUndo();
    const juce::ScopedLock sl (lock);
    model.drums[(size_t) track] = { "Empty", -2, {} };
    rebuildDrums();
}

void KizamiProcessor::setSliceRemoved (int slice, bool gone)
{
    if (! juce::isPositiveAndBelow (slice, getView().numSlices)) return;
    pushUndo();
    const juce::ScopedLock sl (lock);
    model.removed[(size_t) slice] = gone;
    rebuildKit();
}

void KizamiProcessor::setDrumBuiltIn (int track, int type)
{
    if (! juce::isPositiveAndBelow (type, numSounds) || ! juce::isPositiveAndBelow (track, numDrums)) return;
    pushUndo();
    engine.drumLevelDb[(size_t) track] = drumDefaultLevels[type];
    setDrum (track, { drumNames[type], type, synthDrum (type) });
}

// 頭の無音を除き、音量を揃え、両端を短くフェードする
static Clip::Ptr trimHit (const juce::AudioBuffer<float>& src, int start, int num, double rate)
{
    const float peak = src.getMagnitude (start, num);
    if (peak < 1.0e-5f) return {};
    int skip = 0;
    while (skip < num - 64 && src.getMagnitude (start + skip, 1) < peak * 0.01f) ++skip;
    skip = juce::jmax (0, skip - (int) (rate * 0.001));
    num -= skip;
    Clip::Ptr c = new Clip();
    c->sampleRate = rate;
    c->audio.setSize (2, num);
    const int in = juce::jmin (num / 4, (int) (rate * 0.0005)), out = juce::jmin (num / 4, (int) (rate * 0.008));
    for (int ch = 0; ch < 2; ++ch)
    {
        c->audio.copyFrom (ch, 0, src, juce::jmin (ch, src.getNumChannels() - 1), start + skip, num);
        c->audio.applyGain (ch, 0, num, 0.8f / peak);
        c->audio.applyGainRamp (ch, 0, in, 0.0f, 1.0f);
        c->audio.applyGainRamp (ch, num - out, out, 1.0f, 0.0f);
    }
    return c;
}

void KizamiProcessor::setDrumFromSlice (int track, int slice)
{
    const auto v = getView();
    if (v.clip == nullptr || ! juce::isPositiveAndBelow (slice, v.numSlices) || ! juce::isPositiveAndBelow (track, numDrums)) return;
    const int len = v.clip->audio.getNumSamples();
    const int a = juce::jlimit (0, len - 64, (int) (v.bounds[(size_t) slice] * len));
    const int b = juce::jlimit (a + 64, len, (int) (v.bounds[(size_t) slice + 1] * len));
    if (auto c = trimHit (v.clip->audio, a, b - a, v.clip->sampleRate))
    {
        pushUndo();
        engine.drumLevelDb[(size_t) track] = -4.0f;
        setDrum (track, { "Slice " + juce::String (slice + 1), -1, c });
    }
}

void KizamiProcessor::loadDrum (int track, const juce::File& f)
{
    if (! juce::isPositiveAndBelow (track, numDrums)) return;
    pushUndo();
    pool.addJob ([this, track, f]
    {
        Clip::Ptr c;
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        if (reader != nullptr && reader->sampleRate > 0 && reader->lengthInSamples >= 64)
        {
            const int n = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 10));
            juce::AudioBuffer<float> b (2, n);
            if (reader->read (&b, 0, n, 0, true, true))
            {
                if (reader->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, n);
                c = trimHit (b, 0, n, reader->sampleRate);
            }
        }
        const juce::ScopedLock sl (lock);
        model.error = c == nullptr ? "Can't open this file. Use WAV, AIFF, FLAC, MP3 or OGG." : "";
        dirty = true;
        if (c == nullptr) return;
        engine.drumLevelDb[(size_t) track] = -4.0f;
        setDrum (track, { f.getFileNameWithoutExtension(), -1, c });
    });
}

//==============================================================================
KizamiProcessor::ExportInfo KizamiProcessor::getExportInfo() const
{
    const double bpm = isStandalone() ? ownBpm.load() : shownBpm.load();
    // 両方がちょうど一巡する長さ。鳴らないレイヤーは数えない
    const auto p = readParams();
    const bool s = ! p.sample.mute && ! isPatternEmpty() && getView().clip != nullptr;
    const bool d = ! p.drums.mute && ! areDrumsEmpty();
    const int a = engine.bars, b = engine.drumBars;
    const int bars = s && d ? std::lcm (a, b) : d ? b : a;
    return { bars, bpm, bars * shownBarLength * 60.0 / bpm };
}

static bool writeMp3 (const juce::File& file, const juce::AudioBuffer<float>& audio, int kbps, int rate, int repeats)
{
    const juce::TemporaryFile temp (file);
    std::unique_ptr<lame_global_flags, int (*) (lame_global_flags*)> lame (lame_init(), lame_close);
    if (lame == nullptr) return false;
    lame_set_num_channels (lame.get(), 2);
    lame_set_in_samplerate (lame.get(), rate);
    lame_set_out_samplerate (lame.get(), rate);
    lame_set_mode (lame.get(), JOINT_STEREO);
    lame_set_brate (lame.get(), kbps);
    lame_set_quality (lame.get(), 2);
    if (lame_init_params (lame.get()) < 0) return false;
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk()) return false;
        constexpr int chunk = 1152 * 8;
        std::vector<unsigned char> buf ((size_t) (chunk * 5 / 4 + 7200));
        const int n = audio.getNumSamples();
        for (int k = 0; k < repeats; ++k)
            for (int pos = 0; pos < n; pos += chunk)
            {
                const int got = lame_encode_buffer_ieee_float (lame.get(), audio.getReadPointer (0, pos), audio.getReadPointer (1, pos),
                                                               juce::jmin (chunk, n - pos), buf.data(), (int) buf.size());
                if (got < 0 || ! out.write (buf.data(), (size_t) got)) return false;
            }
        const int last = lame_encode_flush (lame.get(), buf.data(), (int) buf.size());
        if (last < 0 || ! out.write (buf.data(), (size_t) last)) return false;
        // 先頭に長さと前後の余白を書く。対応する再生ソフトでは、余白なしでつながる
        const auto tag = lame_get_lametag_frame (lame.get(), buf.data(), buf.size());
        if (tag > 0 && tag <= buf.size() && (! out.setPosition (0) || ! out.write (buf.data(), tag))) return false;
        out.flush();
        if (out.getStatus().failed()) return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}


static bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, int bits, int rate, int repeats)
{
    const juce::TemporaryFile temp (file);         // 途中で失敗しても、元のファイルを壊さない
    {
        auto stream = std::make_unique<juce::FileOutputStream> (temp.getFile());
        if (! stream->openedOk()) return false;
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (stream.get(), rate, 2, bits, {}, 0));
        if (w == nullptr) return false;
        stream.release();

        const int n = audio.getNumSamples();
        if (bits == 32)                            // 32bit は浮動小数点
        {
            for (int k = 0; k < repeats; ++k)
                if (! w->writeFromAudioSampleBuffer (audio, 0, n)) return false;
        }
        else
        {
            // 四捨五入して整数にする。16bit では小さな音が荒れないようディザを足す
            const double scale = std::pow (2.0, bits - 1);
            const int shift = 32 - bits;
            juce::Random rnd;
            constexpr int chunk = 4096;
            std::vector<int> buf[2] { std::vector<int> (chunk), std::vector<int> (chunk) };
            for (int k = 0; k < repeats; ++k)
            for (int pos = 0; pos < n; pos += chunk)
            {
                const int num = juce::jmin (chunk, n - pos);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < num; ++i)
                    {
                        const double dither = bits == 16 ? rnd.nextDouble() - rnd.nextDouble() : 0.0;
                        const double v = juce::jlimit (-scale, scale - 1.0, std::floor (audio.getSample (ch, pos + i) * scale + dither + 0.5));
                        buf[ch][(size_t) i] = (int) v * (1 << shift);
                    }
                const int* data[] = { buf[0].data(), buf[1].data(), nullptr };
                if (! w->write (data, num)) return false;
            }
        }
        if (! w->flush()) return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

bool KizamiProcessor::hasSomethingToExport() const
{
    const auto p = readParams();
    return (! p.sample.mute && ! isPatternEmpty() && getView().clip != nullptr) || (! p.drums.mute && ! areDrumsEmpty());
}

void KizamiProcessor::exportAudio (const juce::File& file, ExportFormat format)
{
    const int rate = format.rate;
    if (exportState == ExportState::busy) return;

    // 今の設定を写し取る。以後に画面を触っても、書き出す音は変わらない
    Kit::Ptr kit;
    DrumKit::Ptr drums = new DrumKit();
    {
        const juce::ScopedLock sl (lock);
        kit = Kit::create (model.clip, model.numSlices, model.bounds, model.removed);
        for (size_t i = 0; i < numDrums; ++i) drums->clips[i] = model.drums[i].clip;
    }
    if (! hasSomethingToExport()) { exportState = ExportState::failed; return; }
    const auto p = readParams();                   // MUTE したレイヤーは書き出さない
    std::array<float, numDrums> levels, tunes;
    for (size_t i = 0; i < numDrums; ++i) { levels[i] = engine.drumLevelDb[i]; tunes[i] = engine.drumTune[i]; }
    const auto pattern = getPattern();
    const auto info = getExportInfo();
    const double barLength = shownBarLength;
    exportState = ExportState::busy;

    pool.addJob ([this, kit, drums, levels, tunes, p, pattern, info, barLength, file, format, rate]
    {
        juce::ScopedNoDenormals noDenormals;
        auto e = std::make_unique<Engine>();
        e->prepare (rate);
        for (size_t i = 0; i < pattern.steps.size(); ++i) e->steps[i] = pattern.steps[i];
        for (size_t d = 0; d < numDrums; ++d)
            for (size_t i = 0; i < pattern.drums[d].size(); ++i) e->drumSteps[d][i] = drumValue (pattern.drums[d][i]);
        for (size_t d = 0; d < numDrums; ++d) { e->drumLevelDb[d] = levels[d]; e->drumTune[d] = tunes[d]; }
        e->setDrums (drums);
        e->bars = pattern.bars;
        e->drumBars = pattern.drumBars;
        e->stepsPerBar = pattern.perBar;
        e->drumStepsPerBar = pattern.drumPerBar;
        if (kit != nullptr) e->setKit (kit);

        const double beats = info.bars * barLength;
        const int total = juce::jmax (1, (int) std::llround (info.seconds * rate));
        Transport t;
        t.running = true;
        t.barLength = barLength;
        t.bpm = beats * 60.0 * rate / total;       // 長さがサンプル数ちょうどになるテンポ

        // 2周鳴らして2周目を使う。前の周の余韻が頭に入り、つなげても途切れない
        juce::AudioBuffer<float> audio (2, total);
        constexpr int block = 512;
        for (int pass = 0; pass < 2; ++pass)
        {
            e->peakBeforeLimit = 0;
            for (int pos = 0; pos < total; pos += block)
            {
                if (closing) return;
                juce::AudioBuffer<float> part (audio.getArrayOfWritePointers(), 2, pos, juce::jmin (block, total - pos));
                t.ppq = beats * (pass + (double) pos / total);
                t.barStart = std::floor (t.ppq / barLength + 1.0e-9) * barLength;
                e->process (part, {}, p, t);
            }
        }

        exportPeakDb = juce::Decibels::gainToDecibels (e->peakBeforeLimit);
        const int repeats = juce::jlimit (1, 64, format.repeats);
        exportState = (format.mp3 ? writeMp3 (file, audio, format.kbps, rate, repeats) : writeWav (file, audio, format.bits, rate, repeats)) ? ExportState::done : ExportState::failed;
    });
}

//==============================================================================
// 保存形式: "KZM1" + XMLの長さ + XML + 選んだ範囲の音 (FLAC/WAV)
static juce::MemoryBlock encodeClip (const Clip& clip)
{
    juce::MemoryBlock block;
    auto encode = [&] (juce::AudioFormat& fmt)
    {
        block.reset();
        auto stream = std::make_unique<juce::MemoryOutputStream> (block, false);
        std::unique_ptr<juce::AudioFormatWriter> w (fmt.createWriterFor (stream.get(), clip.sampleRate, 2, 16, {}, 0));
        if (w == nullptr) return false;
        stream.release();
        return w->writeFromAudioSampleBuffer (clip.audio, 0, clip.audio.getNumSamples());
    };
    juce::FlacAudioFormat flac;
    juce::WavAudioFormat wav;
    if (! encode (flac)) encode (wav);
    return block;
}

static Clip::Ptr decodeClip (juce::AudioFormatManager& formats, const void* data, size_t size, double maxSeconds)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (std::make_unique<juce::MemoryInputStream> (data, size, false)));
    if (reader == nullptr || reader->lengthInSamples < 64 || reader->lengthInSamples > (juce::int64) (reader->sampleRate * maxSeconds))
        return {};
    Clip::Ptr clip = new Clip();
    clip->sampleRate = reader->sampleRate;
    clip->audio.setSize (2, (int) reader->lengthInSamples);
    reader->read (&clip->audio, 0, (int) reader->lengthInSamples, 0, true, true);
    return clip;
}

void KizamiProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement xml ("KIZAMI");
    if (auto p = params.copyState().createXml()) xml.addChildElement (p.release());
    juce::StringArray st;
    const auto pattern = getPattern();
    for (auto s : pattern.steps) st.add (juce::String (s));
    xml.setAttribute ("bpm", ownBpm.load());
    xml.setAttribute ("exportBits", exportBits.load());
    xml.setAttribute ("exportRate", exportRate.load());
    xml.setAttribute ("exportMp3", exportMp3.load());
    xml.setAttribute ("exportKbps", exportKbps.load());
    xml.setAttribute ("exportRepeats", exportRepeats.load());
    xml.setAttribute ("bars", pattern.bars);
    xml.setAttribute ("drumBars", pattern.drumBars);
    xml.setAttribute ("perBar", pattern.perBar);
    xml.setAttribute ("drumPerBar", pattern.drumPerBar);
    xml.setAttribute ("steps", st.joinIntoString (" "));

    const juce::ScopedLock sl (lock);
    for (size_t i = 0; i < numDrums; ++i)
    {
        auto* d = xml.createNewChildElement ("DRUM");
        juce::String on;
        for (int v : pattern.drums[i]) on << juce::String ((int) drumValue (v));
        d->setAttribute ("steps", on);
        d->setAttribute ("level", engine.drumLevelDb[i].load());
        d->setAttribute ("tune", engine.drumTune[i].load());
        d->setAttribute ("name", model.drums[i].name);
        d->setAttribute ("sound", model.drums[i].builtIn);
        if (model.drums[i].builtIn < 0 && model.drums[i].clip != nullptr)
            d->setAttribute ("audio", encodeClip (*model.drums[i].clip).toBase64Encoding());
    }
    juce::StringArray b;
    for (int i = 0; i <= model.numSlices; ++i) b.add (juce::String (model.bounds[(size_t) i], 8));
    xml.setAttribute ("bounds", b.joinIntoString (" "));
    xml.setAttribute ("slices", model.numSlices);
    juce::String gone;
    for (int i = 0; i < model.numSlices; ++i) gone << (model.removed[(size_t) i] ? "1" : "0");
    xml.setAttribute ("removed", gone);
    xml.setAttribute ("file", model.file.getFullPathName());
    xml.setAttribute ("start", model.start);
    xml.setAttribute ("length", model.length);

    if (model.clip == nullptr) encoded.reset();
    else if (encodedFor != model.clip)
    {
        encoded = encodeClip (*model.clip);
        encodedFor = model.clip;
    }

    const auto text = xml.toString (juce::XmlElement::TextFormat().singleLine());
    dest.reset();
    juce::MemoryOutputStream out (dest, false);
    out.write ("KZM1", 4);
    out.writeInt ((int) text.getNumBytesAsUTF8());
    out.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
    out.write (encoded.getData(), encoded.getSize());
}

void KizamiProcessor::setStateInformation (const void* data, int size)
{
    juce::MemoryInputStream in (data, (size_t) juce::jmax (0, size), false);
    char magic[4] {};
    if (in.read (magic, 4) != 4 || std::memcmp (magic, "KZM1", 4) != 0) return;
    const int len = in.readInt();
    if (len <= 0 || len > in.getNumBytesRemaining()) return;
    auto xml = juce::parseXML (juce::String::fromUTF8 (static_cast<const char*> (data) + 8, len));
    if (xml == nullptr || ! xml->hasTagName ("KIZAMI")) return;
    in.setPosition (8 + len);

    Clip::Ptr clip;
    if (in.getNumBytesRemaining() > 0)
    {
        const char* rest = static_cast<const char*> (data) + 8 + len;
        clip = decodeClip (formats, rest, (size_t) in.getNumBytesRemaining(), maxLength + 1);
    }

    if (auto* p = xml->getChildByName (params.state.getType()))
    {
        params.replaceState (juce::ValueTree::fromXml (*p));
        // 0.1 の「パターン再生」は、逆の意味の Mute に読み替える
        if (auto* old = p->getChildByAttribute ("id", "seq"))
            if (p->getChildByAttribute ("id", "mute") == nullptr)
                params.getParameter ("mute")->setValueNotifyingHost (old->getDoubleAttribute ("value", 1.0) < 0.5 ? 1.0f : 0.0f);
    }
    exportBits = xml->getIntAttribute ("exportBits", 24);
    exportRate = juce::jmin (48000, xml->getIntAttribute ("exportRate", 48000));
    exportMp3 = xml->getIntAttribute ("exportMp3", 0);
    exportKbps = xml->getIntAttribute ("exportKbps", 320);
    exportRepeats = xml->getIntAttribute ("exportRepeats", 1);
    ownBpm = juce::jlimit (40.0, 220.0, xml->getDoubleAttribute ("bpm", 120.0));

    ++jobId;                                       // 読み込み中の処理があれば無効に
    const juce::ScopedLock sl (lock);
    model.loading = false;
    model.error.clear();
    model.numSlices = juce::jlimit (2, maxSlices, xml->getIntAttribute ("slices", 8));
    fillEven (model);
    const auto gone = xml->getStringAttribute ("removed");
    for (int i = 0; i < maxSlices; ++i) model.removed[(size_t) i] = i < gone.length() && gone[i] == '1';
    const auto b = juce::StringArray::fromTokens (xml->getStringAttribute ("bounds"), " ", {});
    if (b.size() == model.numSlices + 1)
    {
        double prev = 0;
        for (int i = 0; i < b.size(); ++i)
            prev = model.bounds[(size_t) i] = juce::jlimit (prev, 1.0, b[i].getDoubleValue());
    }
    const auto path = xml->getStringAttribute ("file");
    model.file = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    model.start = xml->getDoubleAttribute ("start");
    model.length = xml->getDoubleAttribute ("length");
    const auto st = juce::StringArray::fromTokens (xml->getStringAttribute ("steps"), " ", {});
    Pattern pattern;                               // 0.1 の保存データは 1小節・16分割として読む
    pattern.bars = juce::jlimit (1, maxBars, xml->getIntAttribute ("bars", 1));
    pattern.drumBars = juce::jlimit (1, maxBars, xml->getIntAttribute ("drumBars", pattern.bars));   // 0.4 までは共通だった
    pattern.perBar = juce::jlimit (1, maxStepsPerBar, xml->getIntAttribute ("perBar", 16));
    pattern.drumPerBar = juce::jlimit (1, maxStepsPerBar, xml->getIntAttribute ("drumPerBar", pattern.perBar));   // 0.5 までは共通だった
    pattern.steps.assign ((size_t) (pattern.bars * pattern.perBar), -1);
    for (int i = 0; i < (int) pattern.steps.size() && i < st.size(); ++i)
        pattern.steps[(size_t) i] = juce::jlimit ((int) held, model.numSlices - 1, st[i].getIntValue());

    // ドラム。0.3 までのデータにはないので、内蔵音・空のパターンになる
    for (size_t i = 0; i < numDrums; ++i)
    {
        pattern.drums[i].assign ((size_t) (pattern.drumBars * pattern.drumPerBar), -1);
        model.drums[i] = { drumNames[i], (int) i, {} };
        engine.drumLevelDb[i] = drumDefaultLevels[i];
        engine.drumTune[i] = 0.0f;
    }
    size_t track = 0;
    for (auto* d : xml->getChildWithTagNameIterator ("DRUM"))
    {
        if (track >= numDrums) break;
        const auto on = d->getStringAttribute ("steps");
        for (int i = 0; i < on.length() && i < (int) pattern.drums[track].size(); ++i) pattern.drums[track][(size_t) i] = on[i] == '1' ? 1 : on[i] == '2' ? held : rest;
        engine.drumLevelDb[track] = juce::jlimit (-60.0f, 12.0f, (float) d->getDoubleAttribute ("level"));
        engine.drumTune[track] = juce::jlimit (-24.0f, 24.0f, (float) d->getDoubleAttribute ("tune"));
        auto& m = model.drums[track];
        const int sound = d->getIntAttribute ("sound", (int) track);
        if (sound == -2) m = { "Empty", -2, {} };
        else if (juce::isPositiveAndBelow (sound, numSounds)) m = { drumNames[sound], sound, {} };
        else
        {
            juce::MemoryBlock audio;
            if (audio.fromBase64Encoding (d->getStringAttribute ("audio")))
                m = { d->getStringAttribute ("name"), -1, decodeClip (formats, audio.getData(), audio.getSize(), 11.0) };
        }
        ++track;
    }
    for (size_t i = 0; i < numDrums; ++i)
        if (model.drums[i].clip == nullptr && model.drums[i].builtIn != -2)
        {
            const int type = model.drums[i].builtIn >= 0 ? model.drums[i].builtIn : (int) i;
            model.drums[i] = { drumNames[type], type, synthDrum (type) };
        }
    rebuildDrums();
    applyPattern (pattern);
    model.clip = clip;
    ++model.clipId;
    undo.clear();
    redo.clear();
    rebuildKit();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KizamiProcessor(); }
