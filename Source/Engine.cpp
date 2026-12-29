// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Engine.h"
#include <mutex>
#include <algorithm>
#include <cmath>
#include <limits>

namespace kizami
{
Kit::Ptr Kit::create (Clip::Ptr clip, int n, const std::array<double, maxSlices + 1>& f, const std::array<bool, maxSlices>& removed)
{
    if (clip == nullptr || clip->audio.getNumSamples() < 64)
        return {};

    Ptr kit = new Kit();
    kit->clip = clip;
    kit->numSlices = juce::jlimit (1, maxSlices, n);
    const int len = clip->audio.getNumSamples();

    for (int i = 0; i <= kit->numSlices; ++i)
        kit->bounds[(size_t) i] = juce::jlimit (0.0, 1.0, f[(size_t) i]) * len;

    for (int i = 0; i < kit->numSlices; ++i)
    {
        const int a = juce::jlimit (0, len - 1, (int) kit->bounds[(size_t) i]);
        const int num = juce::jlimit (1, len - a, (int) kit->bounds[(size_t) i + 1] - a);
        const float rms = std::sqrt (0.5f * (juce::square (clip->audio.getRMSLevel (0, a, num))
                                           + juce::square (clip->audio.getRMSLevel (1, a, num))));
        const float peak = clip->audio.getMagnitude (a, num);

        // -16dB に揃える。小さすぎる音は持ち上げすぎない (最大 +24dB)
        float gain = juce::jmin (0.158f / juce::jmax (rms, 1.0e-6f), 15.85f);
        gain = juce::jmin (gain, 0.9f / juce::jmax (peak, 1.0e-6f));
        kit->gains[(size_t) i] = removed[(size_t) i] ? 0.0f : peak < 1.0e-5f ? 1.0f : gain;
    }
    return kit;
}

std::vector<Onset> findOnsets (const Clip& clip)
{
    const int hop = juce::jmax (64, (int) (clip.sampleRate * 0.01));
    const int frames = clip.audio.getNumSamples() / hop;
    std::vector<Onset> result;
    if (frames < 8)
        return result;

    // 全体の音量と、高域寄り(差分)の音量の両方の増え方を見る
    std::vector<float> flux ((size_t) frames, 0.0f);
    float prevA = 0, prevB = 0;
    for (int i = 0; i < frames; ++i)
    {
        double a = 0, b = 0;
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = clip.audio.getReadPointer (ch, i * hop);
            for (int n = 1; n < hop; ++n)
            {
                a += (double) d[n] * d[n];
                b += juce::square ((double) d[n] - d[n - 1]);
            }
        }
        const float la = (float) std::log (a / hop + 1.0e-7);
        const float lb = (float) std::log (b / hop + 1.0e-9);
        if (i > 0)
            flux[(size_t) i] = juce::jmax (0.0f, la - prevA) + juce::jmax (0.0f, lb - prevB);
        prevA = la; prevB = lb;
    }

    float mean = 0;
    for (auto v : flux) mean += v;
    mean /= (float) frames;

    for (int i = 1; i < frames - 1; ++i)
    {
        const auto v = flux[(size_t) i];
        if (v > mean * 2.5f && v > 0.3f && v >= flux[(size_t) i - 1] && v > flux[(size_t) i + 1])
            result.push_back ({ (double) i * hop / clip.audio.getNumSamples(), v });
    }
    return result;
}

//==============================================================================
const char* const drumNames[numSounds] = { "Kick", "Snare", "Clap", "Closed hat", "Open hat", "Tom", "Rim", "Shaker",
                                          "Crash", "Ride", "Splash", "China" };
const float drumDefaultLevels[numSounds] = { 0.0f, -4.0f, -5.0f, -10.0f, -13.0f, -6.0f, -9.0f, -15.0f,
                                               -10.0f, -13.0f, -11.0f, -11.0f };

// ハイハットとシンバル。金属の板は、たくさんの高さで別々に鳴り、それぞれ違う速さで消えていく。
// 帯域を5つに分け、共鳴の束と細かいざわめきを重ねる。高い帯域ほど、遅れて広がり早く消える
struct MetalBand { double from, to; int modes; double gain, decay, attack, noise; };
struct Metal { double seconds, strike, grit; std::array<MetalBand, 5> bands; };
static const Metal metals[] =                      // Closed hat, Open hat, Crash, Ride, Splash, China
{
    { 0.15, 0.45, 0.0, {{ { 600.0, 1800.0, 10, 0.1, 0.016, 0.0003, 0.1 }, { 1800.0, 4000.0, 22, 0.32, 0.021, 0.0003, 0.35 }, { 4000.0, 7500.0, 40, 0.8, 0.024, 0.0004, 0.7 }, { 7500.0, 11500.0, 44, 1.0, 0.022, 0.0005, 0.9 }, { 11500.0, 16500.0, 36, 0.62, 0.018, 0.0005, 0.8 } }} },
    { 1.4, 0.35, 0.0, {{ { 600.0, 1800.0, 10, 0.12, 0.43, 0.0004, 0.1 }, { 1800.0, 4000.0, 26, 0.36, 0.45, 0.0006, 0.35 }, { 4000.0, 7500.0, 44, 0.85, 0.41, 0.001, 0.65 }, { 7500.0, 11500.0, 48, 1.0, 0.35, 0.0015, 0.85 }, { 11500.0, 16500.0, 40, 0.6, 0.32, 0.002, 0.8 } }} },
    { 3.4, 0.4, 0.0, {{ { 190.0, 700.0, 14, 0.2, 1.3, 0.001, 0.05 }, { 700.0, 2200.0, 40, 0.55, 1.1, 0.0025, 0.2 }, { 2200.0, 5000.0, 60, 1.0, 0.9, 0.005, 0.45 }, { 5000.0, 9000.0, 64, 0.95, 0.66, 0.01, 0.7 }, { 9000.0, 16000.0, 56, 0.6, 0.42, 0.016, 0.85 } }} },
    { 3.0, 0.62, 0.0, {{ { 330.0, 1200.0, 9, 0.24, 1.5, 0.0004, 0.03 }, { 1200.0, 3000.0, 15, 0.55, 1.2, 0.0003, 0.08 }, { 3000.0, 6500.0, 30, 0.7, 0.85, 0.0003, 0.3 }, { 6500.0, 11000.0, 38, 0.55, 0.55, 0.0005, 0.6 }, { 11000.0, 16000.0, 26, 0.28, 0.32, 0.0008, 0.8 } }} },
    { 1.5, 0.42, 0.0, {{ { 480.0, 1300.0, 12, 0.2, 0.34, 0.0005, 0.05 }, { 1300.0, 3200.0, 28, 0.55, 0.32, 0.0012, 0.2 }, { 3200.0, 6500.0, 44, 1.0, 0.28, 0.0025, 0.45 }, { 6500.0, 11000.0, 48, 0.95, 0.23, 0.0045, 0.7 }, { 11000.0, 16500.0, 40, 0.55, 0.16, 0.006, 0.85 } }} },
    { 2.2, 0.5, 0.45, {{ { 230.0, 800.0, 16, 0.45, 0.62, 0.0006, 0.2 }, { 800.0, 2200.0, 38, 0.95, 0.6, 0.0015, 0.5 }, { 2200.0, 5000.0, 52, 1.0, 0.5, 0.003, 0.7 }, { 5000.0, 9500.0, 52, 0.75, 0.36, 0.006, 0.85 }, { 9500.0, 16000.0, 40, 0.4, 0.24, 0.009, 0.9 } }} }
};

static Clip::Ptr synthMetal (int type)
{
    constexpr double rate = 48000.0, tau = juce::MathConstants<double>::twoPi;
    const auto& m = metals[type < 8 ? type - 3 : type - 6];
    const int n = (int) (m.seconds * rate);
    std::vector<double> out[2], hiss[2];
    juce::Random rnd (1234 + type);                // 毎回同じ音になるように
    for (int c = 0; c < 2; ++c) { out[c].assign ((size_t) n, 0.0); hiss[c].resize ((size_t) n); }
    for (int i = 0; i < n; ++i)
    {
        const double a = rnd.nextDouble() * 2.0 - 1.0, b = rnd.nextDouble() * 2.0 - 1.0;
        hiss[0][(size_t) i] = a;
        hiss[1][(size_t) i] = 0.6 * a + 0.8 * b;   // 左右で少し違う音にして、広がりを出す
    }
    struct Mode { double re, im, c, s, turnC, turnS; };
    std::vector<Mode> modes;
    for (const auto& q : m.bands)
    {
        modes.clear();
        const double each = q.gain / std::sqrt ((double) q.modes);
        for (int k = 0; k < q.modes; ++k)
        {
            const double f = q.from + (q.to - q.from) * (k + rnd.nextDouble()) / q.modes;
            const double amp = each * (0.35 + rnd.nextDouble()), at = tau * rnd.nextDouble(), side = 1.6 * (rnd.nextDouble() - 0.5);
            const double fade = std::exp (-1.0 / (q.decay * (0.55 + 0.9 * rnd.nextDouble()) * rate));
            modes.push_back ({ amp * std::cos (at), amp * std::sin (at), fade * std::cos (tau * f / rate), fade * std::sin (tau * f / rate), std::cos (side), std::sin (side) });
        }
        // ざわめき: その帯域だけを通したノイズ
        const double mid = std::sqrt (q.from * q.to), width = q.to - q.from, k = width / mid;
        const double g = std::tan (juce::MathConstants<double>::pi * mid / rate), a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const double hissGain = q.gain * q.noise * k * std::sqrt (rate / width) * 0.98;
        double s1[2] {}, s2[2] {};
        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate, body = std::exp (-t / q.decay);
            if (body < 6.0e-4) break;
            const double rise = 1.0 - std::exp (-t / q.attack), hit = std::exp (-t / (q.decay * 0.1));
            double x[2] {};
            for (auto& o : modes)
            {
                x[0] += o.re;
                x[1] += o.re * o.turnC - o.im * o.turnS;
                const double re = o.re * o.c - o.im * o.s;
                o.im = o.re * o.s + o.im * o.c;
                o.re = re;
            }
            for (int c = 0; c < 2; ++c)
            {
                const double v3 = hiss[c][(size_t) i] - s2[c], v1 = a1 * s1[c] + a2 * v3, v2 = s2[c] + a2 * s1[c] + a3 * v3;
                s1[c] = 2.0 * v1 - s1[c];
                s2[c] = 2.0 * v2 - s2[c];
                out[c][(size_t) i] += rise * (x[c] * (1.0 - m.strike + m.strike * hit) + v1 * hissGain * ((1.0 - m.strike) * body + m.strike * hit));
            }
        }
    }
    double peak = 1.0e-9;
    for (auto& d : out)
        for (int i = 0; i < n; ++i)
        {
            auto& v = d[(size_t) i];
            if (m.grit > 0.0) v = std::tanh (m.grit * v);
            v *= std::min (1.0, (n - i) / (0.25 * n));
            peak = std::max (peak, std::abs (v));
        }
    Clip::Ptr clip = new Clip();
    clip->sampleRate = rate;
    clip->hat = type == 3 || type == 4;
    clip->audio.setSize (2, n);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i) clip->audio.setSample (c, i, (float) (out[c][(size_t) i] * 0.8 / peak));
    return clip;
}

static Clip::Ptr makeDrum (int type)
{
    if (type == 3 || type == 4 || type >= 8) return synthMetal (type);
    constexpr double rate = 48000.0, tau = juce::MathConstants<double>::twoPi;
    static const double lengths[] = { 0.6, 0.35, 0.4, 0, 0, 0.5, 0.08, 0.16 };
    const int n = (int) (lengths[type] * rate);
    std::vector<double> x ((size_t) n);
    juce::Random rnd (1234 + type);                // 毎回同じ音になるように
    auto noise = [&] { return rnd.nextDouble() * 2.0 - 1.0; };
    double phase = 0, lp1 = 0, lp2 = 0, lp3 = 0;
    auto highpass = [&] (double in, double hz)     // 1次を2段
    {
        const double c = 1.0 - std::exp (-tau * hz / rate);
        lp1 += (in - lp1) * c;
        const double a = in - lp1;
        lp2 += (a - lp2) * c;
        return a - lp2;
    };

    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        double v = 0;
        switch (type)
        {
            case 0:                                // Kick: 高い音から一気に下がる正弦波
                phase += (47.0 + 150.0 * std::exp (-t / 0.022) + 260.0 * std::exp (-t / 0.004)) / rate;
                v = std::tanh (2.2 * std::sin (tau * phase) * std::exp (-t / 0.17)) + 0.25 * noise() * std::exp (-t / 0.002);
                break;
            case 1:                                // Snare: 胴の音 + ノイズ
                phase += (185.0 + 60.0 * std::exp (-t / 0.012)) / rate;
                v = 0.55 * std::sin (tau * phase) * std::exp (-t / 0.055) + 0.3 * std::sin (tau * phase * 1.78) * std::exp (-t / 0.03)
                  + 0.75 * highpass (noise(), 1500.0) * std::exp (-t / 0.075);
                break;
            case 2:                                // Clap: 短いノイズの連続 + 余韻
            {
                double e = t < 0.031 ? std::exp (-std::fmod (t, 0.0105) / 0.0028) : std::exp (-(t - 0.031) / 0.07);
                const double h = highpass (noise(), 900.0);
                lp3 += (h - lp3) * (1.0 - std::exp (-tau * 3800.0 / rate));
                v = lp3 * e;
                break;
            }
            case 5:                                // Tom
                phase += (98.0 + 75.0 * std::exp (-t / 0.045)) / rate;
                v = std::sin (tau * phase) * std::exp (-t / 0.14) + 0.08 * noise() * std::exp (-t / 0.006);
                break;
            case 6:                                // Rim
                v = (std::sin (tau * 1720.0 * t) + 0.7 * std::sin (tau * 820.0 * t)) * std::exp (-t / 0.009) + 0.3 * noise() * std::exp (-t / 0.002);
                break;
            default:                               // Shaker: ゆっくり立ち上がるノイズ
                v = highpass (noise(), 5500.0) * std::min (1.0, t / 0.018) * std::exp (-std::max (0.0, t - 0.018) / 0.035);
        }
        x[(size_t) i] = v * std::min (1.0, (n - i) / (0.005 * rate));
    }

    double peak = 1.0e-9;
    for (auto v : x) peak = std::max (peak, std::abs (v));
    Clip::Ptr clip = new Clip();
    clip->sampleRate = rate;
    clip->audio.setSize (2, n);
    for (int i = 0; i < n; ++i)
        for (int ch = 0; ch < 2; ++ch)
            clip->audio.setSample (ch, i, (float) (x[(size_t) i] * 0.8 / peak));
    return clip;
}

// 内蔵音は一度だけ作り、何個立ち上げても同じものを使い回す。中身は書き換えない
Clip::Ptr synthDrum (int type)
{
    static std::mutex busy;
    static std::array<Clip::Ptr, numSounds> made;
    const std::lock_guard<std::mutex> lock (busy);
    auto& clip = made[(size_t) juce::jlimit (0, (int) numSounds - 1, type)];
    if (clip == nullptr) clip = makeDrum (type);
    return clip;
}

//==============================================================================
void Engine::Svf::set (float freq, float damping, double rate)
{
    const float g = std::tan (juce::MathConstants<float>::pi * juce::jmin (freq, (float) (0.45 * rate)) / (float) rate);
    k = damping;
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void Engine::Svf::tick (float in, int c, float& low, float& high)
{
    const float v3 = in - ic2[c];
    const float v1 = a1 * ic1[c] + a2 * v3;
    const float v2 = ic2[c] + a2 * ic1[c] + a3 * v3;
    ic1[c] = 2.0f * v1 - ic1[c];
    ic2[c] = 2.0f * v2 - ic2[c];
    low = v2;
    high = in - k * v1 - v2;
}

// log (cosh (x))。値と傾きの表を3次式でつなぐ。誤差は 1e-10 以下
struct LogCosh
{
    static constexpr int per = 128, last = 19 * per;
    std::array<std::array<double, 2>, last + 2> table;
    LogCosh()
    {
        for (int i = 0; i < last + 2; ++i)
        {
            const double a = (double) i / per;
            table[(size_t) i] = { a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453, std::tanh (a) / per };
        }
    }
    double operator() (double x) const
    {
        const double a = std::abs (x);
        if (! (a < 19.0)) return a - 0.6931471805599453;
        const double at = a * per;
        const int i = (int) at;
        const double f = at - i;
        const auto &p = table[(size_t) i], &q = table[(size_t) i + 1];
        const double d = q[0] - p[0], c = 3.0 * d - 2.0 * p[1] - q[1], b = p[1] + q[1] - 2.0 * d;
        return p[0] + f * (p[1] + f * (c + f * b));
    }
};
static const LogCosh logCosh;

Engine::Engine()
{
    for (int l : { (int) sampleLayer, (int) bassLayer, (int) sample2Layer }) for (auto& s : lane (l).steps) s = -1;
    for (auto& sc : scopes) for (auto& s : sc.data) s = 0.0f;
    for (auto& track : drumSteps) for (auto& s : track) s = 0;
    for (auto& track : motion) for (auto& m : track) m = 0;
    for (auto& track : mix) for (auto& m : track) m = 0;
    for (size_t k = 0; k < numLayers; ++k) { mixHasFader[k] = mixHasMute[k] = takeMute[k] = shownMute[k] = false; mixTouch[k] = mixHeld[k] = 0; takeDb[k] = shownDb[k] = meter[k] = 0.0f; }
    for (int i = 0; i < numDrums; ++i) { drumLevelDb[(size_t) i] = drumDefaultLevels[i]; drumTune[(size_t) i] = 0.0f; }
}

void Engine::prepare (double sampleRate)
{
    sr = sampleRate;
    attackInc  = (float) (1.0 / (0.002 * sr));
    releaseInc = (float) (1.0 / (0.005 * sr));
    for (auto& s : samplers) for (auto& v : s.voices) v = {};
    for (auto& v : bass.voices) v = {};
    for (auto& t : drumVoices) for (auto& v : t) v = {};
    for (auto& c : chains) c.prepare (sr);
    for (auto& m : masters) m.prepare (sr);
    for (auto& m : mixState) m = {};
    mixCoef = (float) (1.0 - std::exp (-1.0 / (0.004 * sr)));
    freeBeat = 0;
    work.setSize (2 * numLayers, 512);
    quiet.fill (0);
    wasRunning = false;
    drumSkip.fill (std::numeric_limits<juce::int64>::min());
    for (int l : { (int) sampleLayer, (int) bassLayer, (int) sample2Layer }) lane (l).skip = std::numeric_limits<juce::int64>::min();
}

void Engine::Reverb::prepare (double rate)
{
    sr = rate;
    auto size = [rate] (Line& l, double ms) { l.data.assign ((size_t) juce::jmax (1, (int) std::llround (ms * 0.001 * rate)), 0.0f); l.pos = 0; };
    for (auto& l : pre) size (l, 12.0);
    static const double d[] = { 5.0, 12.7, 5.6, 11.9 }, t[] = { 29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1 };
    for (size_t i = 0; i < 4; ++i) size (diffuse[i], d[i]);
    for (size_t i = 0; i < 8; ++i) size (lines[i], t[i]);
    dampCoef = 1.0f - (float) std::exp (-juce::MathConstants<double>::twoPi * 6500.0 / rate);
    lowCoef  = 1.0f - (float) std::exp (-juce::MathConstants<double>::twoPi * 180.0 / rate);
    amountSet = -1;
    clear();
}

void Engine::Reverb::clear()
{
    for (auto& l : pre) std::fill (l.data.begin(), l.data.end(), 0.0f);
    for (auto& l : diffuse) std::fill (l.data.begin(), l.data.end(), 0.0f);
    for (auto& l : lines) std::fill (l.data.begin(), l.data.end(), 0.0f);
    damp.fill (0.0f);
    low[0] = low[1] = 0;
    ringing = false;
}

void Engine::Reverb::setAmount (float amount)
{
    if (amount == amountSet) return;
    amountSet = amount;
    const double seconds = 0.9 + 1.9 * amount;    // 60dB 下がるまで
    for (size_t i = 0; i < 8; ++i)
        feedback[i] = (float) std::pow (10.0, -3.0 * (double) lines[i].data.size() / sr / seconds);
}

void Engine::Reverb::tick (float& l, float& r)
{
    float in[2] { pre[0].tick (l), pre[1].tick (r) };
    for (size_t c = 0; c < 2; ++c)
    {
        low[c] += (in[c] - low[c]) * lowCoef;      // 低音は響かせない。キックが濁らないように
        in[c] -= low[c];
        for (size_t k = 0; k < 2; ++k)
        {
            auto& a = diffuse[c * 2 + k];
            const float d = a.data[(size_t) a.pos], w = in[c] + 0.6f * d;
            a.tick (w);
            in[c] = d - 0.6f * w;
        }
    }
    float v[8];
    for (size_t i = 0; i < 8; ++i)
    {
        v[i] = lines[i].data[(size_t) lines[i].pos];
        damp[i] += (v[i] - damp[i]) * dampCoef;
    }
    l = v[0] - v[2] + v[4] - v[6];
    r = v[1] - v[3] + v[5] - v[7];
    for (size_t i = 0; i < 8; ++i) v[i] = damp[i] * feedback[i] * 0.35355339f;
    for (size_t step = 1; step < 8; step *= 2)     // アダマール行列で均等に混ぜる
        for (size_t i = 0; i < 8; ++i)
            if ((i & step) == 0) { const float a = v[i], b = v[i + step]; v[i] = a + b; v[i + step] = a - b; }
    for (size_t i = 0; i < 8; ++i) lines[i].tick (v[i] + in[i & 1]);
}

void Engine::Chain::prepare (double rate)
{
    *this = {};
    sr = rate;
    pumpCoef = 1.0f - (float) std::exp (-1.0 / (0.003 * sr));
    compAtk  = 1.0f - (float) std::exp (-1.0 / (0.005 * sr));
    compRel  = 1.0f - (float) std::exp (-1.0 / (0.120 * sr));
    for (auto* s : { &pumpSm, &driveSm, &volSm, &revSm })
        s->reset (sr, 0.02);
    lowGlide.coef = highGlide.coef = 1.0f - (float) std::exp (-1.0 / (0.014 * sr));
    reverb.prepare (sr);
}

void Engine::Chain::tuneLow()
{
    lpf.set (lowPassHz (lowGlide.now), lowPassDamping (lowGlide.now), sr);   // 閉じるほど癖を強く
    lpDry = lowPassDry (lowGlide.now);
}

void Engine::Chain::tuneHigh()
{
    hpf.set (highPassHz (highGlide.now), highPassDamping, sr);
    hpWet = highPassWet (highGlide.now);
}

static constexpr float reverbLevel = 0.6f;

void Engine::Chain::process (float* l, float* r, int n, const LayerParams& p, const Transport& t, double ppqPerSample, Scope& scope)
{
    lowGlide.aim (p.lowPass);
    highGlide.aim (p.highPass);
    pumpSm.setTargetValue (p.pump);
    driveSm.setTargetValue (p.drive);
    revSm.setTargetValue (p.reverb);
    reverb.setAmount (p.reverb);
    volSm.setTargetValue (juce::Decibels::decibelsToGain (p.volumeDb));
    if (firstBlock)                                // 開いた直後にノブの値へ滑らないように
        for (auto* s : { &pumpSm, &driveSm, &volSm, &revSm })
            s->setCurrentAndTargetValue (s->getTargetValue());
    if (firstBlock) { lowGlide.jump (p.lowPass); highGlide.jump (p.highPass); tuneLow(); tuneHigh(); }
    firstBlock = false;

    const bool reverbOn = p.reverb > 0.0f || revSm.isSmoothing();
    if (! reverbOn && reverb.ringing) reverb.clear();   // 0 のときは計算もしない
    if (reverbOn) reverb.ringing = true;

    int sp = scope.pos.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
    {
        const float drive = driveSm.getNextValue();
        const float pump  = pumpSm.getNextValue();
        const float vol   = volSm.getNextValue();
        float x[2] = { l[i], r[i] };

        const float level = juce::jmax (std::abs (x[0]), std::abs (x[1]));
        compEnv += (level - compEnv) * (level > compEnv ? compAtk : compRel);
        if (drive != driveSet)
        {
            driveSet = drive;
            pre  = std::pow (63.0f, drive);
            post = 0.36f + 0.64f * std::pow (1.0f - drive, 3.0f);
            bias = 0.25f * drive;
            driveMix  = juce::jmin (1.0f, drive * 12.0f);
            driveRest = std::tanh (bias);          // 無音のときの出力。先に引いておく
            if (drive <= 0.0f) for (auto& sh : shapers) sh = {};
        }
        if (drive > 0.0f)                          // 0 なら素通し。計算もしない
        {
            // 圧縮 → 最大 +36dB で tanh に突っ込む。偏りを足して倍音を太くする
            float comp = 1.0f;
            if (compEnv > 0.12f)                   // 少しだけ動いた間は、直線で追う
            {
                if (std::abs (compEnv - compAt) > 0.003f * compAt || compDrive != drive) { compAt = compEnv; compDrive = drive; compGain = std::pow (compEnv / 0.12f, -0.5f * drive); }
                comp = compGain * (1.0f - 0.5f * drive * (compEnv - compAt) / compAt);
            }
            for (int c = 0; c < 2; ++c)
            {
                auto& sh = shapers[(size_t) c];
                const double in = x[c] * comp * pre + bias;
                if (sh.fresh) { sh.lastX = bias; sh.lastF = logCosh (bias); sh.fresh = false; }
                const double F = logCosh (in), dx = in - sh.lastX;
                const float y = (float) (std::abs (dx) > 1.0e-4 ? (F - sh.lastF) / dx
                                                                : std::tanh (0.5 * (in + sh.lastX))) - driveRest;
                sh.lastX = in;
                sh.lastF = F;
                sh.dcOut = y - sh.dcIn + 0.997f * sh.dcOut;   // 偏りで生じる直流を除く
                sh.dcIn = y;
                x[c] += (sh.dcOut * post - x[c]) * driveMix;
            }
        }

        // 動いている間は1サンプルごとに合わせ直す。段差がないので、ぶちぶち鳴らない
        if (lowGlide.moving)  { lowGlide.step();  tuneLow(); }
        if (highGlide.moving) { highGlide.step(); tuneHigh(); }
        for (int c = 0; c < 2; ++c)
        {
            float low, high, unused;
            lpf.tick (x[c], c, low, unused);
            x[c] = low + (x[c] - low) * lpDry;
            hpf.tick (x[c], c, unused, high);
            x[c] += (high - x[c]) * hpWet;
        }

        float target = 1.0f;
        if (t.running)
        {
            const double beat = t.ppq + i * ppqPerSample;
            const float phase = (float) (beat - floorOf (beat));
            const float s = juce::jmin (1.0f, phase / 0.75f);
            target = 1.0f - pump * (1.0f - s * s * (3.0f - 2.0f * s));
        }
        pumpGain += (target - pumpGain) * pumpCoef;

        if (reverbOn)
        {
            const float amount = revSm.getNextValue();
            if (amount != revSet) { revSet = amount; revDry = 1.0f - 0.35f * amount; revWet = reverbLevel * std::pow (amount, 1.3f); }
            float w[2] = { x[0], x[1] };
            reverb.tick (w[0], w[1]);
            x[0] = x[0] * revDry + w[0] * revWet;
            x[1] = x[1] * revDry + w[1] * revWet;
        }

        l[i] = x[0] * pumpGain * vol;
        r[i] = x[1] * pumpGain * vol;
        scope.data[(size_t) sp].store (0.5f * (l[i] + r[i]), std::memory_order_relaxed);
        sp = (sp + 1) & (scopeSize - 1);
    }
    scope.pos.store (sp, std::memory_order_release);
}

//==============================================================================
const char* const bassNames[numBassSounds] = { "Sub", "Saw", "Pluck", "Acid" };

double midiHz (double midi) { return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0); }

void BassVoice::start (int newSound, double midi, double rate)
{
    *this = {};
    sound = juce::jlimit (0, numBassSounds - 1, newSound);
    sr = rate;
    freq = target = midiHz (midi);
    phase2 = sound == 1 ? 0.37 : 0.0;             // 2本目のノコギリ波は少しずらして始める
    glide = 1.0 - std::exp (-1.0 / (0.03 * sr));
    static const double seconds[numBassSounds][3] = { { 1, 1, 1 }, { 0.16, 1, 1 }, { 0.07, 0.45, 0.06 }, { 0.13, 1, 1 } };
    for (int i = 0; i < 3; ++i) fall[i] = std::exp (-1.0 / (seconds[sound][i] * sr));
}

void BassVoice::slideTo (double midi) { target = midiHz (midi); }

// 角を丸めて、折り返しノイズを抑えたノコギリ波 (PolyBLEP)
double BassVoice::saw (double& p, double d)
{
    double v = 2.0 * p - 1.0;
    if (p < d)            { const double x = p / d;         v -= x + x - x * x - 1.0; }
    else if (p > 1.0 - d) { const double x = (p - 1.0) / d; v -= x * x + x + x + 1.0; }
    p += d;
    if (p >= 1.0) p -= 1.0;
    return v;
}

double BassVoice::lowpass (double in, double hz, double k, int s)
{
    const double g = tanOf (juce::MathConstants<double>::pi * std::min (hz, 0.45 * sr) / sr);
    const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = in - ic2[s], v1 = a1 * ic1[s] + a2 * v3, v2 = ic2[s] + a2 * ic1[s] + a3 * v3;
    ic1[s] = 2.0 * v1 - ic1[s];
    ic2[s] = 2.0 * v2 - ic2[s];
    return v2;
}

double BassVoice::tick (double tune)
{
    freq += (target - freq) * glide;
    const double f = freq * tune, d = f / sr;
    double v = 0;
    switch (sound)
    {
        case 0:                                    // Sub: 正弦波を少しだけ歪ませ、小さなスピーカーでも聞こえるように
            v = 0.35 * std::tanh (1.5 * sinTurns (phase) + 0.18 * sinTurns (2.0 * phase));
            phase += d;
            break;
        case 1:                                    // Saw: わずかにずらした2本 + 1オクターブ下
        {
            phase3 += d * 0.5;
            if (phase3 >= 1.0) phase3 -= 1.0;
            const double low = sinTurns (phase3);
            const double x = 0.5 * (saw (phase, d * 1.0035) + saw (phase2, d * 0.9965));
            v = 0.47 * lowpass (x, 260.0 + 3.0 * f + 1700.0 * env[0], 1.0, 0) + 0.17 * low;
            break;
        }
        case 2:                                    // Pluck: 倍音がすぐ減る FM。弦を弾いた音に近い
            v = 0.6 * sinTurns (phase + (2.4 * env[0] + 0.35) / juce::MathConstants<double>::twoPi * sinTurns (phase)) * (0.85 * env[1] + 0.15 * env[2]);
            phase += d;
            break;
        default:                                   // Acid: 癖の強いローパスが閉じていく
        {
            const double hz = 180.0 + 2.0 * f + 2600.0 * env[0];
            v = 0.34 * std::tanh (1.6 * lowpass (lowpass (saw (phase, d), hz, 0.24, 0), hz * 1.6, 1.2, 1));
        }
    }
    if (phase >= 1.0) phase -= 1.0;
    for (int i = 0; i < 3; ++i) env[i] *= fall[i];
    return v;
}

void Engine::Bass::trigger (int pitch, int note, juce::int64 length, bool slide, double rate)
{
    if (! juce::isPositiveAndBelow (pitch, bassNotes)) return;
    if (slide)
        for (auto& v : voices)
            if (v.active && ! v.releasing && v.voice.sound == 3 && (v.note == -1) == (note == -1))
            {
                v.voice.slideTo (bassLowest + pitch);
                v.note = note; v.pitch = pitch; v.left = length;
                return;
            }
    Playing* target = nullptr;
    for (auto& v : voices)
    {
        if (v.active && (v.note == -1) == (note == -1)) v.releasing = true;
        if (! v.active && target == nullptr) target = &v;
    }
    if (target == nullptr) target = &*std::min_element (voices.begin(), voices.end(), [] (auto& a, auto& b) { return a.env < b.env; });
    *target = {};
    target->active = true;
    target->note = note;
    target->pitch = pitch;
    target->left = length;
    target->voice.start (sound, bassLowest + pitch, rate);
}

void Engine::Bass::render (float* l, float* r, int n, double tune, double rate)
{
    const double up = 1.0 / (0.003 * rate), down = 1.0 / (0.012 * rate);
    for (auto& v : voices)
    {
        if (! v.active) continue;
        for (int i = 0; i < n; ++i)
        {
            if (v.left == 0) v.releasing = true;
            if (v.left > 0) --v.left;
            v.env = juce::jmin (1.0, v.env + (v.releasing ? -down : up));
            if (v.env <= 0.0) { v.active = false; break; }
            const float x = (float) (v.voice.tick (tune) * v.env);
            l[i] += x;
            r[i] += x;
        }
    }
}

//==============================================================================
void Engine::setKit (Kit::Ptr kit, int source)
{
    const juce::SpinLock::ScopedLockType sl (kitLock);
    std::swap (samplers[(size_t) source].pending, kit);
    // 古い pending は sl の解放後、kit の破棄時に解放される
}

void Engine::setDrums (DrumKit::Ptr kit)
{
    const juce::SpinLock::ScopedLockType sl (kitLock);
    std::swap (drumsPending, kit);
}

void Engine::collectGarbage()
{
    Kit::Ptr old[2];
    DrumKit::Ptr oldDrums;
    const juce::SpinLock::ScopedLockType sl (kitLock);
    for (size_t i = 0; i < 2; ++i) std::swap (old[i], samplers[i].trash);
    std::swap (oldDrums, drumsTrash);
}

void Engine::addEvent (const Event& e)
{
    if (numEvents < (int) events.size())
        events[(size_t) numEvents++] = e;
}

void Engine::Sampler::trigger (int slice, int note, juce::int64 length, bool sustain)
{
    if (current == nullptr || ! current->sounds (slice))
        return;

    Voice* target = nullptr;
    for (auto& v : voices)
    {
        // 前の音は止める。パターンの音と、手で弾いた音は別々に数える
        if (v.active && (v.note == -1) == (note == -1)) v.releasing = true;
        if (! v.active && target == nullptr) target = &v;
    }
    if (target == nullptr)
        target = &*std::min_element (voices.begin(), voices.end(),
                                     [] (auto& a, auto& b) { return a.env < b.env; });

    *target = {};
    target->active = true;
    target->slice = slice;
    target->note = note;
    target->pos = current->bounds[(size_t) slice];
    target->start = target->pos;
    target->sustain = sustain;
    target->end = sustain ? (double) current->clip->audio.getNumSamples() - 2.0 : current->bounds[(size_t) slice + 1];
    target->gain = current->gains[(size_t) slice];
    target->samplesLeft = length;
}

void Engine::Sampler::render (float* l, float* r, int n, double inc, float attackInc, float releaseInc)
{
    const auto& a = current->clip->audio;
    const int len = a.getNumSamples();
    auto* sl = a.getReadPointer (0);
    auto* srp = a.getReadPointer (1);
    const double fadeSrc = inc / releaseInc;      // フェード中に進む元サンプル数

    for (auto& v : voices)
    {
        if (! v.active) continue;
        // つないだ音は録音の続きを読み、選んだ範囲の終わりまで来たら切れ端の頭へなめらかに戻る
        const double cross = v.sustain ? juce::jmin (current->clip->sampleRate * 0.01, (v.end - v.start) * 0.25) : 0.0;
        for (int i = 0; i < n; ++i)
        {
            if (v.sustain && v.pos >= v.end) v.pos += v.start + cross - v.end;
            if (v.samplesLeft == 0 || (! v.sustain && v.pos >= v.end - fadeSrc)) v.releasing = true;
            if (v.samplesLeft > 0) --v.samplesLeft;

            v.env += v.releasing ? -releaseInc : attackInc;
            if (v.env >= 1.0f) v.env = 1.0f;
            if (v.env <= 0.0f) { v.active = false; break; }

            if ((int) v.pos >= len - 1) { v.active = false; break; }
            auto read = [len] (const float* s, double pos)
            {
                const int p = (int) pos;
                const float t = (float) (pos - p);
                const int p0 = juce::jmax (0, p - 1), p2 = p + 1, p3 = juce::jmin (len - 1, p + 2);
                const float c1 = 0.5f * (s[p2] - s[p0]);
                const float c2 = s[p0] - 2.5f * s[p] + 2.0f * s[p2] - 0.5f * s[p3];
                const float c3 = 0.5f * (s[p3] - s[p0]) + 1.5f * (s[p] - s[p2]);
                return ((c3 * t + c2) * t + c1) * t + s[p];
            };
            const float amp = v.env * v.gain;
            float a0 = read (sl, v.pos), a1 = read (srp, v.pos);
            if (v.sustain && v.pos > v.end - cross)
            {
                const double into = v.pos - (v.end - cross);
                const float f = (float) (into / cross);
                a0 += (read (sl, v.start + into) - a0) * f;
                a1 += (read (srp, v.start + into) - a1) * f;
            }
            l[i] += a0 * amp;
            r[i] += a1 * amp;
            v.pos += inc;
        }
    }
}

void Engine::pad (int layer, int row, bool down)
{
    const auto scope = padFifo.write (1);
    if (scope.blockSize1 > 0) padQueue[(size_t) scope.startIndex1] = { layer, down, row };
}

// 叩いた瞬間にいちばん近いマスへ書き込む
void Engine::beginTake (int layer, int row, double ppq, const Transport& t)
{
    const bool drum = layer == drumLayer;
    if (row < 0) return;
    if (drum)                                      // 消した音は書き込まない
    {
        if (row >= numDrums || drums == nullptr || drums->clips[(size_t) row] == nullptr) return;
    }
    else if (layer == bassLayer) { if (row >= bassNotes) return; }
    else
    {
        const auto& kit = samplers[layer == sample2Layer ? 1 : 0].current;
        if (kit == nullptr || ! kit->sounds (row)) return;
    }
    auto& ln = lane (layer);
    const int perBar = juce::jlimit (1, maxStepsPerBar, drum ? drumStepsPerBar.load() : ln.perBar.load());
    const int total = perBar * juce::jlimit (1, maxBars, drum ? drumBars.load() : ln.bars.load());
    const double stepLen = t.barLength / perBar;
    const auto abs = (juce::int64) std::llround (t.barStart / t.barLength) * perBar + (juce::int64) std::llround ((ppq - t.barStart) / stepLen);
    const int idx = (int) (((abs % total) + total) % total);

    if (! drum)                                    // 1つずつしか鳴らないので、前の音の長さはここで決まる
        for (size_t i = 0; i < ln.takes.size(); ++i) if (ln.takes[i].step >= 0) endTake (layer, (int) i, ppq, t);

    auto write = [&] (auto& cells, int value, int heldValue, int restValue)
    {
        for (int k = idx + 1; k < total && cells[(size_t) k].load() == heldValue; ++k) cells[(size_t) k] = (std::remove_reference_t<decltype (cells[0].load())>) restValue;
        cells[(size_t) idx] = (std::remove_reference_t<decltype (cells[0].load())>) value;
    };
    if (drum) write (drumSteps[(size_t) row], 1, 2, 0); else write (ln.steps, row, held, rest);
    (drum ? drumTakes[(size_t) row] : ln.takes[(size_t) row]) = { idx, abs };
    if (abs >= clocks[(size_t) layer].next) (drum ? drumSkip[(size_t) row] : ln.skip) = abs;
    recorded = true;
}

void Engine::endTake (int layer, int row, double ppq, const Transport& t)
{
    const bool drum = layer == drumLayer;
    auto& ln = lane (layer);
    if (! juce::isPositiveAndBelow (row, drum ? (int) numDrums : (int) ln.takes.size())) return;
    auto& take = drum ? drumTakes[(size_t) row] : ln.takes[(size_t) row];
    const auto was = take;
    take = {};
    if (was.step < 0 || ! holdMode.load()) return;
    const int perBar = juce::jlimit (1, maxStepsPerBar, drum ? drumStepsPerBar.load() : ln.perBar.load());
    const int total = perBar * juce::jlimit (1, maxBars, drum ? drumBars.load() : ln.bars.load());
    // 離したときにかかっているマスまで伸ばす。指は次の拍より少し早く離れるので、四捨五入だと短くなりやすい。
    // マスの頭から 1/4 までの離し遅れは数えない
    const double pos = (double) (juce::int64) std::llround (t.barStart / t.barLength) * perBar + (ppq - t.barStart) / (t.barLength / perBar);
    const int cells = (int) std::ceil (pos - (double) was.abs - 0.25);
    const bool still = drum ? drumSteps[(size_t) row][(size_t) was.step].load() == 1 : ln.steps[(size_t) was.step].load() == row;
    if (cells < 2 || ! still) return;
    for (int k = was.step + 1; k < juce::jmin (total, was.step + cells); ++k)
        if (drum) drumSteps[(size_t) row][(size_t) k] = 2; else ln.steps[(size_t) k] = held;
    recorded = true;
}

void Engine::triggerDrum (int track, juce::int64 hold, bool live)
{
    if (drums == nullptr || ! juce::isPositiveAndBelow (track, numDrums)) return;
    const auto& clip = drums->clips[(size_t) track];
    if (clip == nullptr) return;

    if (clip->hat)
        for (int i = 0; i < numDrums; ++i)
            if (i != track && drums->clips[(size_t) i] != nullptr && drums->clips[(size_t) i]->hat)
                for (auto& v : drumVoices[(size_t) i]) if (v.active) v.releasing = true;

    auto& pair = drumVoices[(size_t) track];
    auto* target = ! pair[0].active ? &pair[0] : ! pair[1].active ? &pair[1] : pair[0].env < pair[1].env ? &pair[0] : &pair[1];
    for (auto& v : pair) if (v.active) v.releasing = true;
    *target = {};
    target->active = true;
    target->hold = hold;
    target->live = live;
}

void Engine::renderDrums (float* l, float* r, int n, const LayerParams& p)
{
    if (drums == nullptr) return;
    // GATE (画面では DECAY) が最大なら最後まで鳴らし、下げるほど早く減衰させる
    const float decay = p.gate >= 0.999f ? 1.0f : (float) std::exp (-1.0 / (0.012 * std::pow (60.0, (double) p.gate) * sr));
    for (int t = 0; t < numDrums; ++t)
    {
        const auto* clip = drums->clips[(size_t) t].get();
        auto& pair = drumVoices[(size_t) t];
        if (clip == nullptr || ! (pair[0].active || pair[1].active)) continue;
        const float gain = juce::Decibels::decibelsToGain (drumLevelDb[(size_t) t].load());
        const double inc = clip->sampleRate / sr * std::pow (2.0, (p.pitch + p.fine * 0.01 + drumTune[(size_t) t].load()) / 12.0);
        const int last = clip->audio.getNumSamples() - 1;
        const float* s[2] { clip->audio.getReadPointer (0), clip->audio.getReadPointer (1) };
        for (auto& v : pair)
        {
            if (! v.active) continue;
            for (int i = 0; i < n; ++i)
            {
                const int a = (int) v.pos;
                if (a >= last || v.decay < 1.0e-5f) { v.active = false; break; }       // 聞こえなくなったら終える
                if (v.hold == 0) v.releasing = true;
                if (v.releasing) { v.env -= releaseInc; if (v.env <= 0.0f) { v.active = false; break; } }
                const float f = (float) (v.pos - a), amp = v.env * v.decay * gain;
                l[i] += (s[0][a] + (s[0][a + 1] - s[0][a]) * f) * amp;
                r[i] += (s[1][a] + (s[1][a + 1] - s[1][a]) * f) * amp;
                if (v.hold > 0) --v.hold; else v.decay *= decay;   // つないでいる間は減衰させない
                v.pos += inc;
            }
        }
    }
}

void Engine::refreshMixFlags()
{
    const int n = juce::jlimit (1, maxMotionBars, mixBars.load()) * motionPerBar;
    for (size_t k = 0; k < numLayers; ++k)
    {
        bool f = false, m = false;
        for (int i = 0; i < n; ++i) { const auto v = mix[k][(size_t) i].load(); f |= hasFader (v); m |= hasMute (v); }
        mixHasFader[k] = f;
        mixHasMute[k] = m;
    }
}

// レイヤーの音量。記録した動きがあればそれに従い、画面で触ったら、タイムラインの終わりまで触ったほうを優先する
void Engine::mixLayer (int layer, float* l, float* r, int n, const LayerParams& p, const Transport& t, bool rec, bool mixing)
{
    const auto k = (size_t) layer;
    auto& s = mixState[k];
    const int held = mixHeld[k], touched = mixTouch[k].exchange (0) | held;
    s.latched = t.running ? s.latched | touched : 0;
    if (wasMixing && ! mixing) s.latched = held;   // 録音を終えたら、書いた動きを再生する
    const bool follows = mixHasMute[k] || mixing, moves = t.running && (mixHasFader[k] || follows);
    const float baseDb = mixing ? takeDb[k].load() : p.volumeDb;
    const bool baseMute = mixing ? takeMute[k].load() : p.mute;
    float db = p.volumeDb, target = faderGain (db);
    bool muted = p.mute;
    if (s.fresh) { s.gain = target; s.fresh = false; }
    if (! moves)
        for (int i = 0; i < n; ++i) { s.gain += (target - s.gain) * mixCoef; l[i] *= s.gain; r[i] *= s.gain; }
    else
    {
        const int total = juce::jlimit (1, maxMotionBars, mixBars.load()) * motionPerBar;
        const double perPoint = t.barLength / motionPerBar, step = t.bpm / 60.0 / sr / perPoint;
        const double start = std::llround (t.barStart / t.barLength) * (double) motionPerBar + (t.ppq - t.barStart) / perPoint + 1.0e-7;
        auto wrap = [total] (juce::int64 i) { return (size_t) (((i % total) + total) % total); };
        float from = target, to = target;
        juce::int64 loaded = std::numeric_limits<juce::int64>::min();
        for (int i = 0; i < n; ++i)
        {
            const double at = start + i * step;
            const auto point = (juce::int64) std::floor (at);
            if (point != loaded)
            {
                loaded = point;
                auto& cell = mix[k][wrap (point)];
                if (point != s.lastPoint && wrap (point) == 0) s.latched = held;      // 一巡したら、記録に戻る
                s.lastPoint = point;
                if (rec && mixing && s.latched != 0)
                {
                    auto v = cell.load();
                    if (s.latched & mixFader) { v = (v & 0xffff0000u) | packFader (p.volumeDb); mixHasFader[k] = true; }
                    if (s.latched & mixMute)  { v = (v & 0xffffu) | packMute (p.mute); mixHasMute[k] = true; }
                    cell = v;
                    recorded = true;
                }
                const auto a = cell.load(), b = mix[k][wrap (point + 1)].load();
                db = (s.latched & mixFader) ? p.volumeDb : hasFader (a) ? faderOf (a) : baseDb;
                from = faderGain (db);
                to = ! (s.latched & mixFader) && hasFader (a) && hasFader (b) ? faderGain (faderOf (b)) : from;
                muted = (s.latched & mixMute) ? p.mute : hasMute (a) ? muteOf (a) : baseMute;
            }
            target = follows && muted ? 0.0f : from + (to - from) * (float) (at - (double) point);
            s.gain += (target - s.gain) * mixCoef;
            l[i] *= s.gain;
            r[i] *= s.gain;
        }
    }
    shownDb[k] = db;
    shownMute[k] = muted;
    meter[k] = juce::jmax (meter[k].load(), juce::FloatVectorOperations::findMaximum (l, n), -juce::FloatVectorOperations::findMinimum (l, n), juce::jmax (juce::FloatVectorOperations::findMaximum (r, n), -juce::FloatVectorOperations::findMinimum (r, n)));
}

void Engine::applyMaster (float* l, float* r, int n, const EngineParams& p, const Transport& t, bool rec)
{
    const double perSample = t.bpm / 60.0 / sr, samplesPerBeat = 1.0 / perSample;
    const int total = juce::jlimit (1, maxMotionBars, motionBars.load()) * motionPerBar;
    const double perPoint = t.barLength / motionPerBar, start = std::llround (t.barStart / t.barLength) * (double) motionPerBar + (t.ppq - t.barStart) / perPoint;
    auto wrap = [total] (juce::int64 i) { return (size_t) (((i % total) + total) % total); };

    for (size_t slot = 0; slot < xySlots; ++slot)
    {
        auto& track = motion[slot];
        const auto& live = p.xy[slot];
        if (rec && recordTarget == recordFx && live.type >= 0)                // このブロックで通る点を、今の位置で書き換える
        {
            const auto packed = packXy (live);
            const auto end = (juce::int64) std::floor (start + n * perSample / perPoint);
            for (auto i = (juce::int64) std::floor (start); i <= end; ++i) track[wrap (i)] = packed;
            recorded = true;
        }
        XyPoint c = live, from, to;
        juce::int64 loaded = std::numeric_limits<juce::int64>::min();
        bool plays = live.type < 0 && t.running && ! p.xyMute;
        if (plays)                                 // このブロックで通る点に記録がなければ、読まない
        {
            plays = false;
            const auto end = (juce::int64) std::floor (start + n * perSample / perPoint + 1.0e-7) + 1;
            for (auto i = (juce::int64) std::floor (start + 1.0e-7); i <= end && ! plays; ++i) plays = track[wrap (i)] != 0;
        }
        if (live.type < 0 && ! plays && masters[slot].resting())
        {
            masters[slot].listen (l, r, n);
            shownXy[slot] = 0;
            continue;
        }
        for (int i = 0; i < n; ++i)
        {
            if (plays)                            // 記録した動きを、点と点の間をならしながら読む
            {
                const double at = start + i * perSample / perPoint + 1.0e-7;
                const auto k = (juce::int64) std::floor (at);
                if (k != loaded) { loaded = k; from = unpackXy (track[wrap (k)]); to = unpackXy (track[wrap (k + 1)]); }
                c = from;
                if (from.type >= 0 && from.type == to.type) { const float f = (float) (at - (double) k); c.x += (to.x - from.x) * f; c.y += (to.y - from.y) * f; }
            }
            masters[slot].tick (l[i], r[i], c, t.running ? t.ppq + i * perSample : freeBeat + i * perSample, samplesPerBeat);
        }
        shownXy[slot] = packXy (c);
    }
    freeBeat = t.running ? 0.0 : freeBeat + n * perSample;
    shownMotion = t.running ? (float) ((start - std::floor (start / total) * total) / total) : -1.0f;
}

void Engine::process (juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi,
                      const EngineParams& p, const Transport& t)
{
    out.clear();
    const int n = out.getNumSamples();
    if (n == 0 || out.getNumChannels() < 2) return;

    {
        const juce::SpinLock::ScopedTryLockType sl (kitLock);
        for (auto& s : samplers)
            if (sl.isLocked() && s.pending != nullptr && s.trash == nullptr)
            {
                if (s.current == nullptr || s.current->clip != s.pending->clip)
                    for (auto& v : s.voices) v = {};
                std::swap (s.trash, s.current);
                std::swap (s.current, s.pending);
            }
        if (sl.isLocked() && drumsPending != nullptr && drumsTrash == nullptr)
        {
            for (int i = 0; i < numDrums; ++i)     // 音が替わったものだけ止める
                if (drums == nullptr || drums->clips[(size_t) i] != drumsPending->clips[(size_t) i])
                    for (auto& v : drumVoices[(size_t) i]) v = {};
            std::swap (drumsTrash, drums);
            std::swap (drums, drumsPending);
        }
    }

    // ---- このブロックで起きることを集める ----
    static constexpr int laneLayers[] = { sampleLayer, bassLayer, sample2Layer };
    numEvents = 0;
    const double ppqPerSample = t.bpm / 60.0 / sr;
    const double ppqEnd = t.ppq + n * ppqPerSample;

    const bool jumped = ! wasRunning || std::abs (t.ppq - expectedPpq) > 0.01;
    const bool rec = recording.load() && t.running && ! jumped;
    const bool mixing = recording.load() && recordTarget == recordMix && t.running;
    // MUTE。動きを記録したレイヤーは、鳴らしたまま音量で消す。だから、途中から戻しても続きが聞こえる
    std::array<bool, numLayers> silent;
    for (int k = 0; k < numLayers; ++k)
    {
        const bool m = p.at (k).mute && ! mixing && ! mixHasMute[(size_t) k];
        silent[(size_t) k] = m;
        if (m && ! mixState[(size_t) k].wasMuted)  // 鳴っているパターンの音も、すぐ止める
        {
            if (k == drumLayer) { for (auto& row : drumVoices) for (auto& v : row) if (v.active && ! v.live) v.releasing = true; }
            else if (k == bassLayer) { for (auto& v : bass.voices) if (v.note < 0) v.releasing = true; }
            else for (auto& v : samplers[k == sample2Layer ? 1 : 0].voices) if (v.note < 0) v.releasing = true;
        }
        mixState[(size_t) k].wasMuted = m;
    }
    if (! rec) { for (int l : laneLayers) lane (l).takes.fill ({}); drumTakes.fill ({}); }

    const bool holding = holdMode.load();          // Click なら、鍵盤を離しても最後まで鳴らす。パッドと同じ
    // ベースの音には終わりがないので、Click では決まった長さで止める
    auto liveLength = [&] (int layer) { return layer == bassLayer && ! holding ? (juce::int64) (0.5 * sr) : (juce::int64) -1; };

    // パッド。書き込みはパターンを読む前に済ませる
    {
        const auto scope = padFifo.read (padFifo.getNumReady());
        scope.forEach ([&] (int i)
        {
            const auto e = padQueue[(size_t) i];
            if (! juce::isPositiveAndBelow (e.layer, (int) numLayers)) return;
            if (e.down) addEvent ({ 0, 2, e.row, padNote + e.row, liveLength (e.layer), false, e.layer, false });
            else        addEvent ({ 0, 3, e.row, padNote + e.row, 0, true, e.layer, false });
            if (rec) { if (e.down) beginTake (e.layer, e.row, t.ppq, t); else endTake (e.layer, e.row, t.ppq, t); }
        });
    }

    // MIDI: チャンネル 2 = Bass, 3 = Sample2, 10 = ドラム。ほかは keyLayer (ふだんは Sample)
    auto midiTarget = [&] (const juce::MidiMessage& m)
    {
        const int ch = m.getChannel();
        const int layer = ch == 10 ? (int) drumLayer : ch == 2 ? (int) bassLayer : ch == 3 ? (int) sample2Layer : juce::jlimit (0, numLayers - 1, keyLayer.load());
        return std::pair<int, int> { layer, m.getNoteNumber() - (layer == bassLayer ? bassLowest : 36) };
    };
    if (rec)
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (! m.isNoteOnOrOff()) continue;
            const double at = t.ppq + juce::jlimit (0, n - 1, meta.samplePosition) * ppqPerSample;
            const auto [layer, row] = midiTarget (m);
            if (m.isNoteOn()) beginTake (layer, row, at, t); else endTake (layer, row, at, t);
        }

    if (t.running)
    {
        // 1小節を perBar 等分する。拍子が 3/4 でも小節にぴったり収まる
        auto advance = [&] (Clock& c, int perBar, int numBars, auto&& onStep)
        {
            perBar = juce::jlimit (1, maxStepsPerBar, perBar);
            const int total = perBar * juce::jlimit (1, maxBars, numBars);
            const double stepLen = t.barLength / perBar;
            const auto barFirst = (juce::int64) std::llround (t.barStart / t.barLength) * perBar;
            if (jumped || perBar != c.lastPerBar || t.barLength != c.lastBarLength)
            {
                // 再生開始やループの折り返しでは、直前のステップに十分近ければすぐ鳴らす。
                // 再生中に分割数を変えたときは、次のステップから
                const double pos = (double) barFirst + (t.ppq - t.barStart) / stepLen;
                const double fl = std::floor (pos + 1.0e-4);
                c.next = (juce::int64) (pos - fl < (jumped ? 0.25 : 1.0e-3) ? fl : fl + 1.0);
                c.lastPerBar = perBar;
                c.lastBarLength = t.barLength;
            }
            for (;; ++c.next)
            {
                const double at = t.barStart + (double) (c.next - barFirst) * stepLen;
                if (at >= ppqEnd - 1.0e-9) break;
                onStep (juce::jlimit (0, n - 1, (int) std::llround ((at - t.ppq) / ppqPerSample)),
                        (int) (((c.next % total) + total) % total), total, stepLen, c.next);
            }
        };

        for (int layer : laneLayers)
        {
            auto& ln = lane (layer);
            const auto& q = p.at (layer);
            const Kit* kit = layer == bassLayer ? nullptr : samplers[layer == sample2Layer ? 1 : 0].current.get();
            advance (clocks[(size_t) layer], ln.perBar, ln.bars, [&] (int offset, int idx, int total, double stepLen, juce::int64 abs)
            {
                ln.shownStep = idx;
                const int row = ln.steps[(size_t) idx].load();
                if (silent[(size_t) layer] || row < 0 || abs == ln.skip) return;
                int cells = 1;                     // つながっているマスの数
                while (idx + cells < total && ln.steps[(size_t) (idx + cells)].load() == held) ++cells;
                if (layer == bassLayer)
                {
                    // つないだ音のすぐ次に音があれば、そこまで切らずに鳴らす。Acid はそのまま滑ってつながる
                    const bool runsOn = cells > 1 && ln.steps[(size_t) ((idx + cells) % total)].load() >= 0;
                    const auto length = runsOn ? (juce::int64) (cells * stepLen / ppqPerSample) + 64
                                               : (juce::int64) ((cells - 1 + q.gate) * stepLen / ppqPerSample);
                    addEvent ({ offset, 1, row, -1, length, false, layer, ln.steps[(size_t) ((idx + total - 1) % total)].load() == held });
                    return;
                }
                int dist = 1;
                while (dist < total && ! (kit != nullptr && kit->sounds (ln.steps[(size_t) ((idx + dist) % total)].load()))) ++dist;
                // つないだ音は最後のマスまで鳴らし、GATE は最後のマスにだけ効かせる
                const auto length = cells > 1 ? (juce::int64) ((cells - 1 + q.gate) * stepLen / ppqPerSample)
                                  : q.gate >= 0.999f ? (juce::int64) -1
                                                     : juce::jmax ((juce::int64) (0.012 * sr), (juce::int64) (dist * stepLen / ppqPerSample * q.gate));
                addEvent ({ offset, 1, row, -1, length, false, layer, cells > 1 });
            });
        }
        advance (clocks[drumLayer], drumStepsPerBar, drumBars, [&] (int offset, int idx, int total, double stepLen, juce::int64 abs)
        {
            shownDrumStep = idx;
            if (silent[drumLayer]) return;
            for (int d = 0; d < numDrums; ++d)
            {
                const auto& row = drumSteps[(size_t) d];
                if (row[(size_t) idx].load() != 1 || abs == drumSkip[(size_t) d]) continue;
                int cells = 1;
                while (idx + cells < total && row[(size_t) (idx + cells)].load() == 2) ++cells;
                addEvent ({ offset, 1, d, -1, cells > 1 ? (juce::int64) (cells * stepLen / ppqPerSample) : (juce::int64) -1, false, drumLayer, false });
            }
        });
        expectedPpq = ppqEnd;
    }
    else
    {
        for (int l : laneLayers) lane (l).shownStep = -1;
        shownDrumStep = -1;
        if (wasRunning)                           // 停止したら鳴り残さない
        {
            for (auto& s : samplers) for (auto& v : s.voices) if (v.note < 0) v.releasing = true;
            for (auto& v : bass.voices) if (v.note < 0) v.releasing = true;
            for (auto& row : drumVoices) for (auto& v : row) if (v.active && ! v.live) v.releasing = true;   // 長いシンバルも
        }
    }
    wasRunning = t.running;

    for (int l : laneLayers)
    {
        const int aud = lane (l).audition.exchange (-1);
        if (aud >= 0) addEvent ({ 0, 2, aud, -2, l == bassLayer ? (juce::int64) (0.3 * sr) : (juce::int64) -1, false, l, false });
    }
    const int audDrum = auditionDrum.exchange (-1);
    if (audDrum >= 0) addEvent ({ 0, 2, audDrum, -2, -1, false, drumLayer, false });

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int off = juce::jlimit (0, n - 1, meta.samplePosition);
        if (m.isNoteOnOrOff())
        {
            const auto [layer, row] = midiTarget (m);
            // Hold で弾いているベースは、前の鍵盤を押したまま次を弾くと、つないだ音として扱う
            if (m.isNoteOn())  addEvent ({ off, 2, row, m.getNoteNumber(), liveLength (layer), false, layer, holding && layer == bassLayer });
            else if (holding)  addEvent ({ off, 0, row, m.getNoteNumber(), 0, true, layer, false });
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) addEvent ({ off, 0, 0, -1, 0, true, -1, false });
    }
    std::sort (events.begin(), events.begin() + numEvents,
               [] (auto& a, auto& b) { return a.offset != b.offset ? a.offset < b.offset : a.order < b.order; });

    // ---- 音を鳴らす ----
    if (work.getNumSamples() < n) work.setSize (2 * numLayers, n, false, false, true);
    work.clear (0, n);
    float *wl[numLayers], *wr[numLayers];
    for (int l = 0; l < numLayers; ++l) { wl[l] = work.getWritePointer (2 * l); wr[l] = work.getWritePointer (2 * l + 1); }

    auto ratio = [] (const LayerParams& q) { return std::pow (2.0, (q.pitch + q.fine * 0.01) / 12.0); };
    const double ratios[] { ratio (p.sample), ratio (p.sample2), ratio (p.bass) };
    int done = 0;
    auto renderTo = [&] (int end)
    {
        if (end <= done) return;
        for (int s = 0; s < 2; ++s)
            if (auto& smp = samplers[(size_t) s]; smp.current != nullptr)
            {
                const int l = s == 1 ? sample2Layer : sampleLayer;
                smp.render (wl[l] + done, wr[l] + done, end - done, smp.current->clip->sampleRate / sr * ratios[s], attackInc, releaseInc);
            }
        renderDrums (wl[drumLayer] + done, wr[drumLayer] + done, end - done, p.drums);
        bass.render (wl[bassLayer] + done, wr[bassLayer] + done, end - done, ratios[2], sr);
        done = end;
    };
    auto stopNotes = [] (auto& voices, int note) { for (auto& v : voices) if (v.active && (note < 0 || v.note == note)) v.releasing = true; };
    for (int e = 0; e < numEvents; ++e)
    {
        const auto& ev = events[(size_t) e];
        renderTo (ev.offset);
        auto& smp = samplers[ev.layer == sample2Layer ? 1 : 0];
        if (ev.layer < 0) { for (auto& s : samplers) stopNotes (s.voices, -1); stopNotes (bass.voices, -1); }
        else if (ev.layer == drumLayer)
        {
            if (! ev.off) triggerDrum (ev.row, ev.length, ev.note != -1);
            else if (juce::isPositiveAndBelow (ev.row, (int) numDrums))
                for (auto& v : drumVoices[(size_t) ev.row]) if (v.active && v.live) v.releasing = true;
        }
        else if (ev.off) { if (ev.layer == bassLayer) stopNotes (bass.voices, ev.note); else stopNotes (smp.voices, ev.note); }
        else if (ev.layer == bassLayer) bass.trigger (ev.row, ev.note, ev.length, ev.sustain, sr);
        else smp.trigger (ev.row, ev.note, ev.length, ev.sustain);
    }
    renderTo (n);

    // ---- レイヤーごとに仕上げて、混ぜる ----
    auto* l = out.getWritePointer (0);
    auto* r = out.getWritePointer (1);
    for (int k = 0; k < numLayers; ++k)
    {
        auto& q = quiet[(size_t) k];
        const bool sounding = juce::jmax (work.getMagnitude (2 * k, 0, n), work.getMagnitude (2 * k + 1, 0, n)) > 0.0f;
        q = sounding ? 0 : juce::jmin (q, 1 << 28) + n;
        if (q > sr * 6.0)                          // 残響も消えたら休む。鳴らないレイヤーは負荷にならない
        {
            if (! chains[(size_t) k].firstBlock) for (auto& s : scopes[(size_t) k].data) s.store (0.0f, std::memory_order_relaxed);
            chains[(size_t) k].firstBlock = true;
            mixLayer (k, wl[k], wr[k], n, p.at (k), t, rec, mixing);         // 音がなくても、フェーダーの動きは記録する
            continue;
        }
        auto whole = p.at (k);
        whole.volumeDb = 0;                        // 音量はフェーダーの段でかける
        chains[(size_t) k].process (wl[k], wr[k], n, whole, t, ppqPerSample, scopes[(size_t) k]);
        mixLayer (k, wl[k], wr[k], n, p.at (k), t, rec, mixing);
        juce::FloatVectorOperations::add (l, wl[k], n);
        juce::FloatVectorOperations::add (r, wr[k], n);
    }
    wasMixing = mixing;
    if (t.running)
    {
        const double bars = juce::jlimit (1, maxMotionBars, mixBars.load()), at = (std::llround (t.barStart / t.barLength) + (t.ppq - t.barStart) / t.barLength) / bars;
        shownMix = (float) (at - std::floor (at));
    }
    else shownMix = -1.0f;
    applyMaster (l, r, n, p, t, rec);
    auto limit = [this] (float x)                  // 重なって大きくなりすぎた山だけを丸める
    {
        const float a = std::abs (x);
        peakBeforeLimit = juce::jmax (peakBeforeLimit, a);
        return a <= 0.85f ? x : std::copysign (0.85f + 0.149f * std::tanh ((a - 0.85f) / 0.149f), x);
    };
    for (int i = 0; i < n; ++i) { l[i] = limit (l[i]); r[i] = limit (r[i]); }

    int mask = 0;
    for (int d = 0; d < numDrums; ++d)
        for (auto& v : drumVoices[(size_t) d]) if (v.active && ! v.releasing && v.decay > 0.05f) mask |= 1 << d;
    shownDrums = mask;

    for (auto& s : samplers)
    {
        const Voice* shown = nullptr;
        for (auto& v : s.voices) if (v.active && ! v.releasing) shown = &v;
        s.shown = shown != nullptr ? shown->slice : -1;
        if (shown != nullptr) s.shownPos = (float) (shown->pos / s.current->clip->audio.getNumSamples());
    }
    int pitch = -1;
    for (auto& v : bass.voices) if (v.active && ! v.releasing) pitch = v.pitch;
    bass.shown = pitch;
}
}
