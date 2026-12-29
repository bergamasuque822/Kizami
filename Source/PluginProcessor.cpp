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
    // Bass と Sample2。前の版のデータと番号がずれないよう、後ろに足す
    for (const bool bassOnes : { true, false })
    {
        const juce::String p = bassOnes ? "b_" : "s2_", n = bassOnes ? "Bass " : "Sample2 ";
        auto add = [&] (const char* id, const char* name, R range, float start) { l.add (std::make_unique<F> (juce::ParameterID (p + id, 1), n + name, range, start)); };
        add ("pitch", "Pitch", R (-12.0f, 12.0f, 1.0f), 0.0f);
        add ("fine", "Fine", R (-100.0f, 100.0f, 1.0f), 0.0f);
        add ("gate", "Gate", R (0.05f, 1.0f), 0.85f);
        add ("filter", "Low Pass", R (0.0f, 1.0f), 1.0f);
        add ("highpass", "High Pass", R (0.0f, 1.0f), 0.0f);
        add ("pump", "Pump", R (0.0f, 1.0f), 0.5f);
        add ("drive", "Drive", R (0.0f, 1.0f), bassOnes ? 0.0f : 0.2f);
        add ("reverb", "Reverb", R (0.0f, 1.0f), 0.0f);
        add ("volume", "Output", R (-36.0f, 12.0f, 0.1f), bassOnes ? -3.0f : 0.0f);
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (p + "mute", 1), n + "Mute", false));
    }
    // FX ページ。DAW のオートメーションでも動かせる。最後の None は「使わない」
    juce::StringArray names;
    for (auto* n : xyNames) names.add (n);
    names.add ("None");
    for (int slot = 0; slot < xySlots; ++slot)
    {
        const juce::String p = KizamiProcessor::xyPrefix[slot], n = slot == 0 ? "FX " : "FX2 ";
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (p + "on", 1), n + "On", false),
               std::make_unique<juce::AudioParameterChoice> (juce::ParameterID (p + "effect", 1), n + "Effect", names, slot == 0 ? 0 : (int) numXy),
               std::make_unique<F> (juce::ParameterID (p + "x", 1), n + "X", R (0.0f, 1.0f), 0.5f),
               std::make_unique<F> (juce::ParameterID (p + "y", 1), n + "Y", R (0.0f, 1.0f), 0.5f));
        if (slot == 0) l.add (std::make_unique<juce::AudioParameterBool> (pid ("xy_mute"), "FX Motion Mute", false));
    }
    return l;
}

const char* const KizamiProcessor::xyPrefix[xySlots] = { "xy_", "xy2_" };
const char* const KizamiProcessor::prefix[numLayers] = { "", "d_", "b_", "s2_" };

KizamiProcessor::KizamiProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "PARAMS", makeLayout())
{
    formats.registerBasicFormats();
    for (int i = 0; i < numLayers; ++i)
    {
        auto get = [this, i] (const char* id) { return params.getRawParameterValue (juce::String (prefix[i]) + id); };
        raw[(size_t) i] = { get ("pitch"), get ("fine"), get ("gate"), get ("filter"), get ("highpass"),
                            get ("pump"), get ("drive"), get ("reverb"), get ("volume"), get ("mute") };
    }
    for (size_t slot = 0; slot < xySlots; ++slot)
    {
        auto get = [this, slot] (const char* id) { return params.getRawParameterValue (juce::String (xyPrefix[slot]) + id); };
        rawXy[slot] = { get ("on"), get ("effect"), get ("x"), get ("y"), nullptr };
    }
    rawXyMute = params.getRawParameterValue ("xy_mute");
    for (int i = 0; i < numDrums; ++i) drums[(size_t) i] = { drumNames[i], i, synthDrum (i) };
    rebuildDrums();
    for (auto& m : sources) fillEven (m);
    engine.bass.sound = bass.sound;

    startTimer (100);
}

KizamiProcessor::~KizamiProcessor()
{
    stopTimer();
    closing = true;
    for (auto& id : jobId) ++id;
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
    for (int i = 0; i < numLayers; ++i)
    {
        auto* l = &p.at (i);
        const auto& q = raw[(size_t) i];
        l->pitch = *q.pitch;  l->fine = *q.fine;  l->gate = *q.gate;  l->lowPass = *q.low;  l->highPass = *q.high;
        l->pump = *q.pump;    l->drive = *q.drive; l->reverb = *q.reverb; l->volumeDb = *q.vol;
        l->mute = *q.mute > 0.5f;                  // MIDI で弾く音は止めない
    }
    for (size_t slot = 0; slot < xySlots; ++slot) p.xy[slot] = { *rawXy[slot].on > 0.5f ? xyEffect ((int) slot) : -1, *rawXy[slot].x, *rawXy[slot].y };
    p.xyMute = *rawXyMute > 0.5f;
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

    engine.keyLayer = isStandalone() ? layer.load() : (int) sampleLayer;     // 単体では、見えているレイヤーを鍵盤で弾く
    engine.process (buffer, midi, readParams(), t);
    midi.clear();
}

juce::AudioProcessorEditor* KizamiProcessor::createEditor() { return new KizamiEditor (*this); }

//==============================================================================
void KizamiProcessor::fillEven (Source& v)
{
    for (int i = 0; i <= maxSlices; ++i)
        v.bounds[(size_t) i] = juce::jmin (1.0, (double) i / v.numSlices);
}

KizamiProcessor::View KizamiProcessor::getView (int which) const
{
    const juce::ScopedLock sl (lock);
    View v;
    static_cast<Source&> (v) = sources[(size_t) (which < 0 ? source() : which)];
    v.drums = drums;
    return v;
}

void KizamiProcessor::rebuildKit (int which)
{
    const auto& m = sources[(size_t) which];
    if (auto kit = Kit::create (m.clip, m.numSlices, m.bounds, m.removed)) engine.setKit (kit, which);
    else if (m.clip == nullptr)                    // 録音のないデータを開いたら、前の音が残らないように空にする
    {
        Clip::Ptr silent = new Clip();
        silent->audio.setSize (2, 64);
        silent->audio.clear();
        std::array<bool, maxSlices> none;
        none.fill (true);
        engine.setKit (Kit::create (silent, m.numSlices, m.bounds, none), which);
    }
    dirty = true;
}

void KizamiProcessor::rebuildDrums()
{
    DrumKit::Ptr kit = new DrumKit();
    for (size_t i = 0; i < numDrums; ++i) kit->clips[i] = drums[i].clip;
    engine.setDrums (kit);
    dirty = true;
}

void KizamiProcessor::setRecording (bool on)
{
    if (on == engine.recording) return;
    if (on)
    {
        pushUndo();                                // Undo で、録音したぶんをまとめて消せる
        const auto p = readParams();
        for (int l = 0; l < numLayers; ++l) { engine.takeDb[(size_t) l] = p.at (l).volumeDb; engine.takeMute[(size_t) l] = p.at (l).mute; }
        engine.recordTarget = mixView ? Engine::recordMix : xyView ? Engine::recordFx : Engine::recordNotes;
        if (! hostPlaying) preview = true;         // 止まっていたら再生も始める
    }
    engine.recording = on;
    if (! on && engine.recordTarget == Engine::recordMix)      // 動きは記録に残ったので、つまみは録音前の位置へ戻す
        for (int l = 0; l < numLayers; ++l)
        {
            auto put = [&] (const char* id, float v) { auto* q = params.getParameter (prefix[l] + juce::String (id)); v = q->convertTo0to1 (v); if (q->getValue() != v) q->setValueNotifyingHost (v); };
            put ("volume", engine.takeDb[(size_t) l]);
            put ("mute", engine.takeMute[(size_t) l] ? 1.0f : 0.0f);
        }
    dirty = true;
}

int KizamiProcessor::xyEffect (int slot) const
{
    const int e = juce::roundToInt (rawXy[(size_t) slot].type->load());
    return e < numXy ? e : -1;
}

void KizamiProcessor::setMotionBars (int n)
{
    if (n == engine.motionBars) return;
    pushUndo();
    auto p = getPattern();
    for (auto& track : p.motion)                   // 増えた小節には、今の動きを繰り返す
    {
        const auto old = track;
        track.resize ((size_t) (juce::jlimit (1, maxMotionBars, n) * motionPerBar));
        for (size_t i = 0; i < track.size(); ++i) track[i] = old[i % old.size()];
    }
    applyPattern (p);
}

void KizamiProcessor::setMixBars (int n)
{
    if (n == engine.mixBars) return;
    pushUndo();
    auto p = getPattern();
    for (auto& track : p.mix)
    {
        const auto old = track;
        track.resize ((size_t) (juce::jlimit (1, maxMotionBars, n) * motionPerBar));
        for (size_t i = 0; i < track.size(); ++i) track[i] = old[i % old.size()];
    }
    applyPattern (p);
}

void KizamiProcessor::clearMix()
{
    pushUndo();
    for (auto& track : engine.mix) for (auto& m : track) m = 0;
    engine.refreshMixFlags();
    dirty = true;
}

bool KizamiProcessor::isMixEmpty() const
{
    for (size_t l = 0; l < numLayers; ++l) if (engine.mixHasFader[l] || engine.mixHasMute[l]) return false;
    return true;
}

void KizamiProcessor::clearMotion()
{
    pushUndo();
    for (auto& track : engine.motion) for (auto& m : track) m = 0;
    dirty = true;
}

bool KizamiProcessor::isMotionEmpty() const
{
    for (auto& track : engine.motion)
        for (int i = 0; i < engine.motionBars * motionPerBar; ++i) if (track[(size_t) i] != 0) return false;
    return true;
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

void KizamiProcessor::openFile (const juce::File& f) { requestLoad (source(), f, -1.0, 4.0); }

void KizamiProcessor::setSelection (double start, double length)
{
    const int which = source();
    const auto f = getView (which).file;
    if (f.existsAsFile())
        requestLoad (which, f, juce::jmax (0.0, start), juce::jlimit (minLength, maxLength, length));
}

void KizamiProcessor::requestLoad (int which, const juce::File& f, double start, double length)
{
    Job job { which, f, start, length, ++jobId[(size_t) which] };
    { const juce::ScopedLock sl (lock); auto& m = sources[(size_t) which]; m.loading = true; m.error.clear(); }
    dirty = true;
    pool.addJob ([this, job] { runJob (job); });
}

void KizamiProcessor::runJob (const Job& job)
{
    auto& latest = jobId[(size_t) job.source];
    if (job.id != latest) return;                  // もっと新しい要求がある

    auto finish = [&] (juce::String error, Clip::Ptr clip, double start, double length)
    {
        const juce::ScopedLock sl (lock);
        if (job.id != latest) return;
        auto& model = sources[(size_t) job.source];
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
            rebuildKit (job.source);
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
    const int which = source();
    auto& model = sources[(size_t) which];
    const int old = model.numSlices;
    model.numSlices = n;
    fillEven (model);
    model.removed.fill (false);
    // 8→16 などでは同じ場所の音が鳴るように番号を読み替える
    for (auto& s : engine.samplers[(size_t) which].steps)
        if (s.load() >= 0) s = juce::jlimit (0, n - 1, s.load() * n / old);
    rebuildKit (which);
}

void KizamiProcessor::setBound (int i, double f)
{
    const juce::ScopedLock sl (lock);
    const int which = source();
    auto& model = sources[(size_t) which];
    if (i <= 0 || i >= model.numSlices) return;
    const double gap = 0.005;
    const double lo = model.bounds[(size_t) i - 1] + gap, hi = model.bounds[(size_t) i + 1] - gap;
    if (hi <= lo) return;
    model.bounds[(size_t) i] = juce::jlimit (lo, hi, f);
    rebuildKit (which);
}

void KizamiProcessor::evenSlices()
{
    pushUndo();
    const juce::ScopedLock sl (lock);
    const int which = source();
    auto& model = sources[(size_t) which];
    fillEven (model);
    rebuildKit (which);
}

void KizamiProcessor::snapToOnsets()
{
    const auto v = getView();
    if (v.clip == nullptr) return;
    pushUndo();
    const auto onsets = findOnsets (*v.clip);
    const juce::ScopedLock sl (lock);
    const int which = source();
    auto& model = sources[(size_t) which];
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
    rebuildKit (which);
}

//==============================================================================
static juce::uint8 drumValue (int v) { return v == held ? 2 : v > 0 ? 1 : 0; }

KizamiProcessor::Pattern KizamiProcessor::getPattern() const
{
    Pattern p;
    for (int l = 0; l < numLayers; ++l)
    {
        p.bars[(size_t) l] = getBars (l);
        p.perBar[(size_t) l] = getStepsPerBar (l);
        if (l == drumLayer) continue;
        auto& v = p.lane (l);
        v.resize ((size_t) (p.bars[(size_t) l] * p.perBar[(size_t) l]));
        for (size_t i = 0; i < v.size(); ++i) v[i] = engine.lane (l).steps[i];
    }
    for (size_t d = 0; d < numDrums; ++d)
        for (int i = 0; i < p.bars[drumLayer] * p.perBar[drumLayer]; ++i) p.drums[d].push_back (engine.drumSteps[d][(size_t) i] == 0 ? rest : engine.drumSteps[d][(size_t) i] == 2 ? held : 1);
    for (size_t k = 0; k < xySlots; ++k)
    {
        p.motion[k].resize ((size_t) (engine.motionBars * motionPerBar));
        for (size_t i = 0; i < p.motion[k].size(); ++i) p.motion[k][i] = engine.motion[k][i];
    }
    for (size_t k = 0; k < numLayers; ++k)
    {
        p.mix[k].resize ((size_t) (engine.mixBars * motionPerBar));
        for (size_t i = 0; i < p.mix[k].size(); ++i) p.mix[k][i] = engine.mix[k][i];
    }
    return p;
}

static void copyPattern (Engine& e, KizamiProcessor::Pattern p)
{
    for (int l = 0; l < numLayers; ++l)
    {
        if (l == drumLayer) continue;
        const auto& v = p.lane (l);
        for (size_t i = 0; i < maxSteps; ++i) e.lane (l).steps[i] = i < v.size() ? v[i] : (int) rest;
        e.lane (l).bars = p.bars[(size_t) l];
        e.lane (l).perBar = p.perBar[(size_t) l];
    }
    for (size_t d = 0; d < numDrums; ++d)
        for (size_t i = 0; i < maxSteps; ++i) e.drumSteps[d][i] = i < p.drums[d].size() ? drumValue (p.drums[d][i]) : (juce::uint8) 0;
    e.drumBars = p.bars[drumLayer];
    e.drumStepsPerBar = p.perBar[drumLayer];
    for (size_t k = 0; k < xySlots; ++k) for (size_t i = 0; i < maxMotion; ++i) e.motion[k][i] = i < p.motion[k].size() ? p.motion[k][i] : 0u;
    e.motionBars = juce::jlimit (1, maxMotionBars, (int) p.motion[0].size() / motionPerBar);
    for (size_t k = 0; k < numLayers; ++k) for (size_t i = 0; i < maxMotion; ++i) e.mix[k][i] = i < p.mix[k].size() ? p.mix[k][i] : 0u;
    e.mixBars = juce::jlimit (1, maxMotionBars, (int) p.mix[0].size() / motionPerBar);
    e.refreshMixFlags();
}

void KizamiProcessor::applyPattern (const Pattern& p)
{
    copyPattern (engine, p);
    dirty = true;
}

bool KizamiProcessor::isPatternEmpty (int l) const
{
    if (l == drumLayer) return areDrumsEmpty();
    for (int i = 0; i < juce::jmin (maxSteps, getBars (l) * getStepsPerBar (l)); ++i)
        if (engine.lane (l).steps[(size_t) i] >= 0) return false;
    return true;
}

bool KizamiProcessor::Snapshot::operator== (const Snapshot& o) const
{
    for (size_t i = 0; i < drums.size(); ++i) if (drums[i].clip != o.drums[i].clip) return false;
    return pattern == o.pattern && cuts == o.cuts && bass == o.bass;
}

KizamiProcessor::Snapshot KizamiProcessor::takeSnapshot() const
{
    Snapshot s;
    s.pattern = getPattern();
    for (size_t i = 0; i < numDrums; ++i) { s.levels[i] = engine.drumLevelDb[i]; s.tunes[i] = engine.drumTune[i]; }
    const juce::ScopedLock sl (lock);
    for (size_t i = 0; i < 2; ++i) s.cuts[i] = { sources[i].numSlices, sources[i].clipId, sources[i].bounds, sources[i].removed };
    s.bass = bass;
    s.drums = drums;
    return s;
}

void KizamiProcessor::restore (const Snapshot& s)
{
    const juce::ScopedLock sl (lock);
    for (size_t k = 0; k < 2; ++k)
    {
        auto& m = sources[k];
        const auto& c = s.cuts[k];
        const bool sameClip = c.clipId == m.clipId;    // 選ぶ範囲を変えたあとなら、切る位置は今の録音に合わせる
        if (! sameClip && c.numSlices == m.numSlices) continue;
        m.numSlices = c.numSlices;
        if (sameClip) { m.bounds = c.bounds; m.removed = c.removed; }
        else          { fillEven (m); m.removed.fill (false); }
        rebuildKit ((int) k);
    }
    bass = s.bass;
    engine.bass.sound = bass.sound;
    for (size_t i = 0; i < numDrums; ++i)
        if (s.drums[i].clip != drums[i].clip)
        {
            drums[i] = s.drums[i];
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
    p.bars[(size_t) l] = n;
    if (l == drumLayer) for (auto& d : p.drums) repeat (d); else repeat (p.lane (l));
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
    p.perBar[(size_t) l] = n;
    if (l == drumLayer) for (auto& d : p.drums) remap (d); else remap (p.lane (l));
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
    if (h < 0 || (l != drumLayer && v[(size_t) h] != row)) return Cell::empty;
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

void KizamiProcessor::setStep (int step, int slice, int l)
{
    if (juce::isPositiveAndBelow (step, maxSteps)) engine.lane (l).steps[(size_t) step] = slice;
    dirty = true;
}

void KizamiProcessor::clearSteps (int l)
{
    pushUndo();
    for (auto& s : engine.lane (l).steps) s = -1;
    dirty = true;
}

void KizamiProcessor::shuffle (int l)
{
    // 型も繰り返しも使わない。マスごとに独立に、鳴らすかどうかとどの切れ端 (音) かを決める
    pushUndo();
    auto p = getPattern();
    auto& v = p.lane (l);
    const auto notes = bassRows (false);
    const int n = l == bassLayer ? (int) notes.size() : getView (l == sample2Layer ? 1 : 0).numSlices;
    do
    {
        const float density = 0.15f + 0.8f * random.nextFloat();     // 詰まり具合も毎回ランダム
        for (auto& s : v) s = random.nextFloat() < density ? random.nextInt (n) : rest;
    }
    while (std::all_of (v.begin(), v.end(), [] (int s) { return s < 0; }));
    if (l == bassLayer) for (auto& s : v) if (s >= 0) s = notes[(size_t) s];
    applyPattern (p);
}

//==============================================================================
static const int majorScale[] = { 0, 2, 4, 5, 7, 9, 11 }, minorScale[] = { 0, 2, 3, 5, 7, 8, 10 };

bool KizamiProcessor::inKey (const BassSettings& b, int note)
{
    const auto* scale = b.minor ? minorScale : majorScale;
    return std::find (scale, scale + 7, ((note - b.root) % 12 + 12) % 12) != scale + 7;
}

int KizamiProcessor::moveToKey (int note, const BassSettings& from, const BassSettings& to)
{
    const int rel = note - from.root + 24, pc = rel % 12, octave = rel / 12 - 2;
    const auto *a = from.minor ? minorScale : majorScale, *b = to.minor ? minorScale : majorScale;
    int degree = 6;
    while (a[degree] > pc) --degree;               // キーにない音は、すぐ下の度数からのずれを保つ
    int shift = to.root - from.root;               // 近いほうへ動かす
    if (shift > 6) shift -= 12;
    if (shift < -5) shift += 12;
    int n = from.root + shift + octave * 12 + b[degree] + pc - a[degree];
    while (n < 0) n += 12;
    while (n >= bassNotes) n -= 12;
    return n;
}

void KizamiProcessor::setBass (BassSettings b)
{
    const auto old = getBass();
    if (b == old) return;
    pushUndo();
    if (! b.allNotes && (b.root != old.root || b.minor != old.minor))
        for (auto& s : engine.bass.steps) if (s.load() >= 0) s = moveToKey (s.load(), old, b);
    const juce::ScopedLock sl (lock);
    bass = b;
    engine.bass.sound = b.sound;
    dirty = true;
}

std::vector<int> KizamiProcessor::bassRows (bool withUsed) const
{
    const auto b = getBass();
    std::array<bool, bassNotes> show {};
    for (int i = 0; i < bassNotes; ++i) show[(size_t) i] = b.allNotes || inKey (b, i);
    if (withUsed)                                  // キーから外れた音も、使っていれば隠さない
        for (int i = 0; i < juce::jmin (maxSteps, engine.bass.bars * engine.bass.perBar); ++i)
            if (const int s = engine.bass.steps[(size_t) i]; juce::isPositiveAndBelow (s, bassNotes)) show[(size_t) s] = true;
    std::vector<int> rows;
    for (int i = 0; i < bassNotes; ++i) if (show[(size_t) i]) rows.push_back (i);
    return rows;
}

// 調号のつけ方: 五度圏でフラットの少ないほう。6つずつで並ぶ F# / Gb は、短調 (Eb minor) でよく使われるフラットに揃える
bool KizamiProcessor::usesFlats (int root) { return root == 1 || root == 3 || root == 5 || root == 6 || root == 8 || root == 10; }
juce::String KizamiProcessor::noteName (int note, int root) { return juce::MidiMessage::getMidiNoteName (bassLowest + note, ! usesFlats (root), true, 3); }
juce::String KizamiProcessor::keyName (int root)
{
    auto name = [root] (int n) { return juce::MidiMessage::getMidiNoteName (n % 12, ! usesFlats (root), false, 3); };
    return name (root) + " major (" + name (root + 9) + " minor)";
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
    drums[(size_t) track] = std::move (d);
    rebuildDrums();
}

void KizamiProcessor::removeDrum (int track)
{
    if (! juce::isPositiveAndBelow (track, numDrums) || getView().drums[(size_t) track].clip == nullptr) return;
    pushUndo();
    const juce::ScopedLock sl (lock);
    drums[(size_t) track] = { "Empty", -2, {} };
    rebuildDrums();
}

void KizamiProcessor::setSliceRemoved (int slice, bool gone)
{
    if (! juce::isPositiveAndBelow (slice, getView().numSlices)) return;
    pushUndo();
    const juce::ScopedLock sl (lock);
    const int which = source();
    sources[(size_t) which].removed[(size_t) slice] = gone;
    rebuildKit (which);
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
        sources[0].error = c == nullptr ? "Can't open this file. Use WAV, AIFF, FLAC, MP3 or OGG." : "";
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
    // 全部のレイヤーがちょうど一巡する長さ。鳴らないレイヤーは数えない
    const auto p = readParams();
    int bars = 0;
    for (int l = 0; l < numLayers; ++l)
        if (sounds (l, p)) bars = bars == 0 ? getBars (l) : std::lcm (bars, getBars (l));
    if (bars == 0) bars = engine.bars;
    if (! p.xyMute && p.xy[0].type < 0 && p.xy[1].type < 0 && ! isMotionEmpty()) bars = std::lcm (bars, engine.motionBars.load());
    if (! isMixEmpty()) bars = std::lcm (bars, engine.mixBars.load());
    return { bars, bpm, bars * shownBarLength * 60.0 / bpm };
}

bool KizamiProcessor::sounds (int l, const EngineParams& p) const
{
    if ((p.at (l).mute && ! engine.mixHasMute[(size_t) l]) || isPatternEmpty (l)) return false;
    return l == drumLayer || l == bassLayer || getView (l == sample2Layer ? 1 : 0).clip != nullptr;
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
    for (int l = 0; l < numLayers; ++l) if (sounds (l, p)) return true;
    return false;
}

void KizamiProcessor::exportAudio (const juce::File& file, ExportFormat format)
{
    const int rate = format.rate;
    if (exportState == ExportState::busy) return;

    // 今の設定を写し取る。以後に画面を触っても、書き出す音は変わらない
    Kit::Ptr kits[2];
    DrumKit::Ptr drumKit = new DrumKit();
    {
        const juce::ScopedLock sl (lock);
        for (size_t i = 0; i < 2; ++i) kits[i] = Kit::create (sources[i].clip, sources[i].numSlices, sources[i].bounds, sources[i].removed);
        for (size_t i = 0; i < numDrums; ++i) drumKit->clips[i] = drums[i].clip;
    }
    if (! hasSomethingToExport()) { exportState = ExportState::failed; return; }
    const auto p = readParams();                   // MUTE したレイヤーは書き出さない
    std::array<float, numDrums> levels, tunes;
    for (size_t i = 0; i < numDrums; ++i) { levels[i] = engine.drumLevelDb[i]; tunes[i] = engine.drumTune[i]; }
    const auto pattern = getPattern();
    const auto info = getExportInfo();
    const double barLength = shownBarLength;
    const int bassSound = engine.bass.sound;
    exportState = ExportState::busy;

    pool.addJob ([this, a = kits[0], b = kits[1], drumKit, bassSound, levels, tunes, p, pattern, info, barLength, file, format, rate]
    {
        juce::ScopedNoDenormals noDenormals;
        auto e = std::make_unique<Engine>();
        e->prepare (rate);
        copyPattern (*e, pattern);
        for (size_t d = 0; d < numDrums; ++d) { e->drumLevelDb[d] = levels[d]; e->drumTune[d] = tunes[d]; }
        e->setDrums (drumKit);
        e->bass.sound = bassSound;
        if (a != nullptr) e->setKit (a, 0);
        if (b != nullptr) e->setKit (b, 1);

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
// 保存形式: "KZM1" + XMLの長さ + XML + Sample の音 (FLAC/WAV) + Sample2 の音
// Sample の属性は前の版と同じ場所に置く。Sample2 は SAMPLE2 という要素に入れる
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

static juce::String joinSteps (const std::vector<int>& v)
{
    juce::StringArray a;
    for (int s : v) a.add (juce::String (s));
    return a.joinIntoString (" ");
}

// 記録した動き。同じ点が続くところは「値*回数」に縮める
static juce::String joinPoints (const std::vector<juce::uint32>& track)
{
    juce::String points;
    for (size_t i = 0; i < track.size();)
    {
        size_t k = i;
        while (k < track.size() && track[k] == track[i]) ++k;
        points << (i > 0 ? " " : "") << juce::String::toHexString ((int) track[i]);
        if (k - i > 1) points << "*" << (int) (k - i);
        i = k;
    }
    return points;
}

static std::vector<juce::uint32> readPoints (const juce::String& text, size_t size, juce::uint32 (*check) (juce::uint32))
{
    std::vector<juce::uint32> track;
    for (auto& word : juce::StringArray::fromTokens (text, " ", ""))
        for (int k = juce::jlimit (1, maxMotion, word.fromFirstOccurrenceOf ("*", false, false).getIntValue()); --k >= 0 && track.size() < size;)
            track.push_back (check ((juce::uint32) word.upToFirstOccurrenceOf ("*", false, false).getHexValue32()));
    track.resize (size, 0u);
    return track;
}

static std::vector<int> readSteps (const juce::String& text, int size, int highest)
{
    std::vector<int> v ((size_t) size, (int) rest);
    const auto a = juce::StringArray::fromTokens (text, " ", {});
    for (int i = 0; i < size && i < a.size(); ++i) v[(size_t) i] = juce::jlimit ((int) held, highest, a[i].getIntValue());
    return v;
}

static void writeSource (juce::XmlElement& xml, const KizamiProcessor::Source& m)
{
    juce::StringArray b;
    for (int i = 0; i <= m.numSlices; ++i) b.add (juce::String (m.bounds[(size_t) i], 8));
    xml.setAttribute ("bounds", b.joinIntoString (" "));
    xml.setAttribute ("slices", m.numSlices);
    juce::String gone;
    for (int i = 0; i < m.numSlices; ++i) gone << (m.removed[(size_t) i] ? "1" : "0");
    xml.setAttribute ("removed", gone);
    xml.setAttribute ("file", m.file.getFullPathName());
    xml.setAttribute ("start", m.start);
    xml.setAttribute ("length", m.length);
}

static void readSource (const juce::XmlElement& xml, KizamiProcessor::Source& m)
{
    m.loading = false;
    m.error.clear();
    m.numSlices = juce::jlimit (2, maxSlices, xml.getIntAttribute ("slices", 8));
    for (int i = 0; i <= maxSlices; ++i) m.bounds[(size_t) i] = juce::jmin (1.0, (double) i / m.numSlices);
    const auto gone = xml.getStringAttribute ("removed");
    for (int i = 0; i < maxSlices; ++i) m.removed[(size_t) i] = i < gone.length() && gone[i] == '1';
    const auto b = juce::StringArray::fromTokens (xml.getStringAttribute ("bounds"), " ", {});
    if (b.size() == m.numSlices + 1)
    {
        double prev = 0;
        for (int i = 0; i < b.size(); ++i)
            prev = m.bounds[(size_t) i] = juce::jlimit (prev, 1.0, b[i].getDoubleValue());
    }
    const auto path = xml.getStringAttribute ("file");
    m.file = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    m.start = xml.getDoubleAttribute ("start");
    m.length = xml.getDoubleAttribute ("length");
}

void KizamiProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement xml ("KIZAMI");
    if (auto p = params.copyState().createXml()) xml.addChildElement (p.release());
    const auto pattern = getPattern();
    xml.setAttribute ("bpm", ownBpm.load());
    xml.setAttribute ("exportBits", exportBits.load());
    xml.setAttribute ("exportRate", exportRate.load());
    xml.setAttribute ("exportMp3", exportMp3.load());
    xml.setAttribute ("exportKbps", exportKbps.load());
    xml.setAttribute ("exportRepeats", exportRepeats.load());
    xml.setAttribute ("bars", pattern.bars[sampleLayer]);
    xml.setAttribute ("drumBars", pattern.bars[drumLayer]);
    xml.setAttribute ("perBar", pattern.perBar[sampleLayer]);
    xml.setAttribute ("drumPerBar", pattern.perBar[drumLayer]);
    xml.setAttribute ("steps", joinSteps (pattern.steps));

    const juce::ScopedLock sl (lock);
    for (size_t i = 0; i < numDrums; ++i)
    {
        auto* d = xml.createNewChildElement ("DRUM");
        juce::String on;
        for (int v : pattern.drums[i]) on << juce::String ((int) drumValue (v));
        d->setAttribute ("steps", on);
        d->setAttribute ("level", engine.drumLevelDb[i].load());
        d->setAttribute ("tune", engine.drumTune[i].load());
        d->setAttribute ("name", drums[i].name);
        d->setAttribute ("sound", drums[i].builtIn);
        if (drums[i].builtIn < 0 && drums[i].clip != nullptr)
            d->setAttribute ("audio", encodeClip (*drums[i].clip).toBase64Encoding());
    }
    auto* b = xml.createNewChildElement ("BASS");
    b->setAttribute ("bars", pattern.bars[bassLayer]);
    b->setAttribute ("perBar", pattern.perBar[bassLayer]);
    b->setAttribute ("steps", joinSteps (pattern.bass));
    b->setAttribute ("sound", bass.sound);
    b->setAttribute ("root", bass.root);
    b->setAttribute ("minor", bass.minor);
    b->setAttribute ("allNotes", bass.allNotes);
    auto* xy = xml.createNewChildElement ("XY");
    xy->setAttribute ("bars", (int) pattern.motion[0].size() / motionPerBar);
    for (size_t slot = 0; slot < xySlots; ++slot) xy->setAttribute (slot == 0 ? "motion" : "motion2", joinPoints (pattern.motion[slot]));
    auto* mx = xml.createNewChildElement ("MIX");
    mx->setAttribute ("bars", (int) pattern.mix[0].size() / motionPerBar);
    for (size_t l = 0; l < numLayers; ++l) mx->setAttribute ("layer" + juce::String ((int) l), joinPoints (pattern.mix[l]));
    writeSource (xml, sources[0]);
    auto* s2 = xml.createNewChildElement ("SAMPLE2");
    s2->setAttribute ("bars", pattern.bars[sample2Layer]);
    s2->setAttribute ("perBar", pattern.perBar[sample2Layer]);
    s2->setAttribute ("steps", joinSteps (pattern.steps2));
    writeSource (*s2, sources[1]);

    for (size_t i = 0; i < 2; ++i)
    {
        if (sources[i].clip == nullptr) { encoded[i].reset(); encodedFor[i] = nullptr; }
        else if (encodedFor[i] != sources[i].clip)
        {
            encoded[i] = encodeClip (*sources[i].clip);
            encodedFor[i] = sources[i].clip;
        }
    }
    xml.setAttribute ("audioBytes", (int) encoded[0].getSize());

    const auto text = xml.toString (juce::XmlElement::TextFormat().singleLine());
    dest.reset();
    juce::MemoryOutputStream out (dest, false);
    out.write ("KZM1", 4);
    out.writeInt ((int) text.getNumBytesAsUTF8());
    out.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
    for (auto& e : encoded) out.write (e.getData(), e.getSize());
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

    // 0.11 までのデータでは、残り全部が Sample の音
    const char* audio = static_cast<const char*> (data) + 8 + len;
    const int remaining = size - 8 - len;
    const int first = juce::jlimit (0, remaining, xml->getIntAttribute ("audioBytes", remaining));
    Clip::Ptr clips[2];
    if (first > 0)             clips[0] = decodeClip (formats, audio, (size_t) first, maxLength + 1);
    if (remaining - first > 0) clips[1] = decodeClip (formats, audio + first, (size_t) (remaining - first), maxLength + 1);

    if (auto* p = xml->getChildByName (params.state.getType()))
    {
        params.replaceState (juce::ValueTree::fromXml (*p));
        // 0.1 の「パターン再生」は、逆の意味の Mute に読み替える
        if (auto* old = p->getChildByAttribute ("id", "seq"))
            if (p->getChildByAttribute ("id", "mute") == nullptr)
                params.getParameter ("mute")->setValueNotifyingHost (old->getDoubleAttribute ("value", 1.0) < 0.5 ? 1.0f : 0.0f);
        // 前の版のデータにないつまみは、初めの値に戻す
        for (auto* q : getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (q))
                if ((r->paramID.startsWith ("b_") || r->paramID.startsWith ("s2_") || r->paramID.startsWith ("xy")) && p->getChildByAttribute ("id", r->paramID) == nullptr)
                    r->setValueNotifyingHost (r->getDefaultValue());
    }
    exportBits = xml->getIntAttribute ("exportBits", 24);
    exportRate = juce::jmin (48000, xml->getIntAttribute ("exportRate", 48000));
    exportMp3 = xml->getIntAttribute ("exportMp3", 0);
    exportKbps = xml->getIntAttribute ("exportKbps", 320);
    exportRepeats = xml->getIntAttribute ("exportRepeats", 1);
    ownBpm = juce::jlimit (40.0, 220.0, xml->getDoubleAttribute ("bpm", 120.0));

    for (auto& id : jobId) ++id;                   // 読み込み中の処理があれば無効に
    const juce::ScopedLock sl (lock);
    const juce::XmlElement none ("NONE");
    auto child = [&] (const char* name) -> const juce::XmlElement& { auto* c = xml->getChildByName (name); return c != nullptr ? *c : none; };
    const auto &xb = child ("BASS"), &x2 = child ("SAMPLE2"), &xy = child ("XY"), &mx = child ("MIX");
    readSource (*xml, sources[0]);
    readSource (x2, sources[1]);

    auto barsOf = [] (const juce::XmlElement& x, const char* name, int other) { return juce::jlimit (1, maxBars, x.getIntAttribute (name, other)); };
    auto perBarOf = [] (const juce::XmlElement& x, const char* name, int other) { return juce::jlimit (1, maxStepsPerBar, x.getIntAttribute (name, other)); };
    Pattern pattern;                               // 0.1 の保存データは 1小節・16分割として読む
    pattern.bars[sampleLayer]     = barsOf (*xml, "bars", 1);
    pattern.bars[drumLayer]       = barsOf (*xml, "drumBars", pattern.bars[sampleLayer]);          // 0.4 までは共通だった
    pattern.perBar[sampleLayer]   = perBarOf (*xml, "perBar", 16);
    pattern.perBar[drumLayer]     = perBarOf (*xml, "drumPerBar", pattern.perBar[sampleLayer]);    // 0.5 までは共通だった
    pattern.bars[bassLayer]       = barsOf (xb, "bars", 1);
    pattern.perBar[bassLayer]     = perBarOf (xb, "perBar", 16);
    pattern.bars[sample2Layer]    = barsOf (x2, "bars", 1);
    pattern.perBar[sample2Layer]  = perBarOf (x2, "perBar", 16);
    auto count = [&] (int l) { return pattern.bars[(size_t) l] * pattern.perBar[(size_t) l]; };
    pattern.steps  = readSteps (xml->getStringAttribute ("steps"), count (sampleLayer), sources[0].numSlices - 1);
    pattern.bass   = readSteps (xb.getStringAttribute ("steps"), count (bassLayer), 127);
    for (auto& s : pattern.bass) while (s >= bassNotes) s -= 12;      // 0.12 は3オクターブだった
    pattern.steps2 = readSteps (x2.getStringAttribute ("steps"), count (sample2Layer), sources[1].numSlices - 1);
    auto pointsOf = [] (const juce::XmlElement& x) { return (size_t) (juce::jlimit (1, maxMotionBars, x.getIntAttribute ("bars", 1)) * motionPerBar); };
    for (size_t slot = 0; slot < xySlots; ++slot)
        pattern.motion[slot] = readPoints (xy.getStringAttribute (slot == 0 ? "motion" : "motion2"), pointsOf (xy), [] (juce::uint32 v) { return packXy (unpackXy (v)); });
    for (size_t l = 0; l < numLayers; ++l)
        pattern.mix[l] = readPoints (mx.getStringAttribute ("layer" + juce::String ((int) l)), pointsOf (mx), [] (juce::uint32 v) { return (v & 0xffffu) > 16384u || (v >> 16) > 2u ? 0u : v; });
    const BassSettings start;
    bass.sound = juce::jlimit (0, numBassSounds - 1, xb.getIntAttribute ("sound", start.sound));
    bass.root = juce::jlimit (0, 11, xb.getIntAttribute ("root", start.root));
    if (xb.getBoolAttribute ("minor", start.minor)) bass.root = (bass.root + 3) % 12;      // 0.14 までの短調は、同じ音でできた長調として開く
    bass.minor = false;
    bass.allNotes = xb.getBoolAttribute ("allNotes", start.allNotes);
    engine.bass.sound = bass.sound;

    // ドラム。0.3 までのデータにはないので、内蔵音・空のパターンになる
    for (size_t i = 0; i < numDrums; ++i)
    {
        pattern.drums[i].assign ((size_t) count (drumLayer), -1);
        drums[i] = { drumNames[i], (int) i, {} };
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
        auto& m = drums[track];
        const int sound = d->getIntAttribute ("sound", (int) track);
        if (sound == -2) m = { "Empty", -2, {} };
        else if (juce::isPositiveAndBelow (sound, numSounds)) m = { drumNames[sound], sound, {} };
        else
        {
            juce::MemoryBlock block;
            if (block.fromBase64Encoding (d->getStringAttribute ("audio")))
                m = { d->getStringAttribute ("name"), -1, decodeClip (formats, block.getData(), block.getSize(), 11.0) };
        }
        ++track;
    }
    for (size_t i = 0; i < numDrums; ++i)
        if (drums[i].clip == nullptr && drums[i].builtIn != -2)
        {
            const int type = drums[i].builtIn >= 0 ? drums[i].builtIn : (int) i;
            drums[i] = { drumNames[type], type, synthDrum (type) };
        }
    rebuildDrums();
    applyPattern (pattern);
    for (size_t i = 0; i < 2; ++i)
    {
        sources[i].clip = clips[i];
        ++sources[i].clipId;
        rebuildKit ((int) i);
    }
    undo.clear();
    redo.clear();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KizamiProcessor(); }
