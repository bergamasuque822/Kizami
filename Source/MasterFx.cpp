// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
// XY ページのエフェクト。全部のレイヤーを混ぜたあとにかかる。ブラウザー版 (web/engine.js の K.master) と同じ式
#include "Engine.h"

namespace kizami
{
const char* const xyNames[numXy] = { "Filter", "Slicer", "Loop", "Reverb", "Delay", "Flanger", "Crush" };
static constexpr double tau = juce::MathConstants<double>::twoPi;
static const double slicerBeats[] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
static const double loopBeats[]   = { 2.0, 1.0, 0.5, 0.25, 0.125 };
static const double delayBeats[]  = { 0.25, 1.0 / 3.0, 0.5, 0.75, 1.0 };
static const double loopPitch[]   = { -12.0, -5.0, 0.0, 7.0, 12.0 };
template <size_t N> static int zone (const double (&)[N], double v) { return juce::jlimit (0, (int) N - 1, (int) (v * (double) N)); }

juce::String xyDescribeX (int type, double x)
{
    static const char* const slicer[] = { "1/4", "1/8", "1/8 T", "1/16", "1/16 T", "1/32" };
    static const char* const loop[]   = { "1/2", "1/4", "1/8", "1/16", "1/32" };
    static const char* const delay[]  = { "1/16", "1/8 T", "1/8", "1/8 dot", "1/4" };
    auto hz = [] (double f) { return f >= 1000 ? juce::String (f / 1000, 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; };
    switch (type)
    {
        case xyFilter:  return x < 0.46 ? "LOW PASS " + hz (Engine::Master::lowHz (x)) : x > 0.54 ? "HIGH PASS " + hz (Engine::Master::highHz (x)) : juce::String ("Off");
        case xySlicer:  return slicer[zone (slicerBeats, x)];
        case xyLoop:    return loop[zone (loopBeats, x)];
        case xyReverb:  return juce::String (Engine::Master::reverbSeconds (x), 1) + " s";
        case xyDelay:   return delay[zone (delayBeats, x)];
        case xyFlanger: return juce::String (Engine::Master::flangerHz (x), 2) + " Hz";
        default:        return hz (Engine::Master::crushHz (x));
    }
}

juce::String xyDescribeY (int type, double y)
{
    if (type == xyLoop) { const int st = (int) loopPitch[zone (loopPitch, y)]; return (st > 0 ? "+" : "") + juce::String (st) + " st"; }
    if (type == xyCrush) return juce::String (Engine::Master::crushBits (y), 1) + " bit";
    return juce::String (juce::roundToInt (y * 100)) + "%";
}

juce::uint32 packXy (const XyPoint& p)
{
    if (p.type < 0) return 0;
    auto q = [] (float v) { return (juce::uint32) juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 16383.0f); };
    return (juce::uint32) (p.type + 1) << 28 | q (p.x) << 14 | q (p.y);
}

XyPoint unpackXy (juce::uint32 v)
{
    const int type = (int) (v >> 28) - 1;
    if (type < 0 || type >= numXy) return {};
    return { type, (float) ((v >> 14) & 16383) / 16383.0f, (float) (v & 16383) / 16383.0f };
}

//==============================================================================
void Engine::Master::prepare (double rate)
{
    *this = {};
    sr = rate;
    const auto size = (size_t) std::ceil (3.1 * sr), longest = (size_t) std::ceil (6.1 * sr);       // 20 BPM の1拍と2拍まで
    for (int c = 0; c < 2; ++c)
    {
        ring[c].assign (longest, 0.0f);
        grab[c].assign (longest, 0.0f);
        echo[c].assign (size, 0.0f);
        comb[c].assign ((size_t) std::ceil (0.02 * sr) + 4, 0.0f);
    }
    reverb.prepare (sr);
    gateStep = 1.0 / (0.006 * sr);
    follow = 1.0 - std::exp (-1.0 / (0.014 * sr));
    sliceCoef = 1.0 - std::exp (-1.0 / (0.0012 * sr));
    joinCoef = std::exp (-1.0 / (0.0015 * sr));
    echoLow = 1.0 - std::exp (-tau * 4500.0 / sr);
    echoHigh = 1.0 - std::exp (-tau * 120.0 / sr);
    asleep = (int) (3.2 * sr);
    reverbQuiet = echoQuiet = asleep;
}

// 触れた瞬間に、そのエフェクトを始める
void Engine::Master::begin (const XyPoint& c, double beat, double samplesPerBeat)
{
    now = c.type;
    x = c.x;
    y = c.y;
    lpX = speedX = -1;
    if (now == xyLoop)
    {
        // いちばん近い拍の区切りまでさかのぼって取り込む。だから、繰り返しは拍に合う
        const double z = loopBeats[zone (loopBeats, x)], from = std::floor (beat / z + 1.0e-6) * z;
        const int size = (int) ring[0].size();
        grabbed = juce::jlimit (0, size, (int) std::llround ((beat - from) * samplesPerBeat));
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < grabbed; ++i) grab[ch][(size_t) i] = ring[ch][(size_t) ((ringPos - grabbed + i + size) % size)];
        since = grabbed;
        loopLength = 0;
        join[0] = join[1] = 0;
    }
    if (now == xySlicer) slice = 1;
    if (now == xyFlanger) { for (auto& b : comb) std::fill (b.begin(), b.end(), 0.0f); lfo = 0; }
    if (now == xyFilter) for (auto& s : svf) s = {};
    if (now == xyCrush) { crushPhase = 1; }
}

double Engine::Master::filter (Svf2& s, double in, bool high, double k)
{
    auto& f = s;
    const double v3 = in - f.b, v1 = f.a1 * f.a + f.a2 * v3, v2 = f.b + f.a2 * f.a + f.a3 * v3;
    f.a = 2.0 * v1 - f.a;
    f.b = 2.0 * v2 - f.b;
    return high ? in - k * v1 - v2 : v2;
}

void Engine::Master::listen (const float* l, const float* r, int n)
{
    const int size = (int) ring[0].size();
    const float* in[2] = { l, r };
    for (int done = 0; done < n;)
    {
        const int part = juce::jmin (n - done, size - ringPos);
        for (int ch = 0; ch < 2; ++ch) std::copy (in[ch] + done, in[ch] + done + part, ring[ch].begin() + ringPos);
        done += part;
        ringPos = (ringPos + part) % size;
    }
}

void Engine::Master::tick (float& l, float& r, const XyPoint& c, double beat, double samplesPerBeat)
{
    const double in[2] = { l, r };
    const int size = (int) ring[0].size();

    // ---- 始まりと終わり。替えるときは、いったん元の音に戻してから次へ ----
    if (c.type >= 0 && c.type != now && gate <= 0.0) begin (c, beat, samplesPerBeat);
    const bool on = c.type >= 0 && c.type == now;
    if (on) { x += (c.x - x) * follow; y += (c.y - y) * follow; rawX = c.x; rawY = c.y; }
    gate = juce::jlimit (0.0, 1.0, gate + (on ? gateStep : -gateStep));

    for (int ch = 0; ch < 2; ++ch) ring[ch][(size_t) ringPos] = (float) in[ch];      // Loop のために、少し前までの音を覚えておく
    if (++ringPos == size) ringPos = 0;

    double out[2] = { in[0], in[1] };
    if (gate > 0.0)
    {
        double wet[2] = { in[0], in[1] };
        switch (now)
        {
            case xyFilter:
            {
                if (std::abs (x - lpX) > 1.0e-6 || std::abs (y - lpY) > 1.0e-6)
                {
                    lpX = x; lpY = y;
                    damping = dampingOf (y);
                    auto set = [this] (Svf2& s, double hz) { const double g = std::tan (juce::MathConstants<double>::pi * juce::jmin (hz, 0.45 * sr) / sr); s.a1 = 1.0 / (1.0 + g * (g + damping)); s.a2 = g * s.a1; s.a3 = g * s.a2; };
                    for (int ch = 0; ch < 2; ++ch) { set (svf[ch], lowHz (x)); set (svf[2 + ch], highHz (x)); }
                }
                const double low = juce::jlimit (0.0, 1.0, (0.5 - x) * 24.0), high = juce::jlimit (0.0, 1.0, (x - 0.5) * 24.0), level = 1.0 - 0.45 * y;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const double a = filter (svf[ch], in[ch], false, damping), b = filter (svf[2 + ch], in[ch], true, damping);
                    wet[ch] += (a * level - in[ch]) * low + (b * level - in[ch]) * high;
                }
                break;
            }
            case xySlicer:
            {
                const double p = beat / slicerBeats[zone (slicerBeats, rawX)] + 1.0e-7, phase = p - floorOf (p);
                slice += ((phase < 0.92 - 0.77 * y ? 1.0 : 0.0) - slice) * sliceCoef;
                wet[0] *= slice; wet[1] *= slice;
                break;
            }
            case xyLoop:
            {
                const int most = juce::jmin (size, (int) std::llround (2.0 * samplesPerBeat));
                if (grabbed < most) { for (int ch = 0; ch < 2; ++ch) grab[ch][(size_t) grabbed] = (float) in[ch]; ++grabbed; }
                const int length = juce::jlimit (8, size, (int) std::llround (loopBeats[zone (loopBeats, rawX)] * samplesPerBeat));
                static const std::array<double, 5> ratios = [] { std::array<double, 5> v {}; for (size_t i = 0; i < 5; ++i) v[i] = std::pow (2.0, loopPitch[i] / 12.0); return v; }();
                const double ratio = ratios[(size_t) zone (loopPitch, rawY)];
                bool jump = length != loopLength || ratio != loopRatio;
                loopLength = length; loopRatio = ratio;
                if (since >= length)
                {
                    const int q = (int) (since % length);
                    const double pos = std::fmod (q * ratio, (double) length);
                    const int a = (int) pos, b = a + 1 < length ? a + 1 : 0;
                    jump = jump || q == 0 || pos < loopPos;
                    loopPos = pos;
                    for (int ch = 0; ch < 2; ++ch) wet[ch] = grab[ch][(size_t) a] + (grab[ch][(size_t) b] - grab[ch][(size_t) a]) * (pos - a);
                }
                ++since;
                for (int ch = 0; ch < 2; ++ch)     // つなぎ目の段差を、短い余韻でならす
                {
                    if (jump) join[ch] = last[ch] - wet[ch];
                    wet[ch] += join[ch];
                    join[ch] *= joinCoef;
                    last[ch] = wet[ch];
                }
                break;
            }
            case xyFlanger:
            {
                if (std::abs (x - speedX) > 1.0e-7) { speedX = x; speed = flangerHz (x) / sr; }
                lfo += speed;
                lfo -= floorOf (lfo);
                const int len = (int) comb[0].size();
                const double depth = 0.45 + 0.55 * y, back = 0.15 + 0.7 * y;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const double d = (0.0006 + 0.0054 * (0.5 - 0.5 * sinTurns (lfo + 0.25 * (ch + 1)))) * sr;
                    double at = combPos - d;
                    if (at < 0) at += len;
                    const int a = (int) at, b = a + 1 < len ? a + 1 : 0;
                    const double v = comb[ch][(size_t) a] + (comb[ch][(size_t) b] - comb[ch][(size_t) a]) * (at - a);
                    comb[ch][(size_t) combPos] = (float) std::tanh (in[ch] + back * v);
                    wet[ch] = 0.8 * (in[ch] + depth * v);
                }
                if (++combPos == len) combPos = 0;
                break;
            }
            case xyCrush:
            {
                if (std::abs (x - speedX) > 1.0e-7) { speedX = x; speed = crushHz (x) / sr; }
                crushPhase += speed;
                if (crushPhase >= 1.0)
                {
                    crushPhase -= std::floor (crushPhase);
                    const double step = std::pow (2.0, 1.0 - crushBits (y));
                    for (int ch = 0; ch < 2; ++ch) crushed[ch] = step * std::floor (in[ch] / step + 0.5);
                }
                wet[0] = crushed[0]; wet[1] = crushed[1];
                break;
            }
            default: break;                        // Reverb と Delay は下で足す
        }
        out[0] += (wet[0] - in[0]) * gate;
        out[1] += (wet[1] - in[1]) * gate;
    }
    else if (! on) now = -1;

    // ---- 残響とやまびこ。指を離しても、余韻は最後まで鳴る ----
    const double toReverb = now == xyReverb ? gate * y : 0.0, toEcho = now == xyDelay ? gate * juce::jmin (1.0, 1.4 * y) : 0.0;
    if (toReverb > 0.0 || reverbQuiet < asleep)
    {
        if (now == xyReverb && gate > 0.0 && std::abs (x - reverbX) > 0.002) { reverbX = x; reverb.setAmount ((float) (2.6 * x - 0.2)); }
        float a = (float) (in[0] * toReverb), b = (float) (in[1] * toReverb);
        reverb.tick (a, b);
        reverbQuiet = toReverb > 0.0 || std::abs (a) + std::abs (b) > 1.0e-5f ? 0 : reverbQuiet + 1;
        const double dry = 1.0 - 0.4 * toReverb;
        out[0] = out[0] * dry + 0.9 * a;
        out[1] = out[1] * dry + 0.9 * b;
    }
    if (toEcho > 0.0 || echoQuiet < asleep)
    {
        const int room = (int) echo[0].size();
        if (now == xyDelay && gate > 0.0) { echoBack = 0.2 + 0.52 * y; echoZone = zone (delayBeats, rawX); }
        const int want = juce::jlimit (1, room - 1, (int) std::llround (delayBeats[echoZone] * samplesPerBeat));
        if (echoFade >= 1.0 && want != echoTime) { echoOld = echoTime; echoTime = want; echoFade = echoQuiet >= asleep || echoOld == 0 ? 1.0 : 0.0; }
        echoFade = juce::jmin (1.0, echoFade + 1.0 / (0.025 * sr));
        double tap[2];
        for (int ch = 0; ch < 2; ++ch)
        {
            auto read = [&] (int time) { return (double) echo[ch][(size_t) ((echoPos - time + room) % room)]; };
            tap[ch] = echoFade < 1.0 ? read (echoOld) * (1.0 - echoFade) + read (echoTime) * echoFade : read (echoTime);
            echoDamp[ch] += (tap[ch] - echoDamp[ch]) * echoLow;
            echoCut[ch] += (echoDamp[ch] - echoCut[ch]) * echoHigh;
        }
        echo[0][(size_t) echoPos] = (float) (0.5 * (in[0] + in[1]) * toEcho + (echoDamp[1] - echoCut[1]) * echoBack);     // 左右に跳ねる
        echo[1][(size_t) echoPos] = (float) ((echoDamp[0] - echoCut[0]) * echoBack);
        if (++echoPos == room) echoPos = 0;
        echoQuiet = toEcho > 0.0 || std::abs (tap[0]) + std::abs (tap[1]) > 1.0e-5 ? 0 : echoQuiet + 1;
        out[0] += 0.9 * tap[0];
        out[1] += 0.9 * tap[1];
    }
    l = (float) out[0];
    r = (float) out[1];
}
}
