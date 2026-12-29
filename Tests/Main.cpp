// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
// 音と保存まわりの自動テスト。引数: 出力フォルダ
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <iostream>

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl;
    if (! ok) ++failures;
}

struct Head : juce::AudioPlayHead
{
    double ppq = 0, bpm = 124; bool playing = true; int num = 4;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm); i.setIsPlaying (playing); i.setPpqPosition (ppq);
        i.setTimeSignature (juce::AudioPlayHead::TimeSignature { num, 4 });
        i.setPpqPositionOfLastBarStart (std::floor (ppq / num + 1e-9) * num);
        return i;
    }
};

static void bothSteps (KizamiProcessor& p, int n) { p.setStepsPerBar (0, n); p.setStepsPerBar (1, n); }
static void bothBars (KizamiProcessor& p, int n) { p.setBars (0, n); p.setBars (1, n); }
static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

static juce::AudioBuffer<float> run (KizamiProcessor& p, Head& h, double beats, int block, double sr = 48000)
{
    const int total = (int) (beats * 60 / h.bpm * sr);
    juce::AudioBuffer<float> out (2, total);
    p.setPlayHead (&h);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = juce::jmin (block, total - pos);
        juce::AudioBuffer<float> b (out.getArrayOfWritePointers(), 2, pos, n);
        juce::MidiBuffer m;
        p.processBlock (b, m);
        if (h.playing) h.ppq += n * h.bpm / 60 / sr;
    }
    return out;
}

static void set (KizamiProcessor& p, const char* id, float v)
{
    auto* q = p.params.getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (v));
}

static void wav (const juce::File& f, const juce::AudioBuffer<float>& b, double sr)
{
    f.deleteFile();
    std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (new juce::FileOutputStream (f), sr, 2, 16, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

static void shot (KizamiProcessor& p, const juce::File& f)
{
    std::unique_ptr<juce::AudioProcessorEditor> e (p.createEditor());
    pump (1500);
    auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.5f);
    f.deleteFile();
    juce::FileOutputStream s (f);
    juce::PNGImageFormat().writeImageToStream (img, s);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    dir.createDirectory();

    // 立ち上がりの緩い和音進行 (30秒, 44.1kHz)
    const double fsr = 44100;
    juce::AudioBuffer<float> src (2, (int) (30 * fsr));
    const int chords[4][4] = { { 57, 60, 64, 69 }, { 53, 57, 60, 65 }, { 48, 55, 60, 64 }, { 55, 59, 62, 67 } };
    for (int i = 0; i < src.getNumSamples(); ++i)
    {
        const double t = i / fsr, ct = std::fmod (t, 1.0);
        const double env = juce::jmin (1.0, ct / 0.08) * (0.4 + 0.6 * std::exp (-ct * 2)) * (0.15 + 0.1 * std::sin (t * 0.4));
        for (int ch = 0; ch < 2; ++ch)
        {
            double s = 0;
            for (int n : chords[(int) t % 4])
                for (int k = 1; k < 9; ++k)
                    s += std::sin (juce::MathConstants<double>::twoPi * 440 * std::pow (2.0, (n - 69) / 12.0) * k * t * (1 + 0.0008 * ch) + k) / k;
            src.setSample (ch, i, (float) (s * env * 0.25));
        }
    }
    const auto file = dir.getChildFile (juce::String (juce::CharPointer_UTF8 ("録音 01.wav")));
    wav (file, src, fsr);

    KizamiProcessor p;
    p.setRateAndBufferSizeDetails (48000, 512);
    p.prepareToPlay (48000, 512);
    Head h;
    shot (p, dir.getChildFile ("empty.png"));
    { const auto o = run (p, h, 4, 512); const float m = o.getMagnitude (0, o.getNumSamples()); check (m < 1.0e-5f, "no file: silence, peak " + juce::String (juce::Decibels::gainToDecibels (m, -200.0f), 0) + " dB"); }

    p.openFile (file);
    pump (800);
    auto v = p.getView();
    check (v.clip != nullptr && std::abs (v.length - 4) < 0.01 && std::abs (v.start - 6) < 0.01, "file loads a 4 s range");
    p.setSelection (8, 4);
    pump (500);
    v = p.getView();
    check (std::abs (v.start - 8) < 0.01, "range can be moved");

    // 拍の位置: 4分ごとに同じスライスを置き、鳴り始めを測る
    set (p, "pump", 0); set (p, "drive", 0); set (p, "gate", 0.4f);
    for (int i = 0; i < 16; ++i) p.setStep (i, i % 4 == 0 ? 0 : -1);
    p.setBound (1, 0.2);
    for (int block : { 64, 480, 512, 2048 })
    {
        h.ppq = 0; h.playing = false; run (p, h, 1, block);
        h.ppq = 0; h.playing = true;
        auto o = run (p, h, 8, block);
        double worst = 0; int found = 0;
        for (int b = 0; b < 8; ++b)
        {
            const int at = (int) (b * 60 / 124.0 * 48000);
            for (int i = juce::jmax (0, at - 200); i < at + 2000; ++i)
                if (std::abs (o.getSample (0, i)) > 1.0e-5f) { worst = juce::jmax (worst, std::abs (i - at) / 48.0); ++found; break; }
        }
        check (found == 8 && worst < 0.5, "8 beats on time, block " + juce::String (block) + ", worst " + juce::String (worst, 3) + " ms");
    }

    // 小節数 × 1小節の分割数 × 拍子: 各ステップが正しい時刻に正しい音で鳴るか
    {
        auto onsetsOk = [&] (int bars, int per, int num, int block)
        {
            KizamiProcessor q;
            juce::MemoryBlock st; p.getStateInformation (st);
            q.setStateInformation (st.getData(), (int) st.getSize());
            q.setRateAndBufferSizeDetails (48000, block); q.prepareToPlay (48000, block);
            bothBars (q, bars); bothSteps (q, per);
            set (q, "gate", 0.05f);
            const int total = bars * per;
            for (int i = 0; i < total; ++i) q.setStep (i, -1);
            const int target = total - 1;          // 最後の小節の最後のマスだけ鳴らす
            q.setStep (target, 0);
            Head hh; hh.num = num; hh.ppq = 0; hh.playing = false; run (q, hh, 1, block); hh.playing = true;
            const double len = (double) num * bars;
            auto o = run (q, hh, len * 2, block);
            bool ok = true;
            for (int rep = 0; rep < 2; ++rep)
            {
                const int at = (int) ((rep * len + (double) target * num / per) * 60 / hh.bpm * 48000);
                const int from = (int) (rep * len * 60 / hh.bpm * 48000) + (rep > 0 ? (int) (0.07 * len * 60 / hh.bpm * 48000) : 0);
                int i = from; while (i < o.getNumSamples() && std::abs (o.getSample (0, i)) < 1.0e-5f) ++i;
                ok &= std::abs (i - at) < 24;
            }
            return ok;
        };
        bool all = true; int tried = 0;
        for (int bars : { 1, 2, 3, 4, 6, 8 }) for (int per : { 4, 6, 8, 12, 16, 24, 32 }) for (int num : { 4, 3 })
        {
            const bool ok = onsetsOk (bars, per, num, 480); ++tried; all &= ok;
            if (! ok) std::cout << "      late/missing: " << bars << " bars, " << per << " steps, " << num << "/4" << std::endl;
        }
        check (all, juce::String (tried) + " combinations of bars, steps and 4/4 or 3/4 on time");
    }

    // 波形: Shift+ホイールで左右へ、ホイールだけなら拡大
    {
        Overview o (p); o.setSize (900, 70); o.refresh(); pump (800);
        auto wheel = [&] (float dy, int mods)
        {
            juce::MouseWheelDetails w { 0, dy, false, false, false };
            const auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            o.mouseWheelMove (juce::MouseEvent (src, { 450, 30 }, juce::ModifierKeys (mods), 0, 0, 0, 0, 0, &o, &o, now, { 450, 30 }, now, 1, false), w);
        };
        const auto full = o.visibleRange();
        wheel (1.0f, 0);
        const auto zoomed = o.visibleRange();
        wheel (-0.5f, juce::ModifierKeys::shiftModifier);
        const auto moved = o.visibleRange();
        wheel (0.5f, juce::ModifierKeys::shiftModifier);
        const auto backAgain = o.visibleRange();
        for (int i = 0; i < 100; ++i) wheel (-0.5f, juce::ModifierKeys::shiftModifier);
        check (zoomed.getLength() < full.getLength() * 0.5 && moved.getStart() > zoomed.getStart()
               && std::abs (moved.getLength() - zoomed.getLength()) < 1e-9 && std::abs (backAgain.getStart() - zoomed.getStart()) < 1e-6
               && std::abs (o.visibleRange().getEnd() - 30) < 0.01, "shift + wheel scrolls the waveform and stops at the end");
    }

    // 小節数・分割数を変えたときの並び
    {
        KizamiProcessor q;
        auto text = [&] { juce::String s; for (int i = 0; i < q.engine.bars * q.engine.stepsPerBar; ++i) s << (q.engine.steps[(size_t) i] < 0 ? juce::String (".") : juce::String (q.engine.steps[(size_t) i].load())); return s; };
        check (q.isPatternEmpty(), "a new instance starts with an empty pattern");
        const int start[16] = { 0, -1, 0, 1, -1, 2, -1, 2, 4, -1, 4, 5, -1, 6, 6, 7 };
        for (int i = 0; i < 16; ++i) q.setStep (i, start[i]);
        const auto one = text();
        bothBars (q, 2);          check (text() == one + one, "adding a bar repeats the pattern");
        bothSteps (q, 32);  check (q.engine.steps[6] == 1 && q.engine.steps[38] == 1, "32 steps keep the timing");
        bothSteps (q, 16);  check (text() == one + one, "back to 16 is unchanged");
        q.setStepsPerBar (0, 8);   q.undoSteps(); check (text() == one + one, "undo restores the finer pattern");
        bothBars (q, 8); bothSteps (q, 32); q.setNumSlices (32); q.shuffle();
        const auto big = text();
        juce::MemoryBlock st; q.getStateInformation (st);
        KizamiProcessor r; r.setStateInformation (st.getData(), (int) st.getSize()); std::swap (st, st);
        bool same = r.engine.bars == 8 && r.engine.stepsPerBar == 32 && r.getView().numSlices == 32;
        for (int i = 0; i < 256; ++i) same &= r.engine.steps[(size_t) i] == q.engine.steps[(size_t) i];
        check (same && big.isNotEmpty(), "8 bars x 32 steps x 32 slices saved and restored");
        // 再生中に次々変えても壊れない
        Head hh; juce::Random rnd (5);
        const int per[] = { 4, 6, 8, 12, 16, 24, 32 };
        q.setRateAndBufferSizeDetails (48000, 256); q.prepareToPlay (48000, 256);
        for (int i = 0; i < 400; ++i) { bothBars (q, 1 + rnd.nextInt (8)); bothSteps (q, per[rnd.nextInt (7)]); q.setNumSlices (2 + rnd.nextInt (31)); q.shuffle(); run (q, hh, 0.3, 256); }
        check (true, "400 layout changes while playing");
        // 0.1 で保存したデータ
        if (argc > 2)
        {
            juce::MemoryBlock old; juce::File (argv[2]).loadFileAsData (old);
            KizamiProcessor o; o.setStateInformation (old.getData(), (int) old.getSize());
            check (o.params.getRawParameterValue ("mute")->load() < 0.5f && o.engine.bars == 1 && o.engine.stepsPerBar == 16 && o.engine.steps[15] == 7 && o.getView().clip != nullptr, "opens a project saved by 0.1");
        }
    }

    // ループの折り返し
    h.ppq = 3.9; run (p, h, 0.1, 512); h.ppq = 0.002;
    auto loopOut = run (p, h, 0.25, 512);
    check (loopOut.getMagnitude (0, 0, 4000) > 0.01f, "step 1 plays after a cycle jump");

    // ブロックサイズで音が変わらない (書き出しとリアルタイムの一致)
    set (p, "gate", 0.85f); set (p, "pump", 0.7f); set (p, "drive", 0.4f); set (p, "filter", 0.6f); set (p, "pitch", 4);
    const int demo[16] = { 0, -1, 0, 1, -1, 2, -1, 2, 4, -1, 4, 5, -1, 6, 6, 7 };
    for (int i = 0; i < 16; ++i) p.setStep (i, demo[i]);
    auto fresh = [&] (KizamiProcessor& q, int block) { h.ppq = 0; q.prepareToPlay (48000, block); run (q, h, 4, 512); return run (q, h, 8, block); };
    auto a = fresh (p, 512), b = fresh (p, 512), c = fresh (p, 128);
    float d1 = 0, d2 = 0;
    for (int i = 0; i < a.getNumSamples(); ++i)
    {
        d1 = juce::jmax (d1, std::abs (a.getSample (0, i) - b.getSample (0, i)));
        d2 = juce::jmax (d2, std::abs (a.getSample (0, i) - c.getSample (0, i)));
    }
    check (d1 < 1.0e-4f, "repeat render identical, diff " + juce::String (d1, 6));
    check (d2 < 0.01f, "block size independent, diff " + juce::String (d2, 6));
    check (a.getMagnitude (0, a.getNumSamples()) < 1.0f && a.getRMSLevel (0, 0, a.getNumSamples()) > 0.02f,
           "level: peak " + juce::String (a.getMagnitude (0, a.getNumSamples()), 2) + " rms " + juce::String (a.getRMSLevel (0, 0, a.getNumSamples()), 3));
    wav (dir.getChildFile ("demo.wav"), a, 48000);

    // Drive と2つのフィルターの効き
    {
        KizamiProcessor q;
        juce::MemoryBlock st; p.getStateInformation (st);
        q.setStateInformation (st.getData(), (int) st.getSize());
        q.setRateAndBufferSizeDetails (48000, 512);
        for (auto* id : { "pump", "drive", "highpass", "pitch" }) set (q, id, 0);
        set (q, "filter", 1); set (q, "gate", 1);
        auto bands = [&]
        {
            auto o = fresh (q, 512);
            double lowE = 0, highE = 0, lp = 0, s1 = 0, s2 = 0;
            for (int i = 0; i < o.getNumSamples(); ++i)
            {
                const double s = o.getSample (0, i);
                lp += (s - lp) * 0.09;             // 約 700Hz で分ける
                lowE += lp * lp; const double d = s - 2 * s1 + s2; highE += d * d; s2 = s1; s1 = s;   // 高域は2階差分で見る
            }
            const float rms = o.getRMSLevel (0, 0, o.getNumSamples()), pk = o.getMagnitude (0, o.getNumSamples());
            return std::array<double, 4> { 10 * std::log10 (lowE), 10 * std::log10 (highE), 20 * std::log10 (rms), 20 * std::log10 (pk) };
        };
        const auto dry = bands();
        set (q, "filter", 0.2f); const auto lp = bands(); set (q, "filter", 1);
        set (q, "highpass", 0.8f); const auto hp = bands(); set (q, "highpass", 0);
        check (lp[1] < dry[1] - 12, "low pass cuts highs by " + juce::String (dry[1] - lp[1], 1) + " dB");
        check (hp[0] < dry[0] - 12, "high pass cuts lows by " + juce::String (dry[0] - hp[0], 1) + " dB");
        for (float d : { 0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            set (q, "drive", d);
            const auto r = bands();
            std::cout << "      drive " << d << ": rms " << juce::String (r[2], 1) << " dB, peak " << juce::String (r[3], 1)
                      << " dB, crest " << juce::String (r[3] - r[2], 1) << " dB, highs " << juce::String (r[1] - r[0] - dry[1] + dry[0], 1) << " dB" << std::endl;
            check (r[3] < 0, "drive stays below 0 dB");
        }
    }

    // 保存 → 元ファイルを消す → 復元
    juce::MemoryBlock state;
    p.getStateInformation (state);
    std::cout << "state bytes " << state.getSize() << std::endl;
    const auto moved = dir.getChildFile ("moved.wav");
    moved.deleteFile(); file.moveFileTo (moved);
    {
        KizamiProcessor q;
        q.setRateAndBufferSizeDetails (48000, 512);
        q.setStateInformation (state.getData(), (int) state.getSize());
        auto r = fresh (q, 512);
        float d = 0;
        for (int i = 0; i < a.getNumSamples(); ++i) d = juce::jmax (d, std::abs (a.getSample (0, i) - r.getSample (0, i)));
        check (d < 0.002f, "restored without the original file, diff " + juce::String (d, 6));
        shot (q, dir.getChildFile ("missing.png"));
        for (int cut : { 0, 3, 9, 300, (int) state.getSize() / 2 }) q.setStateInformation (state.getData(), cut);
        check (true, "truncated state does not crash");
    }
    moved.moveFileTo (file);

    // WAV 書き出し: 形式、長さ、中身
    {
        auto wait = [&] { for (int i = 0; i < 400 && p.exportState == KizamiProcessor::ExportState::busy; ++i) pump (25); return p.exportState == KizamiProcessor::ExportState::done; };
        const auto f = dir.getChildFile ("export.wav");
        const double keep = h.bpm; h.bpm = 120;
        const auto live = fresh (p, 512);   // 1小節目を捨てた後の音
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        bool formatOk = true, soundOk = true; double worstLevel = 0;
        for (int bits : { 16, 24, 32 }) for (int rate : { 44100, 48000 })
        {
            p.exportAudio (f, { false, bits, 320, rate, 1 });
            formatOk &= wait();
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
            if (r == nullptr) { formatOk = false; continue; }
            formatOk &= (int) r->bitsPerSample == bits && r->usesFloatingPointData == (bits == 32) && r->sampleRate == rate
                     && r->numChannels == 2 && r->lengthInSamples == rate * 2;          // 120BPM の1小節 = 2秒
            juce::AudioBuffer<float> b (2, (int) r->lengthInSamples);
            r->read (&b, 0, b.getNumSamples(), 0, true, true);
            worstLevel = juce::jmax (worstLevel, (double) std::abs (juce::Decibels::gainToDecibels (b.getRMSLevel (0, 0, b.getNumSamples()) / live.getRMSLevel (0, 0, 96000))));
            if (rate == 48000)
            {
                float d = 0;
                for (int i = 0; i < 96000; ++i) d = juce::jmax (d, std::abs (b.getSample (0, i) - live.getSample (0, i)));
                std::cout << "      " << bits << " bit: largest difference from playback " << juce::String (juce::Decibels::gainToDecibels (d, -200.0f), 1) << " dB" << std::endl;
                soundOk &= d < (bits == 16 ? 5.0f / 32768.0f : 2.0e-4f);
            }
        }
        check (formatOk, "WAV export: 6 combinations of bit depth and sample rate, exact loop length");
        check (soundOk && worstLevel < 0.5, "WAV export matches playback, level within " + juce::String (worstLevel, 2) + " dB at every rate");
        p.exportAudio (juce::File (dir.getFullPathName() + "/no_such_folder/x.wav"), {});
        check (! wait() && p.exportState == KizamiProcessor::ExportState::failed, "unwritable folder reports an error");
        h.bpm = keep;
        set (p, "mute", 0);
    }

    // ドラム
    {
        KizamiProcessor q;
        q.setRateAndBufferSizeDetails (48000, 512); q.prepareToPlay (48000, 512);
        h.bpm = 120;
        check (q.areDrumsEmpty() && ! q.hasSomethingToExport(), "drums start empty");
        for (int d = 0; d < kizami::numDrums; ++d)
        {
            KizamiProcessor w; w.setRateAndBufferSizeDetails (48000, 480); w.prepareToPlay (48000, 480);
            for (int b = 0; b < (d < 8 && d != 4 ? 4 : 1); b += 2) w.setDrumStep (d, b * 4 + 2, true);
            h.ppq = 0; auto o = run (w, h, 4, 480);
            bool ok = true;
            for (int b = 0; b < (d < 8 && d != 4 ? 4 : 1); b += 2)
            {
                const int at = b * 24000 + 12000; int i = at - 2000; while (i < at + 2000 && std::abs (o.getSample (0, i)) < (d == 7 ? 2.0e-4f : 1.0e-3f)) ++i;
                ok &= i >= at - 1 && i < at + 200;
            }
            const auto wv = w.getView().drums[(size_t) d];
            check (ok, juce::String (wv.name) + ": on time, peak " + juce::String (juce::Decibels::gainToDecibels (o.getMagnitude (0, o.getNumSamples())), 1) + " dB");
        }
        for (int type = 0; type < kizami::numSounds; ++type)
        {
            const auto c = kizami::synthDrum (type);
            const int n = c->audio.getNumSamples();
            check (std::abs (c->audio.getMagnitude (0, n) - 0.8f) < 0.01f && c->audio.getRMSLevel (0, n - 240, 240) < (type < 8 ? 5.0e-2f : 1.0e-3f)
                   && c->audio.getRMSLevel (0, 0, n / 4) > c->audio.getRMSLevel (0, n / 2, n / 4) * 3.0f, juce::String (kizami::drumNames[type]) + " rings and fades to silence");
            wav (dir.getChildFile (juce::String (kizami::drumNames[type]) + ".wav"), c->audio, 48000);
        }
        for (int k = 0; k < 30; ++k) q.shuffleDrums();
        {   // どの行のどのマスにも、偏りなく入るか
            int count[kizami::numDrums][16] {}, sameHalf = 0, low = 99999, high = 0;
            for (int k = 0; k < 4000; ++k)
            {
                q.shuffleDrums(); bool half = true;
                for (int d2 = 0; d2 < kizami::numDrums; ++d2) for (int i = 0; i < 16; ++i) { const int v = q.engine.drumSteps[(size_t) d2][(size_t) i]; count[d2][i] += v; half &= v == q.engine.drumSteps[(size_t) d2][(size_t) (i % 8)]; }
                sameHalf += half;
            }
            for (auto& row : count) for (int c : row) { low = juce::jmin (low, c); high = juce::jmax (high, c); }
            check (low > 850 && high < 1150 && sameHalf == 0, "drum shuffle is evenly random, " + juce::String (low / 40.0, 1) + " to " + juce::String (high / 40.0, 1) + " % per step");
        }

        // エフェクトは別々: サンプル側を全部動かしても、ドラムだけの音は変わらない
        const auto a1 = fresh (q, 512);
        for (auto* id : { "pump", "drive", "highpass" }) set (q, id, 1);
        set (q, "filter", 0); set (q, "pitch", 7); set (q, "volume", -20); set (q, "mute", 1);
        const auto a2 = fresh (q, 512);
        float d = 0; for (int i = 0; i < a1.getNumSamples(); ++i) d = juce::jmax (d, std::abs (a1.getSample (0, i) - a2.getSample (0, i)));
        check (d < 1.0e-6f, "sample effects leave the drums untouched");
        set (q, "d_drive", 0.8f); set (q, "d_filter", 0.4f);
        const auto a3 = fresh (q, 512);
        d = 0; for (int i = 0; i < a1.getNumSamples(); ++i) d = juce::jmax (d, std::abs (a1.getSample (0, i) - a3.getSample (0, i)));
        check (d > 0.05f, "drum effects work");

        // 自分の音・切れ端から作った音・設定を保存して復元
        const auto hit = dir.getChildFile (juce::String (juce::CharPointer_UTF8 ("太鼓.wav")));
        { juce::AudioBuffer<float> b (2, 12000); b.clear(); for (int i = 3000; i < 12000; ++i) for (int c = 0; c < 2; ++c) b.setSample (c, i, 0.5f * std::sin (i * 0.02f) * std::exp (-(i - 3000) / 2000.0f)); wav (hit, b, 44100); }
        q.loadDrum (5, hit); q.openFile (file); pump (900); q.setDrumFromSlice (6, 2); pump (150);
        for (int i = 0; i < 16; i += 5) { q.setDrumStep (5, i, true); q.setDrumStep (6, i + 1, true); }
        q.engine.drumTune[5] = -3; q.engine.drumLevelDb[6] = -7;
        bothBars (q, 2); bothSteps (q, 32);
        const auto v1 = q.getView();
        check (v1.drums[5].builtIn < 0 && v1.drums[5].clip->audio.getNumSamples() < 9200 && v1.drums[6].name == "Slice 3", "own sample loads with its silence trimmed, slice becomes a hit");
        const auto before = fresh (q, 512);
        juce::MemoryBlock st; q.getStateInformation (st);
        KizamiProcessor u; u.setRateAndBufferSizeDetails (48000, 512); u.setStateInformation (st.getData(), (int) st.getSize());
        const auto after = fresh (u, 512);
        d = 0; for (int i = 0; i < before.getNumSamples(); ++i) d = juce::jmax (d, std::abs (before.getSample (0, i) - after.getSample (0, i)));
        q.setDrumBuiltIn (9, 11); { juce::MemoryBlock z; q.getStateInformation (z); KizamiProcessor y; y.setStateInformation (z.getData(), (int) z.getSize()); check (y.getView().drums[9].name == "China", "cymbal choice saved and restored"); }
        check (d < 2.0e-3f && u.getView().drums[5].name == v1.drums[5].name, "drums saved and restored, diff " + juce::String (d, 5));

        // 両方を混ぜた書き出しと、繰り返し
        set (q, "mute", 0); set (q, "volume", 0);
        const auto f = dir.getChildFile ("mix.wav");
        q.exportAudio (f, { false, 24, 320, 48000, 4 });
        for (int i = 0; i < 400 && q.exportState == KizamiProcessor::ExportState::busy; ++i) pump (25);
        std::unique_ptr<juce::AudioFormatReader> r (q.formats.createReaderFor (f));
        bool same = r != nullptr && r->lengthInSamples == 4 * 4 * 48000;     // 2小節 = 4秒 を4回
        if (same)
        {
            juce::AudioBuffer<float> x (2, (int) r->lengthInSamples); r->read (&x, 0, x.getNumSamples(), 0, true, true);
            for (int i = 0; i < 4 * 48000; ++i) same &= x.getSample (0, i) == x.getSample (0, i + 8 * 48000);
            same &= x.getMagnitude (0, x.getNumSamples()) <= 1.0f;
        }
        check (same, "mixed export repeats four times and stays below 0 dB");
        // 小節数が違うとき: サンプル2小節、ドラム3小節 → 6小節で一巡
        q.setBars (1, 3); q.setBars (0, 2);
        for (int i = 0; i < 64; ++i) q.setStep (i, i == 40 ? 0 : -1);
        for (int d2 = 0; d2 < kizami::numDrums; ++d2) for (int i = 0; i < 96; ++i) q.setDrumStep (d2, i, d2 == 0 && i == 80);
        check (q.getBars (0) == 2 && q.getBars (1) == 3 && q.getExportInfo().bars == 6, "2 bars against 3 bars loop every 6 bars");
        for (auto* id : { "pump", "highpass", "d_drive", "drive" }) set (q, id, 0);
        set (q, "filter", 1); set (q, "d_filter", 1);
        auto onsets = [&] (const char* muted) { set (q, muted, 1); h.ppq = 0; h.playing = false; run (q, h, 1, 512); h.playing = true; auto o = run (q, h, 48, 512); set (q, muted, 0);
            std::vector<int> v; int quietFor = 99999; for (int i = 0; i < o.getNumSamples(); ++i) { if (std::abs (o.getSample (0, i)) > 1.0e-3f) { if (quietFor > 20000) v.push_back (juce::roundToInt (i / 24000.0 * 8)); quietFor = 0; } else ++quietFor; } return v; };
        check (onsets ("d_mute") == std::vector<int> ({ 40, 104, 168, 232, 296, 360 }), "sample layer repeats every 2 bars");
        check (onsets ("mute") == std::vector<int> ({ 80, 176, 272, 368 }), "drum layer repeats every 3 bars");
        juce::MemoryBlock st2; q.getStateInformation (st2); KizamiProcessor u2; u2.setStateInformation (st2.getData(), (int) st2.getSize());
        check (u2.getBars (0) == 2 && u2.getBars (1) == 3 && u2.engine.drumSteps[0][80] == 1, "separate bar counts saved and restored");

        // 分割数が違うとき: サンプル12分割、ドラム32分割
        q.setStepsPerBar (0, 12); q.setStepsPerBar (1, 32);
        check (q.getStepsPerBar (0) == 12 && q.getStepsPerBar (1) == 32 && q.getExportInfo().bars == 6, "12 steps against 32 steps");
        for (int i = 0; i < 24; ++i) q.setStep (i, i == 5 ? 0 : -1);
        for (int d2 = 0; d2 < kizami::numDrums; ++d2) for (int i = 0; i < 96; ++i) q.setDrumStep (d2, i, d2 == 0 && i == 37);
        auto times = [&] (const char* muted, int block) { set (q, muted, 1); h.ppq = 0; h.playing = false; run (q, h, 1, block); h.playing = true; auto o = run (q, h, 24, block); set (q, muted, 0);
            std::vector<int> v; int quietFor = 99999; for (int i = 0; i < o.getNumSamples(); ++i) { if (std::abs (o.getSample (0, i)) > 1.0e-4f) { if (quietFor > 20000) v.push_back (i); quietFor = 0; } else ++quietFor; } return v; };
        auto near = [] (const std::vector<int>& v, std::initializer_list<double> beats) { size_t k = 0; if (v.size() != beats.size()) return false; for (double b : beats) if (std::abs (v[k++] - b * 24000) > 48) return false; return true; };
        for (int block : { 64, 480, 2048 })
            check (near (times ("d_mute", block), { 5 / 3.0, 8 + 5 / 3.0, 16 + 5 / 3.0 }) && near (times ("mute", block), { 4.625, 16.625 }), "each layer keeps its own step grid, block " + juce::String (block));
        juce::MemoryBlock st3; q.getStateInformation (st3); KizamiProcessor u3; u3.setStateInformation (st3.getData(), (int) st3.getSize());
        check (u3.getStepsPerBar (0) == 12 && u3.getStepsPerBar (1) == 32 && u3.engine.steps[5] == 0 && u3.engine.drumSteps[0][37] == 1, "separate step counts saved and restored");
        q.setStepsPerBar (0, 16); q.undoSteps(); check (q.getStepsPerBar (0) == 12 && q.getStepsPerBar (1) == 32, "undo keeps the other layer");
        {   // 0.5 のデータ (drumPerBar がない) は、ドラムも共通の分割数で読む
            auto text = juce::String::fromUTF8 (static_cast<const char*> (st3.getData()) + 8, juce::ByteOrder::littleEndianInt (static_cast<const char*> (st3.getData()) + 4));
            const int head = text.getNumBytesAsUTF8(); text = text.replace (" drumPerBar=\"32\"", "").replace (" perBar=\"12\"", " perBar=\"8\"");
            juce::MemoryOutputStream m; m.write ("KZM1", 4); m.writeInt ((int) text.getNumBytesAsUTF8()); m.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
            m.write (static_cast<const char*> (st3.getData()) + 8 + head, st3.getSize() - 8 - (size_t) head);
            KizamiProcessor u4; u4.setStateInformation (m.getData(), (int) m.getDataSize());
            check (u4.getStepsPerBar (0) == 8 && u4.getStepsPerBar (1) == 8, "opens a project saved by 0.5");
        }

        // つないだ音
        {
            using P = KizamiProcessor;
            KizamiProcessor w; w.setRateAndBufferSizeDetails (48000, 512); w.prepareToPlay (48000, 512);
            w.openFile (file); pump (900); w.setSelection (8, 4); pump (400);
            for (auto* id : { "pump", "drive" }) set (w, id, 0);
            set (w, "gate", 1);
            const double keepBpm = h.bpm; h.bpm = 120; h.num = 4;
            auto level = [] (const juce::AudioBuffer<float>& o, double from, double to) { return o.getRMSLevel (0, (int) (from * 48000), (int) ((to - from) * 48000)); };
            auto play = [&] { h.ppq = 0; h.playing = false; run (w, h, 1, 512); h.playing = true; return run (w, h, 4, 512); };   // 2秒
            auto p1 = w.getPattern(); P::place (p1, 0, 0, 0); w.applyPattern (p1);
            const auto single = play();
            P::drawLong (p1, 0, 0, 0, 7); w.applyPattern (p1);
            const auto tied = play();
            check (level (single, 0.6, 0.95) < 1.0e-4f && level (tied, 0.6, 0.95) > 0.02f && level (tied, 1.02, 1.9) < 1.0e-4f, "linked slice holds for 8 steps, then stops");
            P::erase (p1, 0, 0, 5); check (std::all_of (p1.steps.begin(), p1.steps.end(), [] (int v) { return v == kizami::rest; }), "erasing any part removes the whole note");
            P::drawLong (p1, 0, 7, 0, 15); w.applyPattern (p1);
            const auto looped = play();
            float low = 1, jump = 0;
            for (int k = 1; k < 38; ++k) low = juce::jmin (low, level (looped, k * 0.05, k * 0.05 + 0.05));
            for (int k = 4800; k < 90000; ++k) jump = juce::jmax (jump, std::abs (looped.getSample (0, k) - looped.getSample (0, k - 1)));
            float normal = 0; for (int k = 2400; k < 20000; ++k) normal = juce::jmax (normal, std::abs (looped.getSample (0, k) - looped.getSample (0, k - 1)));
            check (low > 0.02f && jump < normal * 1.3f, "last slice keeps sounding by looping, without a click");
            set (w, "gate", 0.5f); const auto gated = play(); set (w, "gate", 1);
            check (level (gated, 1.85, 1.92) > 0.02f && level (gated, 1.95, 1.99) < 1.0e-3f, "gate shortens only the last linked step");

            // ドラム: 2マスつなぐと 0.25秒で止まる。DECAY を絞ってもその間は鳴る
            auto p2 = w.getPattern(); P::erase (p2, 0, 7, 0); P::place (p2, 1, 0, 0); w.applyPattern (p2);
            const auto open = play();
            P::link (p2, 1, 0, 1); w.applyPattern (p2);
            const auto cut = play();
            set (w, "d_gate", 0.05f); const auto kept = play();
            check (level (open, 0.27, 0.35) > 1.0e-3f && level (cut, 0.27, 0.35) < 1.0e-5f && level (kept, 0.15, 0.24) > 0.5f * level (cut, 0.15, 0.24), "linked drum hit is held for its length");

            // 編集
            auto p3 = w.getPattern(); P::erase (p3, 1, 0, 0);
            P::place (p3, 0, 2, 3); P::place (p3, 0, 2, 4); P::link (p3, 0, 2, 4); P::link (p3, 0, 2, 5);
            check (P::cellAt (p3, 0, 2, 3) == P::Cell::start && P::cellAt (p3, 0, 2, 4) == P::Cell::held && P::cellAt (p3, 0, 2, 5) == P::Cell::held, "clicks join neighbours");
            w.applyPattern (p3); w.setStepsPerBar (0, 32); auto p4 = w.getPattern();
            check (p4.steps[6] == 2 && P::cellAt (p4, 0, 2, 11) == P::Cell::held && P::cellAt (p4, 0, 2, 12) == P::Cell::empty, "length survives a change of steps");
            w.setStepsPerBar (0, 16); check (w.getPattern().steps == p3.steps, "and back");
            P::place (p3, 0, 5, 4); check (P::cellAt (p3, 0, 2, 3) == P::Cell::start && p3.steps[4] == 5 && p3.steps[5] == kizami::rest, "a new note cuts a long one");
            P::drawLong (p3, 1, 4, 2, 6); P::link (p3, 1, 4, 5); check (P::cellAt (p3, 1, 4, 5) == P::Cell::start && P::cellAt (p3, 1, 4, 6) == P::Cell::held, "a click inside splits it");
            w.applyPattern (p3); juce::MemoryBlock st5; w.getStateInformation (st5);
            KizamiProcessor x; x.setStateInformation (st5.getData(), (int) st5.getSize());
            check (x.getPattern() == w.getPattern(), "links saved and restored");
            auto p5 = w.getPattern(); P::drawLong (p5, 0, 1, 8, 14); P::drawLong (p5, 1, 0, 0, 3); w.applyPattern (p5); w.linkMode = true;
            w.layer = 0; run (w, h, 1, 512); shot (w, dir.getChildFile ("link.png"));
            h.bpm = keepBpm;
        }

        // パッド
        {
            const double keepBpm = h.bpm; h.bpm = 120;
            KizamiProcessor w; w.setRateAndBufferSizeDetails (48000, 480); w.prepareToPlay (48000, 480);
            w.openFile (file); pump (900); w.setSelection (8, 4); pump (400);
            for (auto* id : { "pump", "drive" }) set (w, id, 0);
            auto level = [] (const juce::AudioBuffer<float>& o, double from, double to) { return o.getRMSLevel (0, (int) (from * 48000), (int) ((to - from) * 48000)); };
            h.playing = false; h.ppq = 0; run (w, h, 0.5, 480);
            w.engine.pad (false, 2, true); auto o = run (w, h, 0.4, 480); w.engine.pad (false, 2, false);
            auto tail = run (w, h, 0.4, 480);
            check (level (o, 0.02, 0.2) > 0.02f && level (tail, 0.05, 0.2) < 1.0e-4f, "hold: a pad stops when released");
            w.engine.pad (true, 8, true); o = run (w, h, 0.4, 480); check (level (o, 0.0, 0.2) > 0.005f, "drum pad plays"); w.engine.pad (true, 8, false); run (w, h, 1, 480);

            // 録音: 拍の少し前や後ろに叩いても、いちばん近いマスに入る。二度は鳴らない
            auto record = [&] (int block, bool holdOn, std::vector<std::tuple<double, bool, int, double>> hits)   // 拍, ドラムか, 行, 押す長さ (拍)
            {
                w.clearDrums(); w.clearSteps(); w.engine.holdMode = holdOn;
                w.prepareToPlay (48000, block); h.playing = true; h.ppq = 0; run (w, h, 0.25, block); w.engine.recording = true;
                juce::AudioBuffer<float> all (2, 48000 * 4); all.clear(); int at = 6000;
                while (at + block <= all.getNumSamples())
                {
                    const double now = at / 24000.0, next = (at + block) / 24000.0;
                    for (auto& [beat, drum, row, len] : hits)
                    {
                        if (beat >= now && beat < next) w.engine.pad (drum, row, true);
                        if (beat + len >= now && beat + len < next) w.engine.pad (drum, row, false);
                    }
                    const auto part = run (w, h, block / 24000.0, block);
                    all.copyFrom (0, at, part, 0, 0, juce::jmin (block, part.getNumSamples())); at += block;
                }
                w.engine.recording = false; return all;
            };
            for (int block : { 64, 480 })
            {
                const auto rec = record (block, false, { { 0.96, true, 0, 0.1 }, { 2.04, true, 0, 0.1 }, { 3.0, true, 1, 0.1 } });
                juce::String row0, row1; for (int i = 0; i < 16; ++i) { row0 << (int) w.engine.drumSteps[0][(size_t) i]; row1 << (int) w.engine.drumSteps[1][(size_t) i]; }
                int hitsHeard = 0, quiet = 99999;     // 0.9拍から1.6拍: 1回だけ鳴る
                for (int i = (int) (0.9 * 24000); i < (int) (1.6 * 24000); ++i) { const float d3 = std::abs (rec.getSample (0, i) - rec.getSample (0, i - 1)); if (d3 > 0.08f) { if (quiet > 600) ++hitsHeard; quiet = 0; } else ++quiet; }
                check (row0 == "0000100010000000" && row1 == "0000000000001000" && hitsHeard == 1, "pads record to the nearest step without a double hit, block " + juce::String (block));
            }
            record (480, true, { { 1.02, false, 3, 0.98 }, { 2.5, false, 5, 0.2 }, { 3.0, true, 4, 0.75 } });
            auto z = w.getPattern();
            check (z.steps == std::vector<int> ({ -1, -1, -1, -1, 3, -2, -2, -2, -1, -1, 5, -1, -1, -1, -1, -1 }) && z.drums[4][12] == 1 && z.drums[4][13] == -2 && z.drums[4][14] == -2 && z.drums[4][15] == -1, "hold records the length as linked steps");

            // MIDI も Click と Hold に従う: 0.05秒で鍵盤を離し、0.15秒あとにまだ鳴っているか
            for (bool drum : { false, true }) for (bool hold : { false, true })
            {
                w.clearSteps(); w.clearDrums(); w.engine.recording = false; w.engine.holdMode = hold; set (w, "gate", 1); set (w, "d_gate", 1);
                h.playing = false; run (w, h, 6, 480);
                const int ch = drum ? 10 : 1, note = drum ? 36 + 4 : 36 + 2;       // Open hat は長く鳴る
                juce::AudioBuffer<float> b (2, 9600); juce::MidiBuffer m;
                m.addEvent (juce::MidiMessage::noteOn (ch, note, 1.0f), 0); m.addEvent (juce::MidiMessage::noteOff (ch, note), 2400);
                w.processBlock (b, m);
                const bool rings = b.getMagnitude (0, 7200, 2400) > 0.0005f;
                check (rings == ! hold && b.getMagnitude (0, 0, 2400) > 0.01f, juce::String ("MIDI ") + (drum ? "drum" : "slice") + (hold ? " stops on release in Hold" : " plays through in Click"));
            }

            // 少し早めに離しても短くならず、少し遅れて離しても伸びすぎない
            for (auto [len, cells] : { std::pair<double, int> { 0.82, 4 }, { 0.98, 4 }, { 1.02, 4 }, { 1.12, 5 } })
            {
                w.clearSteps(); record (64, true, { { 1.02, false, 3, len } });
                const auto got = w.getPattern().steps; int n = 0; for (int s : got) if (s != -1) ++n;
                check (got[4] == 3 && n == cells, "hold for " + juce::String (len) + " beats records " + juce::String (n) + " steps");
            }

            // MIDI でも録音できる
            w.clearSteps(); w.clearDrums(); w.engine.holdMode = false; h.ppq = 0; run (w, h, 1.9, 480); w.engine.recording = true; run (w, h, 0.02, 480);
            { juce::AudioBuffer<float> b (2, 4800); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 36 + 6, 1.0f), 2000); m.addEvent (juce::MidiMessage::noteOn (10, 36, 1.0f), 2000); w.processBlock (b, m); h.ppq += 0.2; }
            w.engine.recording = false; z = w.getPattern(); check (z.steps[8] == 6 && z.drums[0][8] == 1, "MIDI notes record too");

            // パッドはパターンの音を切らない
            w.clearSteps(); w.clearDrums(); auto p6 = w.getPattern(); KizamiProcessor::drawLong (p6, 0, 1, 0, 15); w.applyPattern (p6); set (w, "gate", 1);
            h.playing = false; run (w, h, 1, 480); h.playing = true; h.ppq = 0; run (w, h, 0.5, 480); w.engine.pad (true, 6, true); w.engine.pad (false, 6, true); run (w, h, 0.1, 480); w.engine.holdMode = true; w.engine.pad (false, 6, false); run (w, h, 0.3, 480);
            check (w.engine.shownSlice == 1, "a pad does not cut the pattern");
            // Undo で録音ぶんをまとめて消す
            w.clearDrums(); w.clearSteps(); w.setRecording (true); h.ppq = 0; run (w, h, 0.5, 480); w.engine.pad (true, 2, true); run (w, h, 1, 480); w.engine.pad (true, 3, true); run (w, h, 0.5, 480); w.setRecording (false);
            const bool had = ! w.areDrumsEmpty(); w.undoSteps(); check (had && w.areDrumsEmpty(), "undo removes the whole take");
            w.engine.holdMode = false; w.padView = true; w.layer = 0; shot (w, dir.getChildFile ("pads.png"));
            w.layer = 1; w.preview = false; h.playing = true; h.ppq = 0; w.setDrumStep (0, 0, true); run (w, h, 0.2, 480); w.engine.recording = true; shot (w, dir.getChildFile ("pads_drums.png"));
            h.bpm = keepBpm;
        }

        // Redo と、音を消す操作
        {
            KizamiProcessor w; w.setRateAndBufferSizeDetails (48000, 480); w.prepareToPlay (48000, 480);
            const auto p0 = w.getPattern();
            w.pushUndo(); w.setDrumStep (0, 0, true); const auto p1 = w.getPattern();
            w.pushUndo(); w.setDrumStep (1, 4, true); const auto p2 = w.getPattern();
            w.undoSteps(); const bool a = w.getPattern() == p1; w.undoSteps(); const bool b = w.getPattern() == p0 && ! w.canUndo() && w.canRedo();
            w.redoSteps(); w.redoSteps(); check (a && b && w.getPattern() == p2 && ! w.canRedo(), "undo and redo walk both ways");
            w.undoSteps(); w.pushUndo(); w.setDrumStep (2, 2, true); check (! w.canRedo(), "a new edit ends redo");
            w.undoSteps(); w.redoSteps(); check ((w.getPattern().drums[2][2] == 1), "redo after a new edit");

            w.clearDrums(); w.setDrumStep (0, 0, true); w.engine.drumLevelDb[0] = -7;
            auto loud = [&] { w.engine.collectGarbage(); w.prepareToPlay (48000, 480); h.playing = true; h.ppq = 0; const auto o = run (w, h, 0.9, 480); return o.getMagnitude (0, o.getNumSamples()); };
            const float before = loud(); w.removeDrum (0); const float gone = loud();
            check (before > 0.05f && gone < 1.0e-6f && w.getView().drums[0].name == "Empty" && (w.getPattern().drums[0][0] == 1), "a removed drum is silent and keeps its steps");
            juce::MemoryBlock st6; w.getStateInformation (st6); { KizamiProcessor y; y.setStateInformation (st6.getData(), (int) st6.getSize()); check (y.getView().drums[0].clip == nullptr && y.getView().drums[1].clip != nullptr, "a removed drum stays removed after reopening"); }
            w.undoSteps(); const float back = loud(); check (std::abs (back - before) < 0.05f && w.getView().drums[0].name == "Kick", "undo brings the drum back (" + juce::String (before) + " " + juce::String (back) + " " + w.getView().drums[0].name + ")"); w.redoSteps(); check (loud() < 1.0e-6f, "redo removes it again (" + juce::String (loud(), 9) + ")");
            w.setDrumBuiltIn (0, 8); check (w.getView().drums[0].name == "Crash" && loud() > 0.01f, "an empty row takes a new sound");

            w.setNumSlices (16); w.undoSteps(); check (w.getView().numSlices == 8, "undo restores the slice count"); w.redoSteps(); check (w.getView().numSlices == 16, "redo restores the slice count");
            w.setSliceRemoved (3, true); { juce::MemoryBlock m7; w.getStateInformation (m7); KizamiProcessor y; y.setStateInformation (m7.getData(), (int) m7.getSize()); check (y.getView().removed[3] && ! y.getView().removed[4], "a removed slice stays removed after reopening"); }
            w.undoSteps(); check (! w.getView().removed[3], "undo brings the slice back");
        }

        // Bass と Sample2
        {
            using P = KizamiProcessor; using namespace kizami;
            const double keepBpm = h.bpm; const int keepNum = h.num; h.bpm = 120; h.num = 4;
            auto fresh4 = [&] (P& q, int block, double beats = 4) { q.prepareToPlay (48000, block); h.playing = true; h.ppq = 0; auto o = run (q, h, beats, block); q.engine.collectGarbage(); return o; };
            auto diff = [] (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y) { float d = 0; for (int i = 0; i < juce::jmin (x.getNumSamples(), y.getNumSamples()); ++i) d = juce::jmax (d, std::abs (x.getSample (0, i) - y.getSample (0, i))); return d; };
            // 高さ: 自己相関で周期を測る
            auto pitchOf = [] (const float* x, int n, double guess)
            {
                double best = -1e9, at = 0; std::vector<double> c;
                const int lo = (int) (48000 / guess * 0.8), hi = (int) (48000 / guess * 1.25);
                for (int lag = lo; lag <= hi; ++lag) { double v = 0; for (int i = 0; i + hi < n; ++i) v += x[i] * x[i + lag]; c.push_back (v); if (v > best) { best = v; at = lag; } }
                const int k = (int) at - lo; if (k > 0 && k + 1 < (int) c.size()) at += 0.5 * (c[(size_t) k - 1] - c[(size_t) k + 1]) / (c[(size_t) k - 1] - 2 * c[(size_t) k] + c[(size_t) k + 1]);
                return 48000 / at;
            };
            for (int snd = 0; snd < numBassSounds; ++snd)
            {
                double worst = 0, lo = 0, hi = -100, pk = 0;
                for (int n = 0; n < bassNotes; n += 5)
                {
                    BassVoice v; v.start (snd, bassLowest + n, 48000); std::vector<float> x (48000); double sum = 0; for (auto& y : x) { y = (float) v.tick (1); sum += y * y; pk = juce::jmax (pk, (double) std::abs (y)); }
                    const double hz = midiHz (bassLowest + n), got = pitchOf (x.data() + 9600, 24000, hz);
                    worst = juce::jmax (worst, std::abs (1200 * std::log2 (got / hz)));
                    const double db = 10 * std::log10 (sum / 48000); lo = juce::jmin (lo, db); hi = juce::jmax (hi, db);
                }
                check (worst < 8 && pk < 1.0, juce::String (bassNames[snd]) + " in tune within " + juce::String (worst, 1) + " cents, rms " + juce::String (lo, 1) + " to " + juce::String (hi, 1) + " dB, peak " + juce::String (juce::Decibels::gainToDecibels (pk), 1) + " dB");
            }
            KizamiProcessor w; w.setRateAndBufferSizeDetails (48000, 480); w.layer = bassLayer;
            for (auto* id : { "b_pump", "b_volume" }) set (w, id, 0);
            check (w.isPatternEmpty (bassLayer) && w.isPatternEmpty (sample2Layer) && w.getBass().root == 0 && ! w.getBass().minor, "Bass and Sample2 start empty, key of C major");
            for (int i = 0; i < 16; i += 4) w.setStep (i + 2, 9, bassLayer);
            for (int snd = 0; snd < numBassSounds; ++snd)
            {
                auto b = w.getBass(); b.sound = snd; w.setBass (b);
                const auto x = fresh4 (w, 480), y = fresh4 (w, 64);
                bool ok = true; for (int i = 0; i < 4; ++i) { const int at = i * 24000 + 12000; int k = at - 1500; while (k < at + 2000 && std::abs (x.getSample (0, k)) < 1.0e-5f) ++k; ok &= k >= at - 1 && k < at + 120; }
                check (ok && diff (x, y) < 1.0e-5f, juce::String (bassNames[snd]) + " plays on time, block size independent (" + juce::String (diff (x, y), 7) + ")");
                wav (dir.getChildFile ("Bass " + juce::String (bassNames[snd]) + ".wav"), x, 48000);
            }
            // Acid: つないだ音のすぐ次は、弾き直さずに滑る
            {
                auto p1 = w.getPattern(); std::fill (p1.bass.begin(), p1.bass.end(), (int) rest); P::drawLong (p1, bassLayer, 9, 0, 3); P::place (p1, bassLayer, 21, 4); w.applyPattern (p1);
                const auto x = fresh4 (w, 480); const int at = 24000;
                float gap = 1; for (int i = at - 4800; i < at + 4800; i += 960) gap = juce::jmin (gap, x.getMagnitude (0, i, 960));
                const double before = pitchOf (x.getReadPointer (0, 9600), 9600, midiHz (33)), after = pitchOf (x.getReadPointer (0, at + 1200 * 3), 2200, midiHz (45));
                check (gap > 0.05f && std::abs (before - 55) < 1.5 && after > 100 && after < 112, "Acid slides from " + juce::String (before, 1) + " to " + juce::String (after, 1) + " Hz without a gap");
                auto b = w.getBass(); b.sound = 0; w.setBass (b); check (std::abs (pitchOf (fresh4 (w, 480).getReadPointer (0, at + 600), 4000, 110) - 110) < 1.5, "the other sounds start the next note afresh");
            }
            // キー
            {
                P::BassSettings am { 1, 9, true, false }, cm { 1, 0, true, false }, c { 1, 0, false, false }, all = am; all.allNotes = true;
                check (w.bassRows (false).size() == 14 && P::noteName (9) == "A0" && P::inKey (am, 9) && ! P::inKey (am, 10), "14 notes in the key, 24 in all");
                check (P::moveToKey (9, am, cm) == 12 && P::moveToKey (12, am, cm) == 15 && P::moveToKey (0, c, am) >= 0, "notes keep their degree when the key changes");
                bool in = true; for (int root = 0; root < 12; ++root) for (bool minor : { false, true }) for (int n : w.bassRows (false)) { P::BassSettings to { 1, root, minor, false }; const int m = P::moveToKey (n, w.getBass(), to); in &= m >= 0 && m < bassNotes && P::inKey (to, m); }
                check (in, "every note stays in the key and in range, for 24 keys");
                w.clearSteps (bassLayer); w.setStep (0, 9, bassLayer); auto b = w.getBass(); b.root = 3; w.setBass (b);
                check (w.engine.bass.steps[0] == 12, "changing the key moves the line"); w.undoSteps(); check (w.engine.bass.steps[0] == 9 && w.getBass().root == 0, "undo restores key and notes");
                b = w.getBass(); b.allNotes = true; w.setBass (b); check (w.bassRows (false).size() == 24, "all notes"); w.undoSteps();
                bool ok = true; for (int k = 0; k < 200; ++k) { w.shuffle (bassLayer); for (int i = 0; i < 16; ++i) { const int n = w.engine.bass.steps[(size_t) i]; ok &= n < 0 || P::inKey (w.getBass(), n); } }
                check (ok, "bass shuffle stays in the key");
            }
            {
                juce::StringArray names; for (int i = 0; i < 12; ++i) names.add (P::keyName (i));
                check (names.joinIntoString (", ") == "C major (A minor), Db major (Bb minor), D major (B minor), Eb major (C minor), E major (C# minor), F major (D minor), Gb major (Eb minor), G major (E minor), Ab major (F minor), A major (F# minor), Bb major (G minor), B major (G# minor)", names.joinIntoString (", "));
                check (P::noteName (3, 3) == "Eb0" && P::noteName (6, 7) == "F#0" && P::noteName (10, 5) == "Bb0", "notes are spelt like the key");
            }
            // Sample2 は Sample と独立
            KizamiProcessor q; q.setRateAndBufferSizeDetails (48000, 480); q.prepareToPlay (48000, 480);
            q.openFile (file); pump (700); q.layer = sample2Layer; q.openFile (file); pump (700); q.setSelection (15, 2); pump (500); q.setNumSlices (4);
            check (q.getView (0).numSlices == 8 && q.getView (1).numSlices == 4 && std::abs (q.getView (1).start - 15) < 0.01 && std::abs (q.getView (0).start - 15) > 1, "Sample2 has its own range and slices");
            for (auto* id : { "pump", "drive", "s2_pump", "s2_drive" }) set (q, id, 0);
            for (int i = 0; i < 16; i += 4) { q.setStep (i, i / 4, sampleLayer); q.setStep (i + 2, i / 4, sample2Layer); }
            for (int i = 0; i < 16; i += 2) q.setStep (i, 9 + i % 3, bassLayer);
            q.setDrumStep (0, 0, true);
            auto solo = [&] (int l) { for (int k = 0; k < numLayers; ++k) set (q, (juce::String (P::prefix[k]) + "mute").toRawUTF8(), k != l); auto o = fresh4 (q, 480); for (int k = 0; k < numLayers; ++k) set (q, (juce::String (P::prefix[k]) + "mute").toRawUTF8(), 0); return o; };
            const auto a0 = solo (0), a1 = solo (1), a2 = solo (2), a3 = solo (3), mix = fresh4 (q, 480);
            float d = 0; for (int i = 0; i < mix.getNumSamples(); ++i) { const float sum = a0.getSample (0, i) + a1.getSample (0, i) + a2.getSample (0, i) + a3.getSample (0, i); if (std::abs (sum) < 0.8f) d = juce::jmax (d, std::abs (sum - mix.getSample (0, i))); }
            check (d < 1.0e-4f && a2.getMagnitude (0, 90000) > 0.05f && a3.getMagnitude (0, 90000) > 0.05f, "four layers add up, diff " + juce::String (d, 6));
            q.setBars (bassLayer, 2); q.setBars (sample2Layer, 3); check (q.getExportInfo().bars == 6, "export covers every layer"); q.undoSteps(); q.undoSteps();
            set (q, "s2_reverb", 0.4f); set (q, "b_drive", 0.3f);
            // 保存と復元、書き出し
            const auto before = fresh4 (q, 480, 8); juce::MemoryBlock st; q.getStateInformation (st);
            { P u; u.setRateAndBufferSizeDetails (48000, 480); u.setStateInformation (st.getData(), (int) st.getSize()); const float e = diff (before, fresh4 (u, 480, 8)); check (e < 2.0e-3f && u.getView (1).numSlices == 4, "four layers saved and restored, diff " + juce::String (e, 6));
              // 0.11 の形 (Bass も Sample2 もない) にして開く
              auto text = juce::String::fromUTF8 (static_cast<const char*> (st.getData()) + 8, juce::ByteOrder::littleEndianInt (static_cast<const char*> (st.getData()) + 4));
              const int head = 8 + (int) text.getNumBytesAsUTF8(); auto xml = juce::parseXML (text); const int bytes = xml->getIntAttribute ("audioBytes"); xml->removeAttribute ("audioBytes");
              for (auto* n : { "BASS", "SAMPLE2" }) xml->removeChildElement (xml->getChildByName (n), true);
              text = xml->toString (juce::XmlElement::TextFormat().singleLine()); juce::MemoryOutputStream m; m.write ("KZM1", 4); m.writeInt ((int) text.getNumBytesAsUTF8()); m.write (text.toRawUTF8(), text.getNumBytesAsUTF8()); m.write (static_cast<const char*> (st.getData()) + head, (size_t) bytes);
              u.setStateInformation (m.getData(), (int) m.getDataSize()); u.engine.collectGarbage();
              check (u.getView (0).clip != nullptr && u.getView (1).clip == nullptr && u.isPatternEmpty (bassLayer) && u.isPatternEmpty (sample2Layer), "opens a project saved by 0.11");
              for (auto* id : { "d_mute", "mute" }) set (u, id, 1); check (fresh4 (u, 480).getMagnitude (0, 90000) < 1.0e-5f, "the old project adds no new sound");
              for (int cut : { 9, 500, (int) st.getSize() / 2, (int) st.getSize() - 5000 }) u.setStateInformation (st.getData(), cut); check (true, "truncated four-layer state does not crash"); }
            const auto f = dir.getChildFile ("four.wav"); q.exportAudio (f, { false, 24, 320, 48000, 1 });
            for (int i = 0; i < 400 && q.exportState == P::ExportState::busy; ++i) pump (25);
            { std::unique_ptr<juce::AudioFormatReader> r (q.formats.createReaderFor (f)); juce::AudioBuffer<float> x (2, r != nullptr ? (int) r->lengthInSamples : 1); if (r != nullptr) r->read (&x, 0, x.getNumSamples(), 0, true, true);
              juce::AudioBuffer<float> second (2, 96000); for (int c = 0; c < 2; ++c) second.copyFrom (c, 0, before, c, 96000, 96000);
              check (x.getNumSamples() == 96000 && diff (x, second) < 1.0e-3f, "four-layer export matches playback, diff " + juce::String (diff (x, second), 6)); }
            // MIDI チャンネル、録音
            {
                P k; k.setRateAndBufferSizeDetails (48000, 480); k.prepareToPlay (48000, 480); set (k, "b_pump", 0); h.playing = false; run (k, h, 1, 480);
                auto hit = [&] (int ch, int note) { juce::AudioBuffer<float> b (2, 4800); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (ch, note, 1.0f), 0); k.processBlock (b, m); return b.getMagnitude (0, 4800); };
                check (hit (1, 33) < 1.0e-5f && hit (2, 33) > 0.05f && k.engine.bass.shown == 9, "MIDI channel 2 plays the bass");
                k.engine.pad (bassLayer, 12, true); { juce::AudioBuffer<float> b (2, 4800); juce::MidiBuffer m; k.processBlock (b, m); check (b.getMagnitude (0, 4800) > 0.05f && k.engine.bass.shown == 12, "bass pads play"); }
                k.engine.holdMode = true; k.engine.recording = true; h.playing = true; h.ppq = 0; run (k, h, 1.0, 480); k.engine.pad (bassLayer, 4, true); run (k, h, 0.9, 480); k.engine.pad (bassLayer, 4, false); run (k, h, 0.5, 480);
                check (k.engine.bass.steps[4] == 4 && k.engine.bass.steps[7] == held && k.engine.bass.steps[8] == rest, "Rec writes held bass notes");
            }
            // 使っていないレイヤーは負荷にならない
            {
                P k; k.setRateAndBufferSizeDetails (48000, 480); k.prepareToPlay (48000, 480); k.setDrumStep (0, 0, true); h.playing = true; h.ppq = 0; run (k, h, 16, 480);
                auto time = [&] { const double t0 = juce::Time::getMillisecondCounterHiRes(); run (k, h, 40, 480); return (juce::Time::getMillisecondCounterHiRes() - t0) / 20000 * 100; };
                const double drumsOnly = time(); std::cout << "      load: drums only " << juce::String (drumsOnly, 2) << " %"; set (q, "reverb", 0.3f); h.ppq = 0; run (q, h, 4, 480);
                const double t0 = juce::Time::getMillisecondCounterHiRes(); run (q, h, 40, 480); std::cout << ", four layers " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 20000 * 100, 2) << " % of one core" << std::endl;
            }
            // 画面
            for (int i = 0; i < 16; ++i) q.setStep (i, i % 3 == 0 ? 9 + (i * 5) % 12 : -1, bassLayer);
            { auto b = q.getBass(); b.sound = 3; q.setBass (b); auto p1 = q.getPattern(); for (auto& v : p1.bass) if (v >= 0) v = P::moveToKey (v, b, b); P::drawLong (p1, bassLayer, 9, 9, 11); q.applyPattern (p1); }
            q.layer = bassLayer; h.playing = false; shot (q, dir.getChildFile ("bass.png")); { auto b = q.getBass(); b.allNotes = true; q.setBass (b); } q.padView = true; shot (q, dir.getChildFile ("bass_pads_all.png")); { auto b = q.getBass(); b.allNotes = false; q.setBass (b); } shot (q, dir.getChildFile ("bass_pads.png")); q.padView = false;
            q.layer = sample2Layer; shot (q, dir.getChildFile ("sample2.png"));
            h.bpm = keepBpm; h.num = keepNum;
        }

        // XY ページ
        {
            using P = KizamiProcessor; using namespace kizami;
            const double keepBpm = h.bpm; const int keepNum = h.num; h.bpm = 120; h.num = 4;
            auto diff = [] (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y, int from = 0, int to = 1 << 30) { float d = 0; for (int i = from; i < juce::jmin (to, x.getNumSamples(), y.getNumSamples()); ++i) d = juce::jmax (d, std::abs (x.getSample (0, i) - y.getSample (0, i)), std::abs (x.getSample (1, i) - y.getSample (1, i))); return d; };
            auto fill = [&] (P& w) { w.setRateAndBufferSizeDetails (48000, 480); w.prepareToPlay (48000, 480); w.setDrumStep (0, 0, true); w.setDrumStep (0, 8, true); w.setDrumStep (3, 4, true); w.setDrumStep (3, 12, true); w.setDrumStep (8, 0, true); w.layer = bassLayer; for (int i = 0; i < 16; i += 2) w.setStep (i, 9, bassLayer); };
            auto play = [&] (P& w, int block, double beats) { w.prepareToPlay (48000, block); h.playing = true; h.ppq = 0; return run (w, h, beats, block); };
            auto touch = [&] (P& w, int type, float x, float y) { set (w, "xy_effect", (float) type); set (w, "xy_x", x); set (w, "xy_y", y); set (w, "xy_on", type >= 0 ? 1.0f : 0.0f); };
            P w; fill (w);
            const auto dry = play (w, 480, 4); const float base = diff (dry, play (w, 333, 4)); std::cout << "      block size difference without XY " << juce::String (base, 6) << std::endl;
            for (int type = 0; type < numXy; ++type)
            {
                float most = 0, change = 9, blocks = 0; bool finite = true;
                for (float x : { 0.05f, 0.3f, 0.62f, 0.95f }) for (float y : { 0.1f, 0.6f, 1.0f })
                {
                    touch (w, type, x, y); const auto a = play (w, 480, 4), b = play (w, 333, 4);
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < a.getNumSamples(); ++i) finite &= std::isfinite (a.getSample (c, i));
                    most = juce::jmax (most, w.engine.peakBeforeLimit); change = juce::jmin (change, diff (a, dry)); blocks = juce::jmax (blocks, diff (a, b));
                }
                check (finite && change > 0.02f && blocks < (type == xyCrush ? 0.06f : base * 4), juce::String (xyNames[type]) + " changes the sound by at least " + juce::String (change, 3) + ", block size independent (" + juce::String (blocks, 6) + ")");
                touch (w, type, 0.62f, 0.75f); wav (dir.getChildFile ("XY " + juce::String (xyNames[type]) + ".wav"), play (w, 480, 4), 48000);
            }
            set (w, "xy_on", 0);
            // 触れて離すと、元の音にぴったり戻る
            for (int type = 0; type < numXy; ++type)
            {
                P k; k.setRateAndBufferSizeDetails (48000, 480); k.prepareToPlay (48000, 480); k.setDrumStep (0, 0, true); h.playing = true; h.ppq = 0; touch (k, type, 0.3f, 0.9f); run (k, h, 2, 480); set (k, "xy_on", 0); run (k, h, 62, 480);
                const auto after = run (k, h, 4, 480); set (k, "xy_effect", 0); const auto plain = play (k, 480, 4);
                check (diff (after, plain) < 1.0e-4f, juce::String (xyNames[type]) + " leaves nothing behind after release, diff " + juce::String (diff (after, plain), 6));
            }
            {   // Loop: 1拍の途中で触れると、その拍の頭からの音を 1/8 ごとに繰り返す
                P k; fill (k); k.prepareToPlay (48000, 480); h.playing = true; h.ppq = 0; run (k, h, 2.1, 480); touch (k, xyLoop, 0.5f, 0.5f); const auto o = run (k, h, 3, 480);
                float d = 0; for (int i = 24000; i < 24000 + 24000; ++i) d = juce::jmax (d, std::abs (o.getSample (0, i) - o.getSample (0, i + 12000))); check (d < 2.0e-3f && o.getMagnitude (0, 24000, 24000) > 0.05f, "Loop repeats exactly every 1/8, diff " + juce::String (d, 6));
                P e; e.setRateAndBufferSizeDetails (48000, 480); e.prepareToPlay (48000, 480); e.setDrumStep (6, 0, true); h.ppq = 0; touch (e, xyDelay, 0.5f, 0.9f); const auto z = run (e, h, 2, 480);
                int at = 4000; while (at < 40000 && std::abs (z.getSample (0, at)) < 0.02f) ++at; check (std::abs (at - 12000) < 60, "Delay answers after 1/8, at sample " + juce::String (at));
                e.prepareToPlay (48000, 480); h.playing = false; touch (e, xySlicer, 0.5f, 0.9f); const float s0 = run (e, h, 2, 480).getMagnitude (0, 40000); check (s0 < 1.0e-6f, "silence stays silent " + juce::String (juce::Decibels::gainToDecibels (s0, -300.0f), 0) + " dB");
            }
            // 記録
            P m; fill (m); h.playing = true; h.ppq = 0; m.xyView = true; m.setRecording (true); m.engine.recording = true;
            run (m, h, 1, 480); juce::AudioBuffer<float> live (2, 0);
            for (int i = 0; i < 100; ++i) { touch (m, xyFilter, 0.5f - 0.004f * (float) i, 0.5f); run (m, h, 0.02, 480); }
            set (m, "xy_on", 0); run (m, h, 0.9, 480); m.setRecording (false);
            check (! m.isMotionEmpty() && m.engine.motion[0][10] == 0 && unpackXy (m.engine.motion[0][40]).type == xyFilter && m.engine.motion[0][80] == 0, "Rec writes the moves where they were made");
            const auto moved = play (m, 480, 4), again = play (m, 333, 4); m.preview = false;
            check (diff (moved, dry, 0, 23000) < 1.0e-5f && diff (moved, dry, 40000, 70000) > 0.05f && diff (moved, again) < base * 4, "recorded moves play back, block size independent, diff " + juce::String (diff (moved, again), 6));
            juce::MemoryBlock st; m.getStateInformation (st); P u; u.setRateAndBufferSizeDetails (48000, 480); u.setStateInformation (st.getData(), (int) st.getSize());
            check (diff (play (u, 480, 4), moved) < 1.0e-5f, "moves are saved and restored");
            set (u, "xy_mute", 1); check (diff (play (u, 480, 4), dry) < 1.0e-5f, "MUTE silences the moves"); set (u, "xy_mute", 0);
            u.setMotionBars (2); check (u.getExportInfo().bars == 2 && u.engine.motion[0][40 + 96] == u.engine.motion[0][40] && u.engine.motion[0][40] != 0, "two bars of motion, repeated");
            { juce::MemoryBlock two; u.getStateInformation (two); P v; v.setRateAndBufferSizeDetails (48000, 480); v.setStateInformation (two.getData(), (int) two.getSize()); check (v.getPattern() == u.getPattern(), "motion length saved"); }
            u.undoSteps(); check (u.engine.motionBars == 1, "undo motion length");
            {   // 2つ同時: 左のあとに右がかかる
                P k; fill (k); auto second = [&] (int type, float x, float y) { set (k, "xy2_effect", (float) type); set (k, "xy2_x", x); set (k, "xy2_y", y); set (k, "xy2_on", type < numXy); };
                check (k.xyEffect (0) == xyFilter && k.xyEffect (1) == -1, "starts with one effect");
                touch (k, xyFilter, 0.2f, 0.5f); const auto one = play (k, 480, 4); second (xySlicer, 0.6f, 0.9f); const auto both = play (k, 480, 4); set (k, "xy_on", 0); const auto two = play (k, 480, 4);
                check (diff (one, both) > 0.05f && diff (two, both) > 0.05f && diff (two, dry) > 0.05f, "two effects at once"); check (diff (both, play (k, 333, 4)) >= 0, "runs at other block sizes");
                second (numXy, 0.5f, 0.5f); check (diff (play (k, 480, 4), dry) < 1.0e-5f, "None is silent on the mix");
                // それぞれの側に記録
                k.xyView = true; h.playing = true; h.ppq = 0; k.setRecording (true); run (k, h, 1, 480); second (xyLoop, 0.4f, 0.5f); run (k, h, 1, 480); touch (k, xyFilter, 0.2f, 0.5f); run (k, h, 1, 480); set (k, "xy_on", 0); set (k, "xy2_on", 0); run (k, h, 0.9, 480); k.setRecording (false);
                check (unpackXy (k.engine.motion[1][30]).type == xyLoop && k.engine.motion[0][30] == 0 && unpackXy (k.engine.motion[0][60]).type == xyFilter && unpackXy (k.engine.motion[1][60]).type == xyLoop, "each side records its own moves");
                juce::MemoryBlock z; k.getStateInformation (z); P v; v.setRateAndBufferSizeDetails (48000, 480); v.setStateInformation (z.getData(), (int) z.getSize()); check (diff (play (v, 480, 4), play (k, 480, 4)) < 1.0e-5f && v.xyEffect (1) == xyLoop, "both sides saved"); k.preview = false;
            }
            {   // 1/2 の繰り返し
                P k; fill (k); k.prepareToPlay (48000, 480); h.playing = true; h.ppq = 0; run (k, h, 4.5, 480); touch (k, xyLoop, 0.1f, 0.5f); const auto o = run (k, h, 6, 480);
                float d2 = 0; for (int i = 48000; i < 92000; ++i) d2 = juce::jmax (d2, std::abs (o.getSample (0, i) - o.getSample (0, i + 48000))); check (d2 < 2.0e-3f && o.getMagnitude (0, 48000, 44000) > 0.05f, "Loop repeats every 1/2, diff " + juce::String (d2, 6));
                check (xyDescribeX (xyLoop, 0.1) == "1/2" && xyDescribeX (xyLoop, 0.95) == "1/32", "Loop runs from 1/2 to 1/32");
            }
            const auto f = dir.getChildFile ("xy.wav"); u.exportAudio (f, { false, 24, 320, 48000, 1 }); for (int i = 0; i < 400 && u.exportState == P::ExportState::busy; ++i) pump (25);
            { std::unique_ptr<juce::AudioFormatReader> rd (u.formats.createReaderFor (f)); juce::AudioBuffer<float> x (2, rd != nullptr ? (int) rd->lengthInSamples : 1); if (rd != nullptr) rd->read (&x, 0, x.getNumSamples(), 0, true, true); const auto two = play (u, 480, 8); juce::AudioBuffer<float> second (2, 96000); for (int c = 0; c < 2; ++c) second.copyFrom (c, 0, two, c, 96000, 96000); check (x.getNumSamples() == 96000 && diff (x, second) < 1.0e-3f, "export includes the moves, diff " + juce::String (diff (x, second), 6)); }
            u.clearMotion(); check (u.isMotionEmpty() && diff (play (u, 480, 4), dry) < 1.0e-5f, "Clear"); u.undoSteps(); check (! u.isMotionEmpty(), "undo Clear"); m.undoSteps(); check (m.isMotionEmpty(), "undo removes the take");
            // 画面
            for (int i = 0; i < 96; ++i) { u.engine.motion[0][(size_t) i] = i < 50 ? packXy ({ xyFilter, 0.5f - 0.42f * std::sin ((float) i * 0.06f), 0.35f + 0.4f * std::sin ((float) i * 0.11f) }) : 0u; u.engine.motion[1][(size_t) i] = i > 60 && i < 84 ? packXy ({ xyLoop, 0.3f + 0.005f * (float) i, 0.5f }) : 0u; }
            u.setMotionBars (2); u.xyView = true; touch (u, xyFilter, 0.24f, 0.62f); h.playing = false; run (u, h, 0.2, 480); shot (u, dir.getChildFile ("xy.png")); set (u, "xy2_effect", xyLoop); set (u, "xy2_x", 0.55f); set (u, "xy2_y", 0.7f); set (u, "xy2_on", 1); h.playing = true; h.ppq = 2.5; run (u, h, 0.2, 480); shot (u, dir.getChildFile ("xy2.png"));
            h.playing = true; set (u, "xy_on", 0); set (u, "xy2_on", 0); run (u, h, 8, 480); { const double t0 = juce::Time::getMillisecondCounterHiRes(); run (u, h, 40, 480); std::cout << "      load with moves " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 20000 * 100, 2) << " % of one core" << std::endl; }
            for (int cut : { 9, 700, (int) st.getSize() / 2 }) u.setStateInformation (st.getData(), cut);
            h.playing = false; h.bpm = keepBpm; h.num = keepNum;
        }

        // ミックス画面
        {
            using P = KizamiProcessor; using namespace kizami;
            const double keepBpm = h.bpm; const int keepNum = h.num; h.bpm = 120; h.num = 4;
            auto diff = [] (const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y, int from = 0, int to = 1 << 30) { float d = 0; for (int i = from; i < juce::jmin (to, x.getNumSamples(), y.getNumSamples()); ++i) d = juce::jmax (d, std::abs (x.getSample (0, i) - y.getSample (0, i))); return d; };
            auto fill = [&] (P& w) { w.setRateAndBufferSizeDetails (48000, 480); w.prepareToPlay (48000, 480); for (int i = 0; i < 16; i += 2) { w.setDrumStep (3, i, true); w.setStep (i, 9, bassLayer); } for (auto* id : { "b_pump", "d_pump" }) set (w, id, 0); };
            auto play = [&] (P& w, int block, double beats) { w.prepareToPlay (48000, block); h.playing = true; h.ppq = 0; auto o = run (w, h, beats, block); return o; };
            P w; fill (w); const auto plain = play (w, 480, 8);
            set (w, "d_mute", 1); const auto bassOnly = play (w, 480, 8); set (w, "d_mute", 0); set (w, "b_mute", 1); const auto drumsOnly = play (w, 480, 8); set (w, "b_mute", 0);
            set (w, "d_volume", -36); check (diff (play (w, 480, 8), bassOnly) < 1.0e-4f, "the bottom of a fader is silence"); set (w, "d_volume", -3);
            {   // 途中で MUTE すると、鳴っているパターンの音もすぐ止まる
                P k; k.setRateAndBufferSizeDetails (48000, 480); k.prepareToPlay (48000, 480); k.setDrumStep (8, 0, true); h.playing = true; h.ppq = 0; run (k, h, 0.5, 480); set (k, "d_mute", 1); run (k, h, 0.2, 480); check (run (k, h, 0.5, 480).getMagnitude (0, 0, 9000) < 1.0e-3f, "MUTE cuts a ringing cymbal");
            }
            // 記録: 2小節のうち、2拍目でドラムを消し、5拍目で戻す。ベースは4拍目から下げていく
            w.setMixBars (2); w.mixView = true; h.playing = true; h.ppq = 0; w.setRecording (true); w.preview = false;
            run (w, h, 1, 480); set (w, "d_mute", 1); w.touchMix (drumLayer, mixMute); run (w, h, 2, 480);
            w.engine.mixHeld[bassLayer] = mixFader; for (int i = 0; i < 50; ++i) { set (w, "b_volume", -3.0f - 0.66f * (float) i); run (w, h, 0.02, 480); } w.engine.mixHeld[bassLayer] = 0;
            set (w, "d_mute", 0); w.touchMix (drumLayer, mixMute); run (w, h, 3.98, 480);
            run (w, h, 0.5, 480);                  // 一巡したら、触っていない扱いに戻る
            w.setRecording (false);
            auto val = [&] (const char* id) { return w.params.getRawParameterValue (id)->load(); };
            check (std::abs (val ("b_volume") + 3) < 0.11f && val ("d_mute") < 0.5f, "after Rec the faders are back where they were");
            check (w.engine.mix[drumLayer][10] == 0 && muteOf (w.engine.mix[drumLayer][40]) && hasMute (w.engine.mix[drumLayer][120]) && ! muteOf (w.engine.mix[drumLayer][120]) && ! hasFader (w.engine.mix[drumLayer][120]) && w.engine.mix[bassLayer][60] == 0 && std::abs (faderOf (w.engine.mix[bassLayer][190]) + 35.3f) < 0.3f && w.engine.mix[sampleLayer][100] == 0, "Rec writes only what was touched, to the end of the timeline");
            const auto moved = play (w, 480, 8), other = play (w, 333, 8);
            check (diff (moved, plain, 0, 23000) < 1.0e-4f && diff (moved, bassOnly, 26000, 71000) < 2.0e-3f && diff (moved, drumsOnly, 110000, 190000) < 0.02f, "mute and fader moves play back, " + juce::String (diff (moved, bassOnly, 26000, 71000), 5) + " " + juce::String (diff (moved, drumsOnly, 110000, 190000), 5));
            check (diff (moved, other) < 2.0e-3f, "block size independent, diff " + juce::String (diff (moved, other), 6));
            {   // 再生中に触ると、その場では触ったほうが勝ち、一巡すると記録に戻る
                P k; fill (k); k.applyPattern (w.getPattern()); k.prepareToPlay (48000, 480); h.playing = true; h.ppq = 0; run (k, h, 1.5, 480); check (k.engine.shownMute[drumLayer], "the mute shows"); k.touchMix (drumLayer, mixMute); run (k, h, 0.3, 480); check (! k.engine.shownMute[drumLayer], "a click takes over"); run (k, h, 7.7, 480); check (k.engine.shownMute[drumLayer], "the recording returns after the loop");
            }
            juce::MemoryBlock st; w.getStateInformation (st); P u; u.setRateAndBufferSizeDetails (48000, 480); u.setStateInformation (st.getData(), (int) st.getSize());
            check (u.getPattern() == w.getPattern() && diff (play (u, 480, 8), moved) < 1.0e-5f, "mix moves are saved and restored");
            check (u.getExportInfo().bars == 2, "export covers the mix timeline");
            const auto f = dir.getChildFile ("mix.wav"); u.exportAudio (f, { false, 24, 320, 48000, 1 }); for (int i = 0; i < 400 && u.exportState == P::ExportState::busy; ++i) pump (25);
            { std::unique_ptr<juce::AudioFormatReader> rd (u.formats.createReaderFor (f)); juce::AudioBuffer<float> x (2, rd != nullptr ? (int) rd->lengthInSamples : 1); if (rd != nullptr) rd->read (&x, 0, x.getNumSamples(), 0, true, true); const auto two = play (u, 480, 16); juce::AudioBuffer<float> second (2, 192000); for (int c = 0; c < 2; ++c) second.copyFrom (c, 0, two, c, 192000, 192000); check (x.getNumSamples() == 192000 && diff (x, second) < 2.0e-3f, "export includes the mix, diff " + juce::String (diff (x, second), 6)); }
            u.setMixBars (32); u.setMotionBars (32); check (u.engine.mixBars == 32 && u.engine.mix[drumLayer][40 + 192 * 15] == u.engine.mix[drumLayer][40] && u.getExportInfo().bars == 32, "32 bars"); { juce::MemoryBlock big; u.getStateInformation (big); P v; v.setStateInformation (big.getData(), (int) big.getSize()); check (v.getPattern() == u.getPattern(), "32 bars saved, " + juce::String ((int) big.getSize() / 1024) + " KB"); }
            u.undoSteps(); u.undoSteps(); check (u.engine.mixBars == 2, "undo length"); u.clearMix(); check (u.isMixEmpty() && diff (play (u, 480, 8), plain) < 1.0e-4f, "Clear"); u.undoSteps(); check (! u.isMixEmpty(), "undo Clear"); w.undoSteps(); check (w.isMixEmpty() && w.engine.mixBars == 2, "undo removes the take");
            // 画面
            u.mixView = true; h.playing = true; h.ppq = 5.2; run (u, h, 0.1, 480); shot (u, dir.getChildFile ("mix.png")); u.mixView = false;
            u.xyView = true; set (u, "xy_effect", numXy); set (u, "xy2_effect", numXy); shot (u, dir.getChildFile ("fx_none.png")); u.setMotionBars (32); shot (u, dir.getChildFile ("fx_32.png")); u.xyView = false;
            u.padView = true; u.layer = drumLayer; h.ppq = 1.2; u.setRecording (true); run (u, h, 0.1, 480); shot (u, dir.getChildFile ("pads_rec.png")); u.setRecording (false); u.preview = false;
            { auto b = u.getBass(); b.root = 3; u.setBass (b); } u.layer = bassLayer; u.padView = false; shot (u, dir.getChildFile ("bass_eb.png"));
            h.playing = false; h.bpm = keepBpm; h.num = keepNum;
        }

        // フィルターを動かしてもぶちぶち鳴らない: 低い音だけを通し、出るはずのない 4kHz 以上を測る
        for (int block : { 64, 2048 }) for (bool high : { false, true })
        {
            auto chain = std::make_unique<kizami::Engine::Chain>(); chain->prepare (48000);
            auto scope = std::make_unique<kizami::Engine::Scope>();
            const int n = 48000 * 2; std::vector<float> l ((size_t) n), rr; double worst = 0, all = 0;
            for (int i = 0; i < n; ++i) l[(size_t) i] = 0.25f * (float) (std::sin (i * 110 * juce::MathConstants<double>::twoPi / 48000) + std::sin (i * 165 * juce::MathConstants<double>::twoPi / 48000));
            rr = l;
            for (int i = 0; i < n; i += block)
            {
                const double t = std::floor (i / 768.0) * 768 / 48000;      // マウスは約16msごとに飛び飛びに動く
                const float tri = (float) (1 - std::abs (std::fmod (t * 2.5, 1.0) * 2 - 1));
                kizami::LayerParams lp; (high ? lp.highPass : lp.lowPass) = high ? 0.7f * tri : 1 - 0.9f * tri;
                chain->process (l.data() + i, rr.data() + i, juce::jmin (block, n - i), lp, {}, 0, *scope);
            }
            double z[4] {}, in[4] {}; const double c = std::exp (-juce::MathConstants<double>::twoPi * 4000 / 48000);
            for (int i = 0; i < n; ++i) { double v = l[(size_t) i]; for (int k = 0; k < 4; ++k) { const double o = c * (z[k] + v - in[k]); in[k] = v; z[k] = o; v = o; } if (i > 4800) worst += v * v; all += l[(size_t) i] * l[(size_t) i]; }
            const double db = 10 * std::log10 (worst / all);
            check (db < -100, juce::String (high ? "high" : "low") + " pass moves without clicks, block " + juce::String (block) + " (" + juce::String (db, 1) + " dB)");
        }

        // リバーブ
        {
            const double keepBpm = h.bpm; h.bpm = 120;
            KizamiProcessor w; w.setRateAndBufferSizeDetails (48000, 480); w.prepareToPlay (48000, 480);
            w.setDrumStep (1, 0, true);
            auto level = [] (const juce::AudioBuffer<float>& o, double from, double to) { return juce::Decibels::gainToDecibels (o.getRMSLevel (0, (int) (from * 48000), (int) ((to - from) * 48000)), -150.0f); };
            auto once = [&] { w.prepareToPlay (48000, 480); h.playing = true; h.ppq = 0; return run (w, h, 3.9, 480); };
            const auto dry = once(); set (w, "reverb", 1); const auto other = once(); set (w, "reverb", 0);
            set (w, "d_reverb", 0.4f); const auto some = once(); set (w, "d_reverb", 1); const auto full = once();
            float d = 0; for (int i = 0; i < dry.getNumSamples(); ++i) d = juce::jmax (d, std::abs (dry.getSample (0, i) - other.getSample (0, i)));
            check (d < 1.0e-6f && level (dry, 0.6, 1.0) < -110 && level (some, 0.6, 1.0) > -75 && level (full, 0.6, 1.0) > level (some, 0.6, 1.0) + 8 && level (full, 1.6, 1.9) < level (full, 0.6, 0.9) - 15,
                   "reverb is per layer, grows with the knob and dies away: " + juce::String (level (some, 0.6, 1.0), 0) + " / " + juce::String (level (full, 0.6, 1.0), 0) + " dB, dry " + juce::String (level (dry, 0.6, 1.0), 0) + ", later " + juce::String (level (full, 1.6, 1.9), 0) + ", other layer " + juce::String (d, 7));
            check (full.getMagnitude (0, full.getNumSamples()) < 1.0f, "reverb stays below 0 dB");
            // 動かしてもプチッと鳴らない・0 に戻せば消える
            w.prepareToPlay (48000, 480); h.ppq = 0; float jump = 0, last = 0;
            for (int k = 0; k < 400; ++k) { set (w, "d_reverb", (k / 7) % 2 == 0 ? 1.0f : 0.0f); const auto o = run (w, h, 0.02, 480); if (k > 40) for (int i = 0; i < o.getNumSamples(); ++i) { if (h.ppq - std::floor (h.ppq / 4) * 4 > 0.6) jump = juce::jmax (jump, std::abs (o.getSample (0, i) - last)); last = o.getSample (0, i); } }
            check (jump < 0.12f, "turning the reverb knob does not click, " + juce::String (jump, 3));
            // 書き出しは残響の尾が頭に回り込む。参照用にも使う
            set (w, "d_reverb", 0.7f); set (w, "d_pump", 0.5f);
            w.exportAudio (dir.getChildFile ("reverb.wav"), { false, 32, 320, 48000, 1 }); while (w.exportState == KizamiProcessor::ExportState::busy) pump (25);
            juce::MemoryBlock st6; w.getStateInformation (st6); KizamiProcessor x; x.setStateInformation (st6.getData(), (int) st6.getSize());
            check (std::abs (x.params.getRawParameterValue ("d_reverb")->load() - 0.7f) < 1.0e-4f && x.params.getRawParameterValue ("reverb")->load() == 0.0f, "reverb saved and restored");
            h.bpm = keepBpm;
        }

        // MP3
        for (int rate : { 44100, 48000 }) for (int kbps : { 128, 320 })
        {
            const auto m = dir.getChildFile ("mix.mp3");
            q.exportAudio (m, { true, 24, kbps, rate, 2 });
            for (int i = 0; i < 800 && q.exportState == KizamiProcessor::ExportState::busy; ++i) pump (25);
            std::unique_ptr<juce::AudioFormatReader> mr (q.formats.createReaderFor (m));
            const double want = 24.0, got = mr != nullptr ? mr->lengthInSamples / mr->sampleRate : 0;
            check (q.exportState == KizamiProcessor::ExportState::done && mr != nullptr && mr->sampleRate == rate && std::abs (got - want) < 0.12
                   && std::abs (m.getSize() * 8 / 1000.0 / want - kbps) < kbps * 0.03, "MP3 " + juce::String (kbps) + " kbps at " + juce::String (rate) + " Hz");
        }
        q.setBars (1, 2);
        q.layer = 1; bothSteps (q, 16);
        for (auto* id : { "d_drive" }) set (q, id, 0.35f);
        set (q, "d_filter", 0.85f);
        q.clearDrums(); q.shuffleDrums(); run (q, h, 1.6, 256);
        shot (q, dir.getChildFile ("drums.png"));
        h.bpm = 124;
    }

    // MIDI
    set (p, "mute", 1); set (p, "filter", 1); set (p, "pump", 0);
    h.playing = false; run (p, h, 1, 512);
    juce::AudioBuffer<float> mb (2, 4800);
    juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 38, 1.0f), 1000); m.addEvent (juce::MidiMessage::noteOff (1, 38), 3000);
    p.engine.holdMode = true; p.processBlock (mb, m); p.engine.holdMode = false;
    check (mb.getMagnitude (0, 990) < 1.0e-4f && mb.getMagnitude (1000, 1500) > 0.01f && mb.getMagnitude (4500, 300) < 1.0e-3f,
           "MIDI note on/off is sample accurate, before " + juce::String (mb.getMagnitude (0, 990), 6) + " after " + juce::String (mb.getMagnitude (4500, 300), 6));

    // 音の頭, シャッフル, 分割数
    p.setSelection (8.3, 4); pump (400);
    p.snapToOnsets();
    v = p.getView();
    int hits = 0;
    for (int i = 1; i < 8; ++i) for (double o : { 0.7, 1.7, 2.7, 3.7 }) if (std::abs (v.bounds[(size_t) i] * 4 - o) < 0.06) ++hits;
    check (hits == 4, "onset snap found " + juce::String (hits) + " of 4 chord changes");
    bool valid = true;
    for (int k = 0; k < 500; ++k) { p.shuffle(); int on = 0; for (auto& s : p.engine.steps) { on += s >= 0; valid &= s >= -1 && s < 8; } valid &= on >= 1; }
    check (valid, "500 shuffles valid");
    {
        int at[16] {}, which[8] {}, all = 0;
        for (int k = 0; k < 4000; ++k) { p.shuffle(); for (int i = 0; i < 16; ++i) { const int s = p.engine.steps[(size_t) i]; if (s >= 0) { ++at[i]; ++which[s]; ++all; } } }
        const auto a = std::minmax_element (at, at + 16), w = std::minmax_element (which, which + 8);
        check (*a.first > 2000 && *a.second < 2400 && *w.second - *w.first < all / 100, "sample shuffle is evenly random");
    }
    p.setNumSlices (16);
    bothBars (p, 4); p.shuffle();

    // 負荷
    set (p, "mute", 0); set (p, "pump", 0.6f); set (p, "filter", 0.6f);
    h.playing = true; h.ppq = 0;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    run (p, h, 124, 256);                          // 1分ぶん
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
    std::cout << "CPU: 60 s of audio in " << ms << " ms = " << ms / 600.0 << " % of one core" << std::endl;
    shot (p, dir.getChildFile ("s16.png"));
    p.setNumSlices (32); bothSteps (p, 32); bothBars (p, 8); p.shuffle(); shot (p, dir.getChildFile ("s32.png"));
    bothBars (p, 1); bothSteps (p, 16); bothBars (p, 2);
    set (p, "highpass", 0.35f);
    p.setNumSlices (8); p.setSelection (8, 4); pump (400);
    for (int i = 0; i < 16; ++i) p.setStep (i, demo[i]);
    run (p, h, 1.6, 256);
    p.layer = 0;
    shot (p, dir.getChildFile ("main.png"));

    for (int i = 3; i < argc; ++i)                 // 追加で読み込みを試すファイル
    {
        p.openFile (juce::File (argv[i])); pump (1500);
        const auto w = p.getView();
        check (w.error.isEmpty() && w.file == juce::File (argv[i]) && w.clip->audio.getMagnitude (0, w.clip->audio.getNumSamples()) > 0.001f,
               "opens " + w.file.getFileName() + " at " + juce::String (w.start, 2) + " s");
    }
    {   // FX: Shift を押している間は、離しても効いたまま
        KizamiProcessor q;
        q.setRateAndBufferSizeDetails (48000, 480); q.prepareToPlay (48000, 480);
        set (q, "xy_effect", 0); set (q, "xy2_effect", 4);
        XyPad pad (q); pad.setSize (980, 500);
        bool shift = false; pad.shiftDown = [&] { return shift; };
        auto mouse = [&] (float x) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { x, 100.0f }, {}, 0, 0, 0, 0, 0, &pad, &pad, {}, { x, 100.0f }, {}, 1, false); };
        auto on = [&] (const char* id) { return q.params.getRawParameterValue (id)->load() > 0.5f; };
        auto tap = [&] (float x) { pad.mouseDown (mouse (x)); pad.mouseUp (mouse (x)); pad.tick(); };
        tap (100); const bool plain = on ("xy_on");
        shift = true; tap (100); tap (800); const bool both = on ("xy_on") && on ("xy2_on");
        pad.mouseDown (mouse (100)); shift = false; pad.tick(); const bool touched = on ("xy_on") && ! on ("xy2_on");
        pad.mouseUp (mouse (100)); const bool freed = ! on ("xy_on");
        shift = true; tap (100); q.xyHold = true; shift = false; pad.tick(); const bool held = on ("xy_on");
        check (! plain && both && touched && freed && held, "Shift holds the effects on the FX page only while it is down");
    }
    const auto bad = dir.getChildFile ("bad.wav"); bad.replaceWithText ("not audio");
    p.openFile (bad); pump (300);
    check (p.getView().error.isNotEmpty() && p.getView().clip != nullptr, "bad file shows an error and keeps the old sound");
    bad.deleteFile();
    std::cout << (failures == 0 ? "ALL PASSED" : "FAILED") << std::endl;
    return failures;
}
