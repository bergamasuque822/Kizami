// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
// Kizami sound engine for the browser. Same maths as the desktop version.
// It renders one seamless loop offline; playback and WAV export use the same samples.
'use strict';
const K = {};
K.HELD = -2;                        // a step joined to the one before it (-1 is a rest)
K.maxSlices = 32; K.numDrums = 10; K.maxSteps = 256;
K.drumNames = ['Kick', 'Snare', 'Clap', 'Closed hat', 'Open hat', 'Tom', 'Rim', 'Shaker', 'Crash', 'Ride', 'Splash', 'China'];   // the first ten are the starting rows
K.drumLevels = [0, -4, -5, -10, -13, -6, -9, -15, -10, -13, -11, -11];
K.SAMPLE = 0; K.DRUM = 1; K.BASS = 2; K.SAMPLE2 = 3; K.numLayers = 4;   // the order of the inputs on the audio thread
K.bassNames = ['Sub', 'Saw', 'Pluck', 'Acid']; K.bassNotes = 24; K.bassLowest = 24;   // two octaves up from C0
const clamp = (v, a, b) => v < a ? a : v > b ? b : v;
const TAU = Math.PI * 2;

K.lowPassHz = v => 90 * Math.pow(200, v);
K.highPassHz = v => 20 * Math.pow(300, v);
K.lowPassDamping = v => 0.55 + 0.86 * v * v;
K.highPassDamping = 0.9;
K.lowPassDry = v => clamp((v - 0.95) * 20, 0, 1);
K.highPassWet = v => clamp(v * 20, 0, 1);

// ---- built-in drums, computed rather than recorded ----
const random = seed => {                         // a 48-bit generator in two halves, the same sequence as the desktop version
  let lo = seed, hi = 0;
  return () => {
    const a = lo * 15525485 + 11, b = hi * 15525485 + lo * 1502 + Math.floor(a / 16777216);
    lo = a % 16777216; hi = b % 16777216;
    return (hi * 256 + Math.floor(lo / 65536)) / 4294967296;
  };
};
// Hats and cymbals. A metal plate rings at many pitches at once, and each dies away at its own speed.
// Five bands, each a bundle of ringing modes and a fine hiss. Higher bands open up later and fade sooner
const METALS = [                               // Closed hat, Open hat, Crash, Ride, Splash, China: seconds, strike, grit, [from, to, modes, gain, decay, attack, noise]
  [0.15, 0.45, 0, [[600, 1800, 10, 0.1, 0.016, 0.0003, 0.1], [1800, 4000, 22, 0.32, 0.021, 0.0003, 0.35], [4000, 7500, 40, 0.8, 0.024, 0.0004, 0.7], [7500, 11500, 44, 1, 0.022, 0.0005, 0.9], [11500, 16500, 36, 0.62, 0.018, 0.0005, 0.8]]],
  [1.4, 0.35, 0, [[600, 1800, 10, 0.12, 0.43, 0.0004, 0.1], [1800, 4000, 26, 0.36, 0.45, 0.0006, 0.35], [4000, 7500, 44, 0.85, 0.41, 0.001, 0.65], [7500, 11500, 48, 1, 0.35, 0.0015, 0.85], [11500, 16500, 40, 0.6, 0.32, 0.002, 0.8]]],
  [3.4, 0.4, 0, [[190, 700, 14, 0.2, 1.3, 0.001, 0.05], [700, 2200, 40, 0.55, 1.1, 0.0025, 0.2], [2200, 5000, 60, 1, 0.9, 0.005, 0.45], [5000, 9000, 64, 0.95, 0.66, 0.01, 0.7], [9000, 16000, 56, 0.6, 0.42, 0.016, 0.85]]],
  [3, 0.62, 0, [[330, 1200, 9, 0.24, 1.5, 0.0004, 0.03], [1200, 3000, 15, 0.55, 1.2, 0.0003, 0.08], [3000, 6500, 30, 0.7, 0.85, 0.0003, 0.3], [6500, 11000, 38, 0.55, 0.55, 0.0005, 0.6], [11000, 16000, 26, 0.28, 0.32, 0.0008, 0.8]]],
  [1.5, 0.42, 0, [[480, 1300, 12, 0.2, 0.34, 0.0005, 0.05], [1300, 3200, 28, 0.55, 0.32, 0.0012, 0.2], [3200, 6500, 44, 1, 0.28, 0.0025, 0.45], [6500, 11000, 48, 0.95, 0.23, 0.0045, 0.7], [11000, 16500, 40, 0.55, 0.16, 0.006, 0.85]]],
  [2.2, 0.5, 0.45, [[230, 800, 16, 0.45, 0.62, 0.0006, 0.2], [800, 2200, 38, 0.95, 0.6, 0.0015, 0.5], [2200, 5000, 52, 1, 0.5, 0.003, 0.7], [5000, 9500, 52, 0.75, 0.36, 0.006, 0.85], [9500, 16000, 40, 0.4, 0.24, 0.009, 0.9]]]
];
function synthMetal(type) {
  const rate = 48000, [seconds, strike, grit, bands] = METALS[type < 8 ? type - 3 : type - 6], n = Math.floor(seconds * rate), rnd = random(1234 + type);
  const oL = new Float64Array(n), oR = new Float64Array(n), hL = new Float64Array(n), hR = new Float64Array(n);
  for (let i = 0; i < n; i++) { const a = rnd() * 2 - 1, b = rnd() * 2 - 1; hL[i] = a; hR[i] = 0.6 * a + 0.8 * b; }     // slightly different left and right
  for (const [from, to, count, gain, decay, attack, noise] of bands) {
    const re = new Float64Array(count), im = new Float64Array(count), c = new Float64Array(count), s = new Float64Array(count), tc = new Float64Array(count), ts = new Float64Array(count), each = gain / Math.sqrt(count);
    for (let k = 0; k < count; k++) {
      const f = from + (to - from) * (k + rnd()) / count, amp = each * (0.35 + rnd()), at = TAU * rnd(), side = 1.6 * (rnd() - 0.5), fade = Math.exp(-1 / (decay * (0.55 + 0.9 * rnd()) * rate));
      re[k] = amp * Math.cos(at); im[k] = amp * Math.sin(at); c[k] = fade * Math.cos(TAU * f / rate); s[k] = fade * Math.sin(TAU * f / rate); tc[k] = Math.cos(side); ts[k] = Math.sin(side);
    }
    const mid = Math.sqrt(from * to), width = to - from, k = width / mid, g = Math.tan(Math.PI * mid / rate), a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2, hiss = gain * noise * k * Math.sqrt(rate / width) * 0.98;
    let l1 = 0, l2 = 0, r1 = 0, r2 = 0;
    for (let i = 0; i < n; i++) {
      const t = i / rate, body = Math.exp(-t / decay);
      if (body < 6e-4) break;
      const rise = 1 - Math.exp(-t / attack), hit = Math.exp(-t / (decay * 0.1)), ring = 1 - strike + strike * hit, air = hiss * ((1 - strike) * body + strike * hit);
      let x = 0, y = 0;
      for (let m = 0; m < count; m++) { const a = re[m], b = im[m]; x += a; y += a * tc[m] - b * ts[m]; re[m] = a * c[m] - b * s[m]; im[m] = a * s[m] + b * c[m]; }
      let v3 = hL[i] - l2, v1 = a1 * l1 + a2 * v3, v2 = l2 + a2 * l1 + a3 * v3; l1 = 2 * v1 - l1; l2 = 2 * v2 - l2; oL[i] += rise * (x * ring + v1 * air);
      v3 = hR[i] - r2; v1 = a1 * r1 + a2 * v3; v2 = r2 + a2 * r1 + a3 * v3; r1 = 2 * v1 - r1; r2 = 2 * v2 - r2; oR[i] += rise * (y * ring + v1 * air);
    }
  }
  let peak = 1e-9;
  for (const d of [oL, oR]) for (let i = 0; i < n; i++) { if (grit) d[i] = Math.tanh(grit * d[i]); d[i] *= Math.min(1, (n - i) / (0.25 * n)); peak = Math.max(peak, Math.abs(d[i])); }
  const cut = d => Float32Array.from(d, v => v * 0.8 / peak);
  return { L: cut(oL), R: cut(oR), rate, hat: type === 3 || type === 4 };
}
K.synthDrum = type => {
  if (type === 3 || type === 4 || type >= 8) return synthMetal(type);
  const rate = 48000, n = Math.floor([0.6, 0.35, 0.4, 0, 0, 0.5, 0.08, 0.16][type] * rate);
  const x = new Float64Array(n), rnd = random(1234 + type), noise = () => rnd() * 2 - 1;
  let phase = 0, lp1 = 0, lp2 = 0, lp3 = 0;
  const hp = (v, hz) => {
    const c = 1 - Math.exp(-TAU * hz / rate);
    lp1 += (v - lp1) * c;
    const a = v - lp1;
    lp2 += (a - lp2) * c;
    return a - lp2;
  };
  for (let i = 0; i < n; i++) {
    const t = i / rate, e = d => Math.exp(-t / d);
    let v = 0;
    if (type === 0) {
      phase += (47 + 150 * e(0.022) + 260 * e(0.004)) / rate;
      v = Math.tanh(2.2 * Math.sin(TAU * phase) * e(0.17)) + 0.25 * noise() * e(0.002);
    } else if (type === 1) {
      phase += (185 + 60 * e(0.012)) / rate;
      v = 0.55 * Math.sin(TAU * phase) * e(0.055) + 0.3 * Math.sin(TAU * phase * 1.78) * e(0.03) + 0.75 * hp(noise(), 1500) * e(0.075);
    } else if (type === 2) {
      const env = t < 0.031 ? Math.exp(-(t % 0.0105) / 0.0028) : Math.exp(-(t - 0.031) / 0.07);
      lp3 += (hp(noise(), 900) - lp3) * (1 - Math.exp(-TAU * 3800 / rate));
      v = lp3 * env;
    } else if (type === 5) {
      phase += (98 + 75 * e(0.045)) / rate;
      v = Math.sin(TAU * phase) * e(0.14) + 0.08 * noise() * e(0.006);
    } else if (type === 6) {
      v = (Math.sin(TAU * 1720 * t) + 0.7 * Math.sin(TAU * 820 * t)) * e(0.009) + 0.3 * noise() * e(0.002);
    } else {
      v = hp(noise(), 5500) * Math.min(1, t / 0.018) * Math.exp(-Math.max(0, t - 0.018) / 0.035);
    }
    x[i] = v * Math.min(1, (n - i) / (0.005 * rate));
  }
  let peak = 1e-9;
  for (const v of x) peak = Math.max(peak, Math.abs(v));
  const L = Float32Array.from(x, v => v * 0.8 / peak);
  return { L, R: L, rate, hat: false };
};

// ---- built-in bass sounds, computed while they play ----
K.midiHz = m => 440 * Math.pow(2, (m - 69) / 12);
K.bassVoice = (sound, midi, sr) => {
  let freq = K.midiHz(midi), target = freq, p1 = 0, p2 = sound === 1 ? 0.37 : 0, p3 = 0;
  const glide = 1 - Math.exp(-1 / (0.03 * sr)), s1 = [0, 0], s2 = [0, 0], fall = [[1, 1, 1], [0.16, 1, 1], [0.07, 0.45, 0.06], [0.13, 1, 1]][sound].map(s => Math.exp(-1 / (s * sr))), [f0, f1, f2] = fall;
  let e0 = 1, e1 = 1, e2 = 1;                  // decays move on by a fixed factor per sample
  const edge = (p, d) => {                     // a sawtooth with rounded corners (PolyBLEP), to keep aliasing down
    let v = 2 * p - 1;
    if (p < d) { const x = p / d; v -= x + x - x * x - 1; } else if (p > 1 - d) { const x = (p - 1) / d; v -= x * x + x + x + 1; }
    return v;
  };
  const low = (x, hz, k, s) => {
    const g = Math.tan(Math.PI * Math.min(hz, 0.45 * sr) / sr), a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2, v3 = x - s[1], v1 = a1 * s[0] + a2 * v3, v2 = s[1] + a2 * s[0] + a3 * v3;
    s[0] = 2 * v1 - s[0]; s[1] = 2 * v2 - s[1]; return v2;
  };
  return {
    slideTo(m) { target = K.midiHz(m); },
    tick(tune) {
      freq += (target - freq) * glide;
      const f = freq * tune, d = f / sr; let v;
      if (sound === 0) { v = 0.35 * Math.tanh(1.5 * Math.sin(TAU * p1) + 0.18 * Math.sin(2 * TAU * p1)); p1 += d; }
      else if (sound === 1) {
        p3 += d * 0.5; if (p3 >= 1) p3 -= 1;
        const x = 0.5 * (edge(p1, d * 1.0035) + edge(p2, d * 0.9965));
        p1 += d * 1.0035; p2 += d * 0.9965; if (p2 >= 1) p2 -= 1;
        v = 0.47 * low(x, 260 + 3 * f + 1700 * e0, 1, s1) + 0.17 * Math.sin(TAU * p3);
      } else if (sound === 2) { const s = Math.sin(TAU * p1); v = 0.6 * Math.sin(TAU * p1 + (2.4 * e0 + 0.35) * s) * (0.85 * e1 + 0.15 * e2); p1 += d; }
      else { const hz = 180 + 2 * f + 2600 * e0; v = 0.34 * Math.tanh(1.6 * low(low(edge(p1, d), hz, 0.24, s1), hz * 1.6, 1.2, s2)); p1 += d; }
      if (p1 >= 1) p1 -= 1;
      e0 *= f0; e1 *= f1; e2 *= f2;
      return v;
    },
  };
};
const tuneOf = p => Math.pow(2, (p.pitch + p.fine * 0.01) / 12);

// ---- slices ----
K.evenBounds = n => Array.from({ length: n + 1 }, (_, i) => i / n);

K.sliceGains = (clip, bounds) => bounds.slice(0, -1).map((b, i) => {
  const len = clip.L.length, a = clamp(Math.floor(b * len), 0, len - 1), e = Math.max(a + 1, Math.min(len, Math.floor(bounds[i + 1] * len)));
  let sum = 0, peak = 0;
  for (const d of [clip.L, clip.R]) for (let k = a; k < e; k++) { const v = Math.abs(d[k]); sum += v * v; if (v > peak) peak = v; }
  const rms = Math.sqrt(0.5 * sum / (e - a));
  return peak < 1e-5 ? 1 : Math.min(0.158 / Math.max(rms, 1e-6), 15.85, 0.9 / peak);
});

K.findOnsets = clip => {
  const hop = Math.max(64, Math.floor(clip.rate * 0.01)), len = clip.L.length, frames = Math.floor(len / hop), out = [];
  if (frames < 8) return out;
  const flux = new Float32Array(frames);
  let pa = 0, pb = 0, mean = 0;
  for (let i = 0; i < frames; i++) {
    let a = 0, b = 0;
    for (const d of [clip.L, clip.R]) for (let n = i * hop + 1; n < (i + 1) * hop; n++) { a += d[n] * d[n]; const q = d[n] - d[n - 1]; b += q * q; }
    const la = Math.log(a / hop + 1e-7), lb = Math.log(b / hop + 1e-9);
    if (i > 0) flux[i] = Math.max(0, la - pa) + Math.max(0, lb - pb);
    pa = la; pb = lb; mean += flux[i] / frames;
  }
  for (let i = 1; i < frames - 1; i++)
    if (flux[i] > mean * 2.5 && flux[i] > 0.3 && flux[i] >= flux[i - 1] && flux[i] > flux[i + 1]) out.push({ position: i * hop / len, strength: flux[i] });
  return out;
};

K.snapBounds = (clip, n) => {
  const onsets = K.findOnsets(clip), b = K.evenBounds(n), reach = 0.45 / n;
  for (let i = 1; i < n; i++) {
    let score = 0;
    for (const o of onsets) {
      const d = Math.abs(o.position - i / n) / reach, s = o.strength * (1 - 0.5 * d);
      if (d < 1 && s > score) { score = s; b[i] = o.position; }
    }
  }
  return b;
};

// Trim leading silence, normalise and fade the edges
K.trimHit = (srcL, srcR, start, num, rate) => {
  let peak = 0;
  for (let i = start; i < start + num; i++) peak = Math.max(peak, Math.abs(srcL[i]), Math.abs(srcR[i]));
  if (peak < 1e-5) return null;
  let skip = 0;
  while (skip < num - 64 && Math.max(Math.abs(srcL[start + skip]), Math.abs(srcR[start + skip])) < peak * 0.01) skip++;
  skip = Math.max(0, skip - Math.floor(rate * 0.001));
  num -= skip;
  const fi = Math.min(num >> 2, Math.floor(rate * 0.0005)), fo = Math.min(num >> 2, Math.floor(rate * 0.008));
  const cut = s => {
    const d = new Float32Array(num);
    for (let i = 0; i < num; i++) d[i] = s[start + skip + i] * 0.8 / peak * Math.min(1, fi ? i / fi : 1, (num - i) / fo);
    return d;
  };
  return { L: cut(srcL), R: cut(srcR), rate, hat: false };
};

// ---- effects: drive, low pass, high pass, pump, output ----
// log(cosh(x)) from a table of values and slopes, joined by cubics. Off by less than 1e-10
const LC = new Float64Array(2 * (19 * 128 + 2)); for (let i = 0; i < LC.length / 2; i++) { const a = i / 128; LC[2 * i] = a + Math.log1p(Math.exp(-2 * a)) - 0.6931471805599453; LC[2 * i + 1] = Math.tanh(a) / 128; }
const logCosh = x => {
  const a = Math.abs(x); if (!(a < 19)) return a - 0.6931471805599453;
  const at = a * 128, k = Math.floor(at), i = 2 * k, f = at - k, p = LC[i], m = LC[i + 1], n = LC[i + 3], d = LC[i + 2] - p;
  return p + f * (m + f * (3 * d - 2 * m - n + f * (m + n - 2 * d)));
};

// Reverb: eight delays that feed each other (an FDN). One knob raises both the amount and the length
K.reverb = (rate, amount) => {
  const line = ms => ({ d: new Float32Array(Math.max(1, Math.round(ms * 0.001 * rate))), p: 0 }), tick = (l, x) => { const y = l.d[l.p]; l.d[l.p] = x; if (++l.p === l.d.length) l.p = 0; return y; };
  const pre = [line(12), line(12)], diff = [5, 12.7, 5.6, 11.9].map(line), lines = [29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1].map(line);
  const fb = new Float64Array(8), damp = new Float64Array(8), v = new Float64Array(8);
  const setAmount = a => lines.forEach((l, i) => { fb[i] = Math.pow(10, -3 * l.d.length / rate / (0.9 + 1.9 * a)); });
  setAmount(amount);
  const dc = 1 - Math.exp(-TAU * 6500 / rate), lc = 1 - Math.exp(-TAU * 180 / rate), low = [0, 0], x = [0, 0], out = [0, 0];
  const run = (l, r) => {
    x[0] = tick(pre[0], l); x[1] = tick(pre[1], r);
    for (let c = 0; c < 2; c++) {
      low[c] += (x[c] - low[c]) * lc; x[c] -= low[c];                       // keep the bass dry
      for (let k = 0; k < 2; k++) { const a = diff[c * 2 + k], d = a.d[a.p], w = x[c] + 0.6 * d; tick(a, w); x[c] = d - 0.6 * w; }
    }
    for (let i = 0; i < 8; i++) { v[i] = lines[i].d[lines[i].p]; damp[i] += (v[i] - damp[i]) * dc; }
    out[0] = v[0] - v[2] + v[4] - v[6]; out[1] = v[1] - v[3] + v[5] - v[7];
    for (let i = 0; i < 8; i++) v[i] = damp[i] * fb[i] * 0.35355339;
    for (let s = 1; s < 8; s *= 2) for (let i = 0; i < 8; i++) if (!(i & s)) { const a = v[i], b = v[i + s]; v[i] = a + b; v[i + s] = a - b; }
    for (let i = 0; i < 8; i++) tick(lines[i], v[i] + x[i & 1]);
    return out;
  };
  run.setAmount = setAmount;
  return run;
};
K.reverbDry = a => 1 - 0.35 * a;
K.reverbWet = a => 0.6 * Math.pow(a, 1.3);
// The tail on its own, for live pads
K.reverbTail = (rate, amount) => {
  const n = Math.floor(rate * (0.9 + 1.9 * amount)), g = K.reverbWet(amount), out = [0, 1, 2, 3].map(() => new Float32Array(n));
  const one = [[1, 0, 0, 1], [0, 1, 2, 3]];
  for (const [a, b, l, r] of one) { const f = K.reverb(rate, amount); for (let i = 0; i < n; i++) { const w = f(i ? 0 : a, i ? 0 : b); out[l][i] = w[0] * g; out[r][i] = w[1] * g; } }
  return out;                                  // left to left, left to right, right to left, right to right
};

// The chain keeps its state between calls, so it can also run live. `set` moves a knob without a step or a click
K.chain = (rate, p, live) => {
  const coef = s => 1 - Math.exp(-1 / (s * rate)), pumpCoef = coef(0.003), atk = coef(0.005), rel = coef(0.12), glide = coef(0.014);
  const svf = (hz, k) => { const g = Math.tan(Math.PI * Math.min(hz, 0.45 * rate) / rate), a1 = 1 / (1 + g * (g + k)); return { a1, a2: g * a1, a3: g * g * a1, k }; };
  let drive, driven, pre, post, bias, mix, rest, lp, hp, dry, wet, pump, vol, rv = null, rd = 1, rw = 0;
  const use = {
    drive: v => { drive = v; driven = v > 0; pre = Math.pow(63, v); post = 0.36 + 0.64 * Math.pow(1 - v, 3); bias = 0.25 * v; mix = Math.min(1, v * 12); rest = Math.tanh(bias); },
    low: v => { lp = svf(K.lowPassHz(v), K.lowPassDamping(v)); dry = K.lowPassDry(v); },
    high: v => { hp = svf(K.highPassHz(v), K.highPassDamping); wet = K.highPassWet(v); },
    pump: v => { pump = v; },
    output: v => { vol = Math.pow(10, v / 20); },
    reverb: v => { rd = K.reverbDry(v); rw = K.reverbWet(v); },
  };
  const knobs = Object.keys(use).map(key => { const v = p[key] || 0; use[key](v); return { key, to: v, mid: v, now: v }; });
  let moving = [];
  if (p.reverb > 0) rv = K.reverb(rate, p.reverb);
  const st = [0, 1].map(() => ({ x: bias, F: logCosh(bias), di: 0, dO: 0, l1: 0, l2: 0, h1: 0, h2: 0 }));
  let env = 0, gain = 1, compAt = 1, compGain = 1, compDrive = -1;
  return {
    set(q) {
      for (const k of knobs) { const v = q[k.key] || 0; if (v !== k.to) { k.to = v; if (!moving.includes(k)) moving.push(k); } }
      if (q.reverb > 0) rv ? rv.setAmount(q.reverb) : rv = K.reverb(rate, q.reverb);
    },
    run(L, R, n, beat0, beatsPerSample, running) {
      for (let i = 0; i < n; i++) {
        if (moving.length) {
          for (const k of moving) { k.mid += (k.to - k.mid) * glide; k.now += (k.mid - k.now) * glide; if (Math.abs(k.to - k.now) < 1e-5 && Math.abs(k.to - k.mid) < 1e-5) { k.now = k.mid = k.to; if (k.key === 'reverb' && !k.to) rv = null; } use[k.key](k.now); }
          if (moving.some(k => k.now === k.to)) moving = moving.filter(k => k.now !== k.to);
        }
        const lv = Math.max(Math.abs(L[i]), Math.abs(R[i]));
        env += (lv - env) * (lv > env ? atk : rel);
        let comp = 1;
        if (driven && env > 0.12) {            // a small change is followed along a straight line
          if (Math.abs(env - compAt) > 0.003 * compAt || compDrive !== drive) { compAt = env; compDrive = drive; compGain = Math.pow(env / 0.12, -0.5 * drive); }
          comp = compGain * (1 - 0.5 * drive * (env - compAt) / compAt);
        }
        let to = 1;
        if (running) { const beat = beat0 + i * beatsPerSample, s = Math.min(1, (beat - Math.floor(beat)) / 0.75); to = 1 - pump * (1 - s * s * (3 - 2 * s)); }
        gain += (to - gain) * pumpCoef;
        for (let c = 0; c < 2; c++) {
          const d = c ? R : L, q = st[c];
          let x = d[i];
          if (driven) {
            const u = x * comp * pre + bias, F = logCosh(u), dx = u - q.x;
            const y = (Math.abs(dx) > 1e-4 ? (F - q.F) / dx : Math.tanh(0.5 * (u + q.x))) - rest;
            q.x = u; q.F = F;
            q.dO = y - q.di + 0.997 * q.dO; q.di = y;
            x += (q.dO * post - x) * mix;
          }
          if (live || dry < 1) {
            const v3 = x - q.l2, v1 = lp.a1 * q.l1 + lp.a2 * v3, v2 = q.l2 + lp.a2 * q.l1 + lp.a3 * v3;
            q.l1 = 2 * v1 - q.l1; q.l2 = 2 * v2 - q.l2;
            x = v2 + (x - v2) * dry;
          }
          if (live || wet > 0) {
            const v3 = x - q.h2, v1 = hp.a1 * q.h1 + hp.a2 * v3, v2 = q.h2 + hp.a2 * q.h1 + hp.a3 * v3;
            q.h1 = 2 * v1 - q.h1; q.h2 = 2 * v2 - q.h2;
            x += (x - hp.k * v1 - v2 - x) * wet;
          }
          d[i] = x;
        }
        if (rv) { const w = rv(L[i], R[i]); L[i] = L[i] * rd + w[0] * rw; R[i] = R[i] * rd + w[1] * rw; }
        L[i] *= gain * vol; R[i] *= gain * vol;
      }
    },
  };
};
const chain = (L, R, p, rate, beatsPerSample) => K.chain(rate, p).run(L, R, L.length, 0, beatsPerSample, true);

// ---- layers. Two laps are rendered and the second is kept, so tails wrap round the loop ----
function hitsOf(steps, total, N) {
  const out = [];
  for (let lap = 0; lap < 2; lap++) for (let i = 0; i < total; i++) if (steps[i] >= 0) {
    let cells = 1; while (i + cells < total && steps[i + cells] === K.HELD) cells++;
    out.push({ at: lap * N + Math.round(i * N / total), i: lap * total + i, v: steps[i], cells });
  }
  return out;
}

K.renderSample = (clip, cfg, rate, N) => {
  const n2 = N * 2, L = new Float32Array(n2), R = new Float32Array(n2), p = cfg.fx, total = cfg.total;
  const gains = K.sliceGains(clip, cfg.bounds), len = clip.L.length;
  const inc = clip.rate / rate * Math.pow(2, (p.pitch + p.fine * 0.01) / 12);
  const up = 1 / (0.002 * rate), down = 1 / (0.005 * rate), fadeSrc = inc / down;
  const hits = hitsOf(cfg.steps, total, N).filter(h => h.v < gains.length);
  hits.forEach((h, k) => {
    const next = hits[k + 1], stop = next ? next.at : Infinity;
    const dist = next ? next.i - h.i : 2 * total - h.i + (hits[0].i % total);
    // a linked note lasts to its final step, reading on past the cut; GATE trims only that last step
    const tied = h.cells > 1, hold = tied ? Math.floor((h.cells - 1 + p.gate) * N / total) : p.gate >= 0.999 ? Infinity : Math.max(Math.floor(0.012 * rate), Math.floor(dist * N / total * p.gate));
    const start = cfg.bounds[h.v] * len, end = tied ? len - 2 : cfg.bounds[h.v + 1] * len, g = gains[h.v];
    const cross = tied ? Math.min(clip.rate * 0.01, (end - start) * 0.25) : 0;
    const read = (s, q) => {
      const a = Math.floor(q), t = q - a, a0 = a > 0 ? a - 1 : 0, a3 = Math.min(len - 1, a + 2), y = s[a], c1 = 0.5 * (s[a + 1] - s[a0]);
      return (((0.5 * (s[a3] - s[a0]) + 1.5 * (y - s[a + 1])) * t + s[a0] - 2.5 * y + 2 * s[a + 1] - 0.5 * s[a3]) * t + c1) * t + y;
    };
    let pos = start, env = 0;
    for (let i = h.at; i < n2; i++) {
      if (tied && pos >= end) pos += start + cross - end;
      env += i >= stop || i - h.at >= hold || (!tied && pos >= end - fadeSrc) ? -down : up;
      if (env > 1) env = 1;
      if (env <= 0) break;
      if (Math.floor(pos) >= len - 1) break;
      const amp = env * g, into = pos - (end - cross), f = tied && into > 0 ? into / cross : 0;
      for (let c = 0; c < 2; c++) {
        const s = c ? clip.R : clip.L;
        let y = read(s, pos);
        if (f) y += (read(s, start + into) - y) * f;
        (c ? R : L)[i] += y * amp;
      }
      pos += inc;
    }
  });
  if (!cfg.dry) chain(L, R, p, rate, cfg.beats / N);
  return { L: L.slice(N), R: R.slice(N) };
};

K.renderBass = (cfg, rate, N) => {
  const n2 = N * 2, L = new Float32Array(n2), p = cfg.fx, total = cfg.total, steps = cfg.steps, tune = tuneOf(p), up = 1 / (0.003 * rate), down = 1 / (0.012 * rate);
  const hits = hitsOf(steps, total, N), slides = h => cfg.sound === 3 && steps[(h.i + total - 1) % total] === K.HELD;
  const endless = hits.length > 0 && hits.every(slides);       // then nothing would ever start afresh, and the ends of the loop would not meet
  const notes = [];
  for (const h of hits) {
    // a linked note runs on when another follows it at once. Acid slides into that one; the other sounds start it afresh
    const on = h.cells > 1 && steps[(h.i + h.cells) % total] >= 0, end = h.at + (on ? Math.floor(h.cells * N / total) + 64 : Math.max(0, Math.floor((h.cells - 1 + p.gate) * N / total)));
    const last = notes.at(-1);
    if (last && slides(h) && last.end > h.at && !(endless && h.i % total === hits[0].i % total)) { last.turns.push([h.at, h.v]); last.end = end; continue; }
    if (last) last.end = Math.min(last.end, h.at);
    notes.push({ at: h.at, end, v: h.v, turns: [] });
  }
  for (const o of notes) {
    const v = K.bassVoice(cfg.sound, K.bassLowest + o.v, rate); let env = 0, k = 0;
    for (let i = o.at; i < n2; i++) {
      if (k < o.turns.length && i === o.turns[k][0]) v.slideTo(K.bassLowest + o.turns[k++][1]);
      env = Math.min(1, env + (i >= o.end ? -down : up));
      if (env <= 0) break;
      L[i] += v.tick(tune) * env;
    }
  }
  const R = L.slice();
  if (!cfg.dry) chain(L, R, p, rate, cfg.beats / N);
  return { L: L.slice(N), R: R.slice(N) };
};

K.renderDrums = (clips, cfg, rate, N) => {
  const n2 = N * 2, L = new Float32Array(n2), R = new Float32Array(n2), p = cfg.fx;
  const decay = p.gate >= 0.999 ? 1 : Math.exp(-1 / (0.012 * Math.pow(60, p.gate) * rate)), down = 1 / (0.005 * rate);
  const hits = clips.map((c, d) => c ? hitsOf(cfg.drums[d].steps, cfg.total, N) : []);
  clips.forEach((clip, d) => {
    if (!clip) return;
    const cuts = clip.hat ? [].concat(...hits.filter((_, k) => clips[k] && clips[k].hat)).map(h => h.at).sort((a, b) => a - b) : hits[d].map(h => h.at);
    const g = Math.pow(10, cfg.drums[d].level / 20), inc = clip.rate / rate * Math.pow(2, (p.pitch + p.fine * 0.01 + cfg.drums[d].tune) / 12), last = clip.L.length - 1;
    for (const h of hits[d]) {
      const held = h.cells > 1 ? h.at + Math.floor(h.cells * N / cfg.total) : 0, stop = Math.min(cuts.find(t => t > h.at) ?? Infinity, held || Infinity);
      let pos = 0, env = 1, dec = 1;
      for (let i = h.at; i < n2; i++) {
        const a = Math.floor(pos);
        if (a >= last || dec < 1e-5) break;
        if (i >= stop && (env -= down) <= 0) break;
        const f = pos - a, amp = env * dec * g;
        L[i] += (clip.L[a] + (clip.L[a + 1] - clip.L[a]) * f) * amp;
        R[i] += (clip.R[a] + (clip.R[a + 1] - clip.R[a]) * f) * amp;
        if (i >= held) dec *= decay;           // no decay while a linked hit is held
        pos += inc;
      }
    }
  });
  if (!cfg.dry) chain(L, R, p, rate, cfg.beats / N);
  return { L: L.slice(N), R: R.slice(N) };
};

// ---- pads: every slice or drum once, through the layer's effects (without PUMP, which follows the beat, or REVERB, which is added live) ----
K.padSample = (clip, bounds, fx, rate) => {
  const gains = K.sliceGains(clip, bounds), len = clip.L.length, inc = clip.rate / rate * Math.pow(2, (fx.pitch + fx.fine * 0.01) / 12);
  const up = 0.002 * rate, down = 0.005 * rate;
  return gains.map((g, s) => {
    const start = bounds[s] * len, n = Math.max(64, Math.floor((Math.min(len - 2, bounds[s + 1] * len) - start) / inc)), L = new Float32Array(n), R = new Float32Array(n);
    for (let i = 0; i < n; i++) {
      const q = start + i * inc, a = Math.floor(q), t = q - a, a0 = a > 0 ? a - 1 : 0, a3 = Math.min(len - 1, a + 2), amp = g * Math.min(1, (i + 1) / up, (n - i) / down);
      for (const [d, o] of [[clip.L, L], [clip.R, R]]) {
        const y = d[a], c1 = 0.5 * (d[a + 1] - d[a0]);
        o[i] = (((0.5 * (d[a3] - d[a0]) + 1.5 * (y - d[a + 1])) * t + d[a0] - 2.5 * y + 2 * d[a + 1] - 0.5 * d[a3]) * t + c1) * t * amp + y * amp;
      }
    }
    chain(L, R, { ...fx, pump: 0, reverb: 0 }, rate, 0);
    return { L, R };
  });
};
K.padDrums = (clips, drums, fx, rate) => clips.map((clip, k) => {
  if (!clip) return null;
  const inc = clip.rate / rate * Math.pow(2, (fx.pitch + fx.fine * 0.01 + drums[k].tune) / 12), last = clip.L.length - 1, n = Math.max(64, Math.floor(last / inc));
  const decay = fx.gate >= 0.999 ? 1 : Math.exp(-1 / (0.012 * Math.pow(60, fx.gate) * rate)), L = new Float32Array(n), R = new Float32Array(n);
  let amp = Math.pow(10, drums[k].level / 20);
  for (let i = 0; i < n; i++) {
    const q = i * inc, a = Math.min(last - 1, Math.floor(q)), f = q - a;
    L[i] = (clip.L[a] + (clip.L[a + 1] - clip.L[a]) * f) * amp; R[i] = (clip.R[a] + (clip.R[a + 1] - clip.R[a]) * f) * amp;
    amp *= decay;
  }
  chain(L, R, { ...fx, pump: 0, reverb: 0 }, rate, 0);
  return { L, R };
});

// ---- the XY page: effects on the whole mix, after the layers. The same sums as MasterFx.cpp ----
K.xyNames = ['Filter', 'Slicer', 'Loop', 'Reverb', 'Delay', 'Flanger', 'Crush']; K.motionPerBar = 96;
const [FILTER, SLICER, LOOP, REVERB, DELAY, FLANGER, CRUSH] = K.xyNames.keys();
const SLICES = [1, 1 / 2, 1 / 3, 1 / 4, 1 / 6, 1 / 8], LOOPS = [2, 1, 0.5, 0.25, 0.125], ECHOES = [0.25, 1 / 3, 0.5, 0.75, 1], PITCHES = [-12, -5, 0, 7, 12], RATIOS = PITCHES.map(v => Math.pow(2, v / 12));
const zone = (list, v) => clamp(Math.floor(v * list.length), 0, list.length - 1);
const lowHz = x => 18000 * Math.pow(80 / 18000, Math.max(0, (0.5 - x) * 2)), highHz = x => 20 * Math.pow(450, Math.max(0, (x - 0.5) * 2)), flangerHz = x => 0.06 * Math.pow(100, x), crushHz = x => 20000 * Math.pow(0.03, x), crushBits = y => 12 - 9.5 * y;
K.xyX = (type, x) => {
  const hz = f => f >= 1000 ? (f / 1000).toFixed(1) + ' kHz' : Math.round(f) + ' Hz';
  if (type === FILTER) return x < 0.46 ? 'LOW PASS ' + hz(lowHz(x)) : x > 0.54 ? 'HIGH PASS ' + hz(highHz(x)) : 'Off';
  if (type === SLICER) return ['1/4', '1/8', '1/8 T', '1/16', '1/16 T', '1/32'][zone(SLICES, x)];
  if (type === LOOP) return ['1/2', '1/4', '1/8', '1/16', '1/32'][zone(LOOPS, x)];
  if (type === REVERB) return (0.9 + 1.9 * (2.6 * x - 0.2)).toFixed(1) + ' s';
  if (type === DELAY) return ['1/16', '1/8 T', '1/8', '1/8 dot', '1/4'][zone(ECHOES, x)];
  return type === FLANGER ? flangerHz(x).toFixed(2) + ' Hz' : hz(crushHz(x));
};
K.xyY = (type, y) => { if (type === LOOP) { const st = PITCHES[zone(PITCHES, y)]; return (st > 0 ? '+' : '') + st + ' st'; } return type === CRUSH ? crushBits(y).toFixed(1) + ' bit' : Math.round(y * 100) + '%'; };
// One point of recorded motion in 32 bits: effect, x, y. 0 is no touch
K.packXy = (type, x, y) => type < 0 ? 0 : (type + 1) * 268435456 + Math.round(clamp(x, 0, 1) * 16383) * 16384 + Math.round(clamp(y, 0, 1) * 16383);
K.unpackXy = v => ({ type: Math.floor(v / 268435456) - 1, x: ((v >>> 14) & 16383) / 16383, y: (v & 16383) / 16383 });
// Where recorded motion is at a position counted in points, smoothed between points
K.motionReader = motion => {
  let at = -1, a = null, b = null; const c = { type: -1, x: 0.5, y: 0.5 };
  const read = pos => {
    const k = Math.floor(pos), n = motion.length;
    if (k !== at) { at = k; a = K.unpackXy(motion[((k % n) + n) % n]); b = K.unpackXy(motion[(((k + 1) % n) + n) % n]); }
    const f = a.type >= 0 && a.type === b.type ? pos - k : 0;
    c.type = a.type; c.x = a.x + (b.x - a.x) * f; c.y = a.y + (b.y - a.y) * f; return c;
  };
  read.any = (from, to) => { const n = motion.length; for (let k = Math.floor(from); k <= Math.floor(to) + 1; k++) if (motion[((k % n) + n) % n]) return true; return false; };
  return read;
};
K.master = sr => {
  const size = Math.ceil(6.1 * sr), room = Math.ceil(3.1 * sr), pair = n => [new Float32Array(n), new Float32Array(n)], ring = pair(size), grab = pair(size), echo = pair(room), comb = pair(Math.ceil(0.02 * sr) + 4), len = comb[0].length;
  const gateStep = 1 / (0.006 * sr), follow = 1 - Math.exp(-1 / (0.014 * sr)), sliceCoef = 1 - Math.exp(-1 / (0.0012 * sr)), joinCoef = Math.exp(-1 / (0.0015 * sr)), echoLow = 1 - Math.exp(-TAU * 4500 / sr), echoHigh = 1 - Math.exp(-TAU * 120 / sr), asleep = Math.floor(3.2 * sr);
  const svf = [0, 1, 2, 3].map(() => ({ a: 0, b: 0, a1: 0, a2: 0, a3: 0 })), out = [0, 0], wet = [0, 0], inp = [0, 0], join = [0, 0], last = [0, 0], crushed = [0, 0], tap = [0, 0], damp = [0, 0], cut = [0, 0];
  let now = -1, gate = 0, x = 0.5, y = 0.5, rawX = 0.5, rawY = 0.5, lpX = -1, lpY = -1, damping = 1, slice = 1, ringPos = 0, grabbed = 0, since = 0, loopLength = 0, loopRatio = 1, loopPos = 0, lfo = 0, combPos = 0, crushPhase = 1, speedX = -1, speed = 0;
  let reverb = null, reverbX = -1, reverbQuiet = asleep, echoQuiet = asleep, echoPos = 0, echoTime = 0, echoOld = 0, echoZone = 0, echoFade = 1, echoBack = 0;
  const filter = (f, v, high) => { const v3 = v - f.b, v1 = f.a1 * f.a + f.a2 * v3, v2 = f.b + f.a2 * f.a + f.a3 * v3; f.a = 2 * v1 - f.a; f.b = 2 * v2 - f.b; return high ? v - damping * v1 - v2 : v2; };
  const begin = (c, beat, spb) => {
    now = c.type; x = c.x; y = c.y; lpX = speedX = -1;
    if (now === LOOP) {                        // reach back to the start of the beat division, so the repeat stays in time
      const z = LOOPS[zone(LOOPS, x)], from = Math.floor(beat / z + 1e-6) * z;
      grabbed = clamp(Math.round((beat - from) * spb), 0, size);
      for (let ch = 0; ch < 2; ch++) for (let i = 0; i < grabbed; i++) grab[ch][i] = ring[ch][(ringPos - grabbed + i + size) % size];
      since = grabbed; loopLength = 0; join[0] = join[1] = 0;
    }
    if (now === SLICER) slice = 1;
    if (now === FLANGER) { comb[0].fill(0); comb[1].fill(0); lfo = 0; }
    if (now === FILTER) for (const f of svf) f.a = f.b = 0;
    if (now === CRUSH) crushPhase = 1;
  };
  const run = (l, r, c, beat, spb) => {
    inp[0] = l; inp[1] = r;
    if (c.type >= 0 && c.type !== now && gate <= 0) begin(c, beat, spb);
    const on = c.type >= 0 && c.type === now;
    if (on) { x += (c.x - x) * follow; y += (c.y - y) * follow; rawX = c.x; rawY = c.y; }
    gate = clamp(gate + (on ? gateStep : -gateStep), 0, 1);
    ring[0][ringPos] = l; ring[1][ringPos] = r; if (++ringPos === size) ringPos = 0;
    out[0] = l; out[1] = r;
    if (gate > 0) {
      wet[0] = l; wet[1] = r;
      if (now === FILTER) {
        if (Math.abs(x - lpX) > 1e-6 || Math.abs(y - lpY) > 1e-6) {
          lpX = x; lpY = y; damping = 1.3 * Math.pow(0.07, y);
          const set = (f, hz) => { const g = Math.tan(Math.PI * Math.min(hz, 0.45 * sr) / sr); f.a1 = 1 / (1 + g * (g + damping)); f.a2 = g * f.a1; f.a3 = g * f.a2; };
          for (let ch = 0; ch < 2; ch++) { set(svf[ch], lowHz(x)); set(svf[2 + ch], highHz(x)); }
        }
        const low = clamp((0.5 - x) * 24, 0, 1), high = clamp((x - 0.5) * 24, 0, 1), level = 1 - 0.45 * y;
        for (let ch = 0; ch < 2; ch++) { const v = inp[ch], a = filter(svf[ch], v, false), b = filter(svf[2 + ch], v, true); wet[ch] += (a * level - v) * low + (b * level - v) * high; }
      } else if (now === SLICER) {
        const p = beat / SLICES[zone(SLICES, rawX)] + 1e-7;
        slice += ((p - Math.floor(p) < 0.92 - 0.77 * y ? 1 : 0) - slice) * sliceCoef; wet[0] *= slice; wet[1] *= slice;
      } else if (now === LOOP) {
        if (grabbed < Math.min(size, Math.round(2 * spb))) { grab[0][grabbed] = l; grab[1][grabbed] = r; grabbed++; }
        const length = clamp(Math.round(LOOPS[zone(LOOPS, rawX)] * spb), 8, size), ratio = RATIOS[zone(PITCHES, rawY)];
        let jump = length !== loopLength || ratio !== loopRatio; loopLength = length; loopRatio = ratio;
        if (since >= length) {
          const q = since % length, pos = (q * ratio) % length, a = Math.floor(pos), b = a + 1 < length ? a + 1 : 0;
          jump = jump || q === 0 || pos < loopPos; loopPos = pos;
          for (let ch = 0; ch < 2; ch++) wet[ch] = grab[ch][a] + (grab[ch][b] - grab[ch][a]) * (pos - a);
        }
        since++;
        for (let ch = 0; ch < 2; ch++) { if (jump) join[ch] = last[ch] - wet[ch]; wet[ch] += join[ch]; join[ch] *= joinCoef; last[ch] = wet[ch]; }    // smooth the seam
      } else if (now === FLANGER) {
        if (Math.abs(x - speedX) > 1e-7) { speedX = x; speed = flangerHz(x) / sr; }
        lfo += speed; lfo -= Math.floor(lfo);
        const depth = 0.45 + 0.55 * y, back = 0.15 + 0.7 * y;
        for (let ch = 0; ch < 2; ch++) {
          let at = combPos - (0.0006 + 0.0054 * (0.5 - 0.5 * Math.cos(TAU * (lfo + 0.25 * ch)))) * sr; if (at < 0) at += len;
          const a = Math.floor(at), b = a + 1 < len ? a + 1 : 0, v = comb[ch][a] + (comb[ch][b] - comb[ch][a]) * (at - a);
          comb[ch][combPos] = Math.tanh(inp[ch] + back * v); wet[ch] = 0.8 * (inp[ch] + depth * v);
        }
        if (++combPos === len) combPos = 0;
      } else if (now === CRUSH) {
        if (Math.abs(x - speedX) > 1e-7) { speedX = x; speed = crushHz(x) / sr; }
        crushPhase += speed;
        if (crushPhase >= 1) { crushPhase -= Math.floor(crushPhase); const step = Math.pow(2, 1 - crushBits(y)); for (let ch = 0; ch < 2; ch++) crushed[ch] = step * Math.floor(inp[ch] / step + 0.5); }
        wet[0] = crushed[0]; wet[1] = crushed[1];
      }
      out[0] += (wet[0] - l) * gate; out[1] += (wet[1] - r) * gate;
    } else if (!on) now = -1;
    // tails ring on after the finger is gone
    const toReverb = now === REVERB ? gate * y : 0, toEcho = now === DELAY ? gate * Math.min(1, 1.4 * y) : 0;
    if (toReverb > 0 || reverbQuiet < asleep) {
      if (!reverb) reverb = K.reverb(sr, 0);
      if (now === REVERB && gate > 0 && Math.abs(x - reverbX) > 0.002) { reverbX = x; reverb.setAmount(2.6 * x - 0.2); }
      const w = reverb(l * toReverb, r * toReverb), dry = 1 - 0.4 * toReverb;
      reverbQuiet = toReverb > 0 || Math.abs(w[0]) + Math.abs(w[1]) > 1e-5 ? 0 : reverbQuiet + 1;
      out[0] = out[0] * dry + 0.9 * w[0]; out[1] = out[1] * dry + 0.9 * w[1];
    }
    if (toEcho > 0 || echoQuiet < asleep) {
      if (now === DELAY && gate > 0) { echoBack = 0.2 + 0.52 * y; echoZone = zone(ECHOES, rawX); }
      const want = clamp(Math.round(ECHOES[echoZone] * spb), 1, room - 1);
      if (echoFade >= 1 && want !== echoTime) { echoOld = echoTime; echoTime = want; echoFade = echoQuiet >= asleep || !echoOld ? 1 : 0; }
      echoFade = Math.min(1, echoFade + 1 / (0.025 * sr));
      for (let ch = 0; ch < 2; ch++) {
        const v = echo[ch][(echoPos - echoTime + room) % room];
        tap[ch] = echoFade < 1 ? echo[ch][(echoPos - echoOld + room) % room] * (1 - echoFade) + v * echoFade : v;
        damp[ch] += (tap[ch] - damp[ch]) * echoLow; cut[ch] += (damp[ch] - cut[ch]) * echoHigh;
      }
      echo[0][echoPos] = 0.5 * (l + r) * toEcho + (damp[1] - cut[1]) * echoBack;    // from side to side
      echo[1][echoPos] = (damp[0] - cut[0]) * echoBack;
      if (++echoPos === room) echoPos = 0;
      echoQuiet = toEcho > 0 || Math.abs(tap[0]) + Math.abs(tap[1]) > 1e-5 ? 0 : echoQuiet + 1;
      out[0] += 0.9 * tap[0]; out[1] += 0.9 * tap[1];
    }
    return out;
  };
  run.resting = () => gate <= 0 && now < 0 && reverbQuiet >= asleep && echoQuiet >= asleep;
  run.listen = (L, R) => { for (let i = 0; i < L.length; i++) { ring[0][ringPos] = L[i]; ring[1][ringPos] = R[i]; if (++ringPos === size) ringPos = 0; } };      // at rest it only remembers the sound, for Loop
  return run;
};

// ---- the mixer: one fader and one mute per layer, and their recorded moves. The same sums as Engine::mixLayer ----
// One recorded point: the low 16 bits hold the fader (0 is none), the bits above the mute (0 none, 1 on, 2 muted)
K.faderLow = -36; K.faderHigh = 12; K.FADER = 1; K.MUTE = 2;
K.faderGain = db => db <= K.faderLow + 0.05 ? 0 : Math.pow(10, db / 20);
K.withFader = (v, db) => (v & ~0xffff) + 1 + Math.round(clamp((db - K.faderLow) / (K.faderHigh - K.faderLow), 0, 1) * 16383);
K.withMute = (v, m) => (v & 0xffff) + (m ? 131072 : 65536);
K.hasFader = v => (v & 0xffff) > 0; K.hasMute = v => v >= 65536; K.muteOf = v => v >= 131072;
K.faderOf = v => K.faderLow + (K.faderHigh - K.faderLow) * ((v & 0xffff) - 1) / 16383;
K.mixLane = rate => {
  const coef = 1 - Math.exp(-1 / (0.004 * rate)), s = { track: null, hasFader: false, hasMute: false, db: 0, mute: false, baseDb: 0, baseMute: false, mixing: false, held: 0, latched: 0, stale: true };
  let g = -1, last = -1, from = 1, to = 1, muted = false, still = NaN, stillGain = 1;
  s.next = pos => {                            // pos counts points; below 0 the loop is standing still
    let target;
    if (pos < 0) s.latched = 0;
    if (pos < 0 || !s.track || !(s.hasFader || s.hasMute || s.mixing)) { if (s.db !== still) { still = s.db; stillGain = K.faderGain(still); } target = stillGain; }
    else {
      const k = Math.floor(pos), n = s.track.length;
      if (k !== last || s.stale) {
        const i = k % n;
        if (k !== last && i === 0) s.latched = s.held;          // back at the start: the recording takes over again
        last = k; s.stale = false;
        if (s.mixing && s.latched) { if (s.latched & 1) { s.track[i] = K.withFader(s.track[i], s.db); s.hasFader = true; } if (s.latched & 2) { s.track[i] = K.withMute(s.track[i], s.mute); s.hasMute = true; } }
        const a = s.track[i], b = s.track[(i + 1) % n], own = s.latched & 1;
        from = K.faderGain(own ? s.db : K.hasFader(a) ? K.faderOf(a) : s.baseDb);
        to = !own && K.hasFader(a) && K.hasFader(b) ? K.faderGain(K.faderOf(b)) : from;
        muted = s.latched & 2 ? s.mute : K.hasMute(a) ? K.muteOf(a) : s.baseMute;
      }
      target = (s.hasMute || s.mixing) && muted ? 0 : from + (to - from) * (pos - k);
    }
    if (g < 0) g = target;
    return g += (target - g) * coef;
  };
  return s;
};

K.limit = x => { const a = Math.abs(x); return a <= 0.85 ? x : Math.sign(x) * (0.85 + 0.149 * Math.tanh((a - 0.85) / 0.149)); };
// Layers may have different lengths: each repeats until the longest common loop is full
// xy: { motion, held }, one entry of each for the left and the right effect, with the length of the loop in bars. Two laps again, so the tails wrap round
K.mix = (layers, N, xy, bars, rate, mix) => {
  const lanes = layers.map(y => { if (!y.level) return null; const s = K.mixLane(rate), t = mix && mix[y.layer]; Object.assign(s, y.level, { baseDb: y.level.db, baseMute: y.level.mute }); if (t) Object.assign(s, { track: t.slice(), hasFader: t.some(K.hasFader), hasMute: t.some(K.hasMute) }); return s; });
  const L = new Float32Array(N), R = new Float32Array(N), fx = xy ? xy.motion.map((m, k) => ({ run: K.master(rate), read: K.motionReader(m), held: xy.held[k] })) : [];
  let peak = 0;
  for (let i = xy || mix ? -N : 0; i < N; i++) {
    let l = 0, r = 0;
    for (let j = 0; j < layers.length; j++) { const y = layers[j], k = (i + N) % y.L.length, v = lanes[j] ? lanes[j].next((i + N) / N * bars * K.motionPerBar + 1e-7) : 1; l += y.L[k] * v; r += y.R[k] * v; }
    if (xy) { const at = (i + N) / N * bars; for (const f of fx) { const w = f.run(l, r, f.held || f.read(at * K.motionPerBar + 1e-7), at * 4, N / bars / 4); l = w[0]; r = w[1]; } }
    if (i < 0) continue;
    peak = Math.max(peak, Math.abs(l), Math.abs(r));
    L[i] = K.limit(l); R[i] = K.limit(r);
  }
  return { L, R, peak };
};

// ---- WAV: 16 or 24 bit integer, or 32 bit float ----
K.wav = (a, bits, rate, repeats) => {
  const n = a.L.length, bytes = bits / 8, size = n * 2 * bytes * repeats, buf = new ArrayBuffer(44 + size), v = new DataView(buf);
  const str = (o, s) => [...s].forEach((c, i) => v.setUint8(o + i, c.charCodeAt(0)));
  str(0, 'RIFF'); v.setUint32(4, 36 + size, true); str(8, 'WAVEfmt '); v.setUint32(16, 16, true);
  v.setUint16(20, bits === 32 ? 3 : 1, true); v.setUint16(22, 2, true); v.setUint32(24, rate, true);
  v.setUint32(28, rate * 2 * bytes, true); v.setUint16(32, 2 * bytes, true); v.setUint16(34, bits, true);
  str(36, 'data'); v.setUint32(40, size, true);
  let o = 44;
  for (let i = 0; i < n; i++) for (const d of [a.L, a.R]) {
    if (bits === 32) v.setFloat32(o, d[i], true);
    else if (bits === 16) v.setInt16(o, clamp(Math.floor(d[i] * 32768 + Math.random() - Math.random() + 0.5), -32768, 32767), true);
    else { const q = clamp(Math.floor(d[i] * 8388608 + 0.5), -8388608, 8388607); v.setUint8(o, q & 255); v.setUint8(o + 1, (q >> 8) & 255); v.setUint8(o + 2, (q >> 16) & 255); }
    o += bytes;
  }
  const u = new Uint8Array(buf), lap = size / repeats;
  for (let k = 1; k < repeats; k++) u.copyWithin(44 + k * lap, 44, 44 + lap);
  return buf;
};

// ---- MP3 at a constant bitrate (lamejs) ----
K.mp3 = (a, kbps, rate, repeats) => {
  const n = a.L.length, enc = new lamejs.Mp3Encoder(2, rate, kbps), out = [], int16 = d => Int16Array.from(d, v => clamp(Math.round(v * 32767), -32768, 32767));
  const L = int16(a.L), R = int16(a.R), all = n * repeats, size = 1152;
  const bl = new Int16Array(size), br = new Int16Array(size);
  for (let p = 0; p < all; p += size) {
    const m = Math.min(size, all - p);
    for (let i = 0; i < m; i++) { const k = (p + i) % n; bl[i] = L[k]; br[i] = R[k]; }
    const b = enc.encodeBuffer(bl.subarray(0, m), br.subarray(0, m));
    if (b.length) out.push(new Uint8Array(b));
  }
  const b = enc.flush(); if (b.length) out.push(new Uint8Array(b));
  const buf = new Uint8Array(out.reduce((t, x) => t + x.length, 0)); let o = 0;
  for (const x of out) { buf.set(x, o); o += x.length; }
  return buf.buffer;
};

// ---- worker side ----
if (typeof importScripts === 'function') {
  const clips = [null, null], clipIds = [0, 0];                // Sample and Sample2
  // built-in sounds are made here once, and the page gets a copy to draw and audition
  const sounds = {}, builtIn = t => { if (!sounds[t]) { sounds[t] = K.synthDrum(t); const { L, R } = sounds[t]; postMessage({ type: 'sound', builtIn: t, L, R }); } return sounds[t]; };
  const drums = Array(K.numDrums).fill(null), drumIds = Array(K.numDrums).fill(0), cache = {};
  let made = 0;
  const layer = (name, key, make) => { if (!cache[name] || cache[name].key !== key) cache[name] = { key, out: make(), no: ++made }; return cache[name].out; };
  onmessage = ({ data: m }) => {
    if (m.type === 'clip') { clips[m.index] = m.clip; clipIds[m.index]++; return; }
    if (m.type === 'drum') { drums[m.index] = m.clip || (m.builtIn < 0 ? null : builtIn(m.builtIn)); drumIds[m.index]++; return; }
    if (m.type === 'pads') {
      const clip = clips[m.layer === K.SAMPLE2 ? 1 : 0], pads = m.layer === K.DRUM ? K.padDrums(drums, m.drums, m.fx, m.rate) : clip ? K.padSample(clip, m.bounds, m.fx, m.rate) : [];
      const tail = m.fx.reverb > 0 ? K.reverbTail(m.rate, m.fx.reverb) : null;
      postMessage({ type: 'pads', id: m.id, pads, tail }, [...pads.flatMap(p => p ? [p.L.buffer, p.R.buffer] : []), ...(tail ? tail.map(t => t.buffer) : [])]);
      return;
    }
    const { cfg, rate } = m, bar = Math.max(1, Math.round(240 / cfg.bpm * rate)), out = [];
    const part = (name, id, c, make) => { const full = { ...c, fx: { ...c.fx, output: 0 }, total: c.bars * c.per, beats: c.bars * 4, dry: !!m.live }, tag = m.type === 'export' ? 'x' : ''; const o = layer(tag + name, JSON.stringify([rate, bar, id, full]), () => make(full, c.bars * bar)); out.push({ L: o.L, R: o.R, layer: name, level: cfg.levels[name] }); };
    const live = cfg.layers.map((c, l) => c && (l === K.DRUM || l === K.BASS || clips[l ? 1 : 0]) ? c : null);
    live.forEach((c, l) => {
      const k = l === K.SAMPLE2 ? 1 : 0;
      if (c) part(l, l === K.DRUM ? drumIds : l === K.BASS ? 0 : clipIds[k], c, l === K.DRUM ? (c, N) => K.renderDrums(drums, c, rate, N) : l === K.BASS ? (c, N) => K.renderBass(c, rate, N) : (c, N) => K.renderSample(clips[k], c, rate, N));
    });
    if (m.live) {                              // layers go out without effects, and only when they changed
      const parts = live.flatMap((c, l) => { if (!c) return []; const { out: o, no } = cache[l]; return [m.have.includes(no) ? { layer: l, no } : { layer: l, no, L: o.L.slice(), R: o.R.slice() }]; });
      postMessage({ type: 'loop', id: m.id, bar, parts }, parts.flatMap(p => p.L ? [p.L.buffer, p.R.buffer] : []));
      return;
    }
    const a = K.mix(out, cfg.bars * bar, cfg.xy, cfg.bars, rate, cfg.mix);
    if (m.type === 'export') {
      for (let l = 0; l < K.numLayers; l++) delete cache['x' + l];
      let file = null;
      try {
        if (m.mp3 && typeof lamejs === 'undefined') importScripts('lame.min.js');
        file = m.mp3 ? K.mp3(a, m.kbps, rate, m.repeats) : K.wav(a, m.bits, rate, m.repeats);
      } catch (e) { file = null; }
      postMessage({ type: 'export', id: m.id, file, peak: a.peak }, file ? [file] : []);
    } else postMessage({ type: 'loop', id: m.id, bar, parts: [{ layer: 0, no: ++made, L: a.L, R: a.R }] }, [a.L.buffer, a.R.buffer]);
  };
}
// ---- live effects: the audio thread loads this same file ----
const sounds = x => { for (const d of x) for (let i = 0; i < d.length; i++) if (d[i] !== 0) return true; return false; };
if (typeof registerProcessor === 'function') registerProcessor('kizami-fx', class extends AudioWorkletProcessor {
  constructor(o) {
    super();
    this.layers = o.processorOptions.fx.map(p => ({ fx: K.chain(sampleRate, { ...p, output: 0 }, true), lane: Object.assign(K.mixLane(sampleRate), { db: p.output, baseDb: p.output }), L: new Float32Array(128), R: new Float32Array(128), quiet: Infinity }));
    this.clock = null; this.next = null;
    this.masters = [0, 1].map(() => ({ run: K.master(sampleRate), xy: { type: -1, x: 0.5, y: 0.5 }, read: null })); this.beat = 0; this.bar = 2;
    this.bass = []; this.tune = 1;                // bass notes played by hand
    const heard = p => { this.tune = tuneOf(p[K.BASS]); };
    heard(o.processorOptions.fx);
    this.port.onmessage = ({ data: m }) => {
      if (m.fx) { m.fx.forEach((p, i) => this.layers[i].fx.set({ ...p, output: 0 })); heard(m.fx); }
      if (m.xy) m.xy.forEach((p, k) => { this.masters[k].xy = p; });
      if (m.tempo) this.bar = m.tempo;
      if ('motion' in m) this.masters.forEach((f, k) => { f.read = m.motion && K.motionReader(m.motion[k]); });
      if (m.mix) m.mix.forEach((q, i) => { const s = this.layers[i].lane, was = s.mixing, { touch, ...rest } = q; Object.assign(s, rest); s.latched = was && !s.mixing ? s.held : s.latched | touch | s.held; s.stale = true; });
      if ('meters' in m) this.meters = m.meters;
      if (m.off || m.note) for (const v of this.bass) v.left = 0;
      if (m.note) this.bass.push({ voice: K.bassVoice(m.note.sound, K.bassLowest + m.note.pitch, sampleRate), left: m.note.time < 0 ? Infinity : Math.round(m.note.time * sampleRate), env: 0 }); if ('clock' in m) { if (!m.clock) this.clock = null; this.next = m.clock; }
    };
  }
  process(inputs, [out]) {
    const now = currentFrame / sampleRate, l = out[0], r = out[1] || out[0];
    if (this.next && now >= this.next.at) { this.clock = this.next; this.next = null; }
    const c = this.clock;
    this.layers.forEach((y, k) => {
      const x = inputs[k], played = k === K.BASS && this.bass.length > 0;
      if (x && x.length && (played || sounds(x))) { y.quiet = 0; y.L.set(x[0]); y.R.set(x[1] || x[0]); }
      else if (played) { y.quiet = 0; y.L.fill(0); y.R.fill(0); }
      else { if ((y.quiet += 128) > 6 * sampleRate && !y.lane.mixing) return; y.L.fill(0); y.R.fill(0); }      // rest once the tail is over
      if (played) {
        const up = 1 / (0.003 * sampleRate), down = 1 / (0.012 * sampleRate);
        for (const v of this.bass) for (let i = 0; i < 128; i++) { v.env = Math.min(1, v.env + (v.left-- > 0 ? up : -down)); if (v.env <= 0) { v.over = true; break; } const s = v.voice.tick(this.tune) * v.env; y.L[i] += s; y.R[i] += s; }
        this.bass = this.bass.filter(v => !v.over);
      }
      y.fx.run(y.L, y.R, 128, c ? (now - c.t0) / c.bar * 4 : 0, c ? 4 / c.bar / sampleRate : 0, !!c);
      const step = c ? K.motionPerBar / c.bar / sampleRate : 0, start = c ? (now - c.t0) / c.bar * K.motionPerBar + 1e-7 : -1;
      for (let i = 0; i < l.length; i++) { const v = y.lane.next(c ? start + i * step : -1), a = y.L[i] * v, b = y.R[i] * v; l[i] += a; if (r !== l) r[i] += b; y.peak = Math.max(y.peak || 0, a, -a, b, -b); }
    });
    if (this.meters && (this.tick = (this.tick || 0) + 1) % 12 === 0) { const top = this.layers.map(y => y.peak || 0); if (top.some(v => v > 1e-5)) this.port.postMessage(top); for (const y of this.layers) y.peak = 0; }
    const pads = inputs[K.numLayers];            // pads arrive here with their own effects already on
    if (pads && pads.length) for (let i = 0; i < l.length; i++) { l[i] += pads[0][i]; if (r !== l) r[i] += (pads[1] || pads[0])[i]; }
    const bar = c ? c.bar : this.bar, beats = 4 / bar / sampleRate, start = c ? (now - c.t0) / bar * 4 : this.beat;
    for (const f of this.masters) {              // the left effect, then the right one
      const held = f.xy.type >= 0 || !c || !f.read || (f.run.resting() && !f.read.any(start / 4 * K.motionPerBar + 1e-7, (start + l.length * beats) / 4 * K.motionPerBar + 1e-7));
      if (held && f.xy.type < 0 && f.run.resting()) { f.run.listen(l, r); continue; }
      for (let i = 0; i < l.length; i++) {
        const beat = start + i * beats, w = f.run(l[i], r[i], held ? f.xy : f.read(beat / 4 * K.motionPerBar + 1e-7), beat, 1 / beats);
        if (r === l) l[i] = 0.5 * (w[0] + w[1]); else { l[i] = w[0]; r[i] = w[1]; }
      }
    }
    for (let i = 0; i < l.length; i++) { l[i] = K.limit(l[i]); if (r !== l) r[i] = K.limit(r[i]); }
    this.beat = c ? 0 : this.beat + l.length * beats;
    return true;
  }
});
if (typeof module !== 'undefined') module.exports = K;
