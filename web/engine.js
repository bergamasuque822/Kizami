// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
// Kizami sound engine for the browser. Same maths as the desktop version.
// It renders one seamless loop offline; playback and WAV export use the same samples.
'use strict';
const K = {};
K.HELD = -2;                        // a step joined to the one before it (-1 is a rest)
K.maxSlices = 32; K.numDrums = 10; K.maxSteps = 256;
K.drumNames = ['Kick', 'Snare', 'Clap', 'Closed hat', 'Open hat', 'Tom', 'Rim', 'Shaker', 'Crash', 'Ride', 'Splash', 'China'];   // the first ten are the starting rows
K.drumLevels = [0, -4, -5, -13, -13, -6, -9, -15, -10, -13, -11, -11];
K.SAMPLE = 0; K.DRUM = 1; K.BASS = 2; K.SAMPLE2 = 3; K.numLayers = 4;   // the order of the inputs on the audio thread
K.bassNames = ['Sub', 'Saw', 'Pluck', 'Acid']; K.bassNotes = 36; K.bassLowest = 24;   // three octaves up from C0
const clamp = (v, a, b) => v < a ? a : v > b ? b : v;
const TAU = Math.PI * 2;

K.lowPassHz = v => 90 * Math.pow(200, v);
K.highPassHz = v => 20 * Math.pow(300, v);
K.lowPassDamping = v => 0.55 + 0.86 * v * v;
K.highPassDamping = 0.9;
K.lowPassDry = v => clamp((v - 0.95) * 20, 0, 1);
K.highPassWet = v => clamp(v * 20, 0, 1);

// ---- built-in drums, computed rather than recorded ----
K.synthDrum = type => {
  const rate = 48000, n = Math.floor([0.6, 0.35, 0.4, 0.12, 0.55, 0.5, 0.08, 0.16, 2.2, 1.6, 0.8, 1.3][type] * rate);
  const x = new Float64Array(n);
  let lo = 1234 + type, hi = 0;                // a 48-bit generator in two halves, the same sequence as the desktop version
  const rnd = () => {
    const a = lo * 15525485 + 11, b = hi * 15525485 + lo * 1502 + Math.floor(a / 16777216);
    lo = a % 16777216; hi = b % 16777216;
    return (hi * 256 + Math.floor(lo / 65536)) / 4294967296;
  };
  const noise = () => rnd() * 2 - 1;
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
    } else if (type === 3 || type === 4) {
      let s = 0;
      for (const f of [317, 465, 554, 812, 1108, 1504]) s += (t * f * 1.35) % 1 < 0.5 ? 1 : -1;
      v = hp(s / 6 + 0.5 * noise(), 7500) * e(type === 3 ? 0.022 : 0.16);
    } else if (type === 5) {
      phase += (98 + 75 * e(0.045)) / rate;
      v = Math.sin(TAU * phase) * e(0.14) + 0.08 * noise() * e(0.006);
    } else if (type === 6) {
      v = (Math.sin(TAU * 1720 * t) + 0.7 * Math.sin(TAU * 820 * t)) * e(0.009) + 0.3 * noise() * e(0.002);
    } else if (type >= 8) {                    // cymbals: clashing metallic partials and noise
      let metal = 0; const base = [411, 523, 612, 283][type - 8], on = Math.min(1, t / 0.0015);
      for (const q of [1, 1.483, 1.932, 2.546, 2.63, 3.137, 3.897, 4.21, 5.13, 6.37]) metal += (t * base * q) % 1 < 0.5 ? 0.1 : -0.1;
      if (type === 8) v = hp(1.6 * metal + 0.7 * noise(), 2800) * (0.55 * e(0.09) + 0.45 * e(0.55)) * on;
      else if (type === 9) {
        let bell = 0; for (const f of [2110, 3140, 4370, 5230, 6790]) bell += 0.2 * Math.sin(TAU * f * t);
        v = 0.4 * bell * e(0.3) + hp(metal + 0.35 * noise(), 5200) * (0.5 * e(0.015) + 0.3 * e(0.42));
      } else if (type === 10) v = hp(1.5 * metal + 0.65 * noise(), 4200) * e(0.15) * on;
      else v = Math.tanh(2.2 * hp(2.4 * metal + 0.5 * noise(), 1700)) * (0.6 * e(0.05) + 0.4 * e(0.3)) * on;
    } else {
      v = hp(noise(), 5500) * Math.min(1, t / 0.018) * Math.exp(-Math.max(0, t - 0.018) / 0.035);
    }
    x[i] = v * Math.min(1, (n - i) / ((type >= 8 ? 0.2 : 0.005) * rate));
  }
  let peak = 1e-9;
  for (const v of x) peak = Math.max(peak, Math.abs(v));
  const L = Float32Array.from(x, v => v * 0.8 / peak);
  return { L, R: L, rate, hat: type === 3 || type === 4 };
};

// ---- built-in bass sounds, computed while they play ----
K.midiHz = m => 440 * Math.pow(2, (m - 69) / 12);
K.bassVoice = (sound, midi, sr) => {
  let freq = K.midiHz(midi), target = freq, t = 0, p1 = 0, p2 = sound === 1 ? 0.37 : 0, p3 = 0;
  const glide = 1 - Math.exp(-1 / (0.03 * sr)), s1 = [0, 0], s2 = [0, 0];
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
        v = 0.47 * low(x, 260 + 3 * f + 1700 * Math.exp(-t / 0.16), 1, s1) + 0.17 * Math.sin(TAU * p3);
      } else if (sound === 2) { const s = Math.sin(TAU * p1); v = 0.6 * Math.sin(TAU * p1 + (2.4 * Math.exp(-t / 0.07) + 0.35) * s) * (0.85 * Math.exp(-t / 0.45) + 0.15 * Math.exp(-t / 0.06)); p1 += d; }
      else { const hz = 180 + 2 * f + 2600 * Math.exp(-t / 0.13); v = 0.34 * Math.tanh(1.6 * low(low(edge(p1, d), hz, 0.24, s1), hz * 1.6, 1.2, s2)); p1 += d; }
      if (p1 >= 1) p1 -= 1;
      t += 1 / sr;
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
const logCosh = x => { const a = Math.abs(x); return a + Math.log1p(Math.exp(-2 * a)) - 0.6931471805599453; };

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
  let env = 0, gain = 1;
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
        const comp = driven && env > 0.12 ? Math.pow(env / 0.12, -0.5 * drive) : 1;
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

K.limit = x => { const a = Math.abs(x); return a <= 0.85 ? x : Math.sign(x) * (0.85 + 0.149 * Math.tanh((a - 0.85) / 0.149)); };
// Layers may have different lengths: each repeats until the longest common loop is full
K.mix = (layers, N) => {
  const L = new Float32Array(N), R = new Float32Array(N);
  let peak = 0;
  for (let i = 0; i < N; i++) {
    let l = 0, r = 0;
    for (const y of layers) { const k = i % y.L.length; l += y.L[k]; r += y.R[k]; }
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
  const drums = Array(K.numDrums).fill(null), drumIds = Array(K.numDrums).fill(0), cache = {};
  let made = 0;
  const layer = (name, key, make) => { if (!cache[name] || cache[name].key !== key) cache[name] = { key, out: make(), no: ++made }; return cache[name].out; };
  onmessage = ({ data: m }) => {
    if (m.type === 'clip') { clips[m.index] = m.clip; clipIds[m.index]++; return; }
    if (m.type === 'drum') { drums[m.index] = m.clip || (m.builtIn < 0 ? null : K.synthDrum(m.builtIn)); drumIds[m.index]++; return; }
    if (m.type === 'pads') {
      const clip = clips[m.layer === K.SAMPLE2 ? 1 : 0], pads = m.layer === K.DRUM ? K.padDrums(drums, m.drums, m.fx, m.rate) : clip ? K.padSample(clip, m.bounds, m.fx, m.rate) : [];
      const tail = m.fx.reverb > 0 ? K.reverbTail(m.rate, m.fx.reverb) : null;
      postMessage({ type: 'pads', id: m.id, pads, tail }, [...pads.flatMap(p => p ? [p.L.buffer, p.R.buffer] : []), ...(tail ? tail.map(t => t.buffer) : [])]);
      return;
    }
    const { cfg, rate } = m, bar = Math.max(1, Math.round(240 / cfg.bpm * rate)), out = [];
    const part = (name, id, c, make) => { const full = { ...c, total: c.bars * c.per, beats: c.bars * 4, dry: !!m.live }, tag = m.type === 'export' ? 'x' : ''; out.push(layer(tag + name, JSON.stringify([rate, bar, id, full]), () => make(full, c.bars * bar))); };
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
    const a = K.mix(out, cfg.bars * bar);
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
if (typeof registerProcessor === 'function') registerProcessor('kizami-fx', class extends AudioWorkletProcessor {
  constructor(o) {
    super();
    this.layers = o.processorOptions.fx.map(p => ({ fx: K.chain(sampleRate, p, true), L: new Float32Array(128), R: new Float32Array(128), quiet: Infinity }));
    this.clock = null; this.next = null;
    this.bass = []; this.tune = 1;                // bass notes played by hand
    const heard = p => { this.tune = tuneOf(p[K.BASS]); };
    heard(o.processorOptions.fx);
    this.port.onmessage = ({ data: m }) => {
      if (m.fx) { m.fx.forEach((p, i) => this.layers[i].fx.set(p)); heard(m.fx); }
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
      if (x && x.length) { y.quiet = 0; y.L.set(x[0]); y.R.set(x[1] || x[0]); }
      else if (played) { y.quiet = 0; y.L.fill(0); y.R.fill(0); }
      else { if ((y.quiet += 128) > 6 * sampleRate) return; y.L.fill(0); y.R.fill(0); }      // rest once the tail is over
      if (played) {
        const up = 1 / (0.003 * sampleRate), down = 1 / (0.012 * sampleRate);
        for (const v of this.bass) for (let i = 0; i < 128; i++) { v.env = Math.min(1, v.env + (v.left-- > 0 ? up : -down)); if (v.env <= 0) { v.over = true; break; } const s = v.voice.tick(this.tune) * v.env; y.L[i] += s; y.R[i] += s; }
        this.bass = this.bass.filter(v => !v.over);
      }
      y.fx.run(y.L, y.R, 128, c ? (now - c.t0) / c.bar * 4 : 0, c ? 4 / c.bar / sampleRate : 0, !!c);
      for (let i = 0; i < l.length; i++) { l[i] += y.L[i]; if (r !== l) r[i] += y.R[i]; }
    });
    for (let i = 0; i < l.length; i++) { l[i] = K.limit(l[i]); if (r !== l) r[i] = K.limit(r[i]); }
    return true;
  }
});
if (typeof module !== 'undefined') module.exports = K;
