// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
'use strict';
{
const $ = id => document.getElementById(id);
const C = { chrome: '#22252a', pad: '#1d2024', display: '#0e1012', beat: '#15181b', line: '#2c3036', hi: '#474d55', text: '#d3d6da', dim: '#9aa0a9', wave: '#a9afb7', accent: '#e2b04a' };
const HUES = ['#c79a52', '#c87a55', '#b9606d', '#9a72ab', '#6f82c2', '#579cb8', '#5da68b', '#93a65b'];
const DRUM_HUES = ['#c79a52', '#c87a55', '#b9606d', '#ae6a94', '#8f76b5', '#6f82c2', '#579cb8', '#55a5a0', '#6ba678', '#98a758'];
const colour = (i, n) => n === K.numDrums ? DRUM_HUES[i] : HUES[clamp(Math.floor(i * 8 / Math.max(1, n)), 0, 7)];
const fxDefaults = drums => ({ pitch: 0, fine: 0, gate: drums ? 1 : 0.85, low: 1, high: 0, pump: drums ? 0 : 0.5, drive: drums ? 0 : 0.2, reverb: 0, output: drums ? -3 : 0 });

// ---- state ----
const S = {
  name: '', bpm: 120, bars: [1, 1], per: [16, 16], slices: 8, bounds: K.evenBounds(8), start: 0, length: 4,
  steps: Array(16).fill(-1), removed: Array(K.maxSlices).fill(false), layer: 0, track: 0, pages: [0, 0], link: false, fx: [fxDefaults(false), fxDefaults(true)], mute: [false, false],
  drums: K.drumNames.slice(0, K.numDrums).map((name, i) => ({ name, builtIn: i, level: K.drumLevels[i], tune: 0, steps: Array(16).fill(-1) })),
};
let song = null, clip = null, undo = [], redo = [];
const hits = Array(K.numDrums).fill(null);              // decoded audio per drum row
const gone = r => S.layer ? !hits[r] : S.removed[r];   // a sound the user took away
// On a computer the page is laid out like the standalone app: 980 x 761 units. One unit is X pixels across and Y down; U scales the type
let desk = false, U = 1, X = 1, Y = 1;
const total = (l = S.layer) => S.bars[l] * S.per[l];    // steps in one layer
const lcm = (a, b) => { let x = a, y = b; while (y) [x, y] = [y, x % y]; return a / x * b; };

// ---- audio ----
const V = new URL(document.currentScript.src).search;      // the website adds a version here, so an update is never mixed with old files
const worker = new Worker('engine.js' + V);
let ctx = null, analyser = null, master = null, playing = null, wantPlay = false, busy = false, stale = false, jobs = {}, jobId = 0, lastJob = '';
let fxNode;                                    // effects on the audio thread; null where the browser has none, undefined until known

function audio() {
  if (!ctx) {
    if (navigator.audioSession) navigator.audioSession.type = 'playback';   // iPhone: play even with the silent switch on
    ctx = new (window.AudioContext || window.webkitAudioContext)();
    analyser = ctx.createAnalyser(); analyser.fftSize = 4096; analyser.smoothingTimeConstant = 0.6;
    // loop and pads together can pass full scale, so round off only the very top
    const halve = ctx.createGain(), soft = ctx.createWaveShaper(), curve = new Float32Array(8193);
    curve.forEach((_, i) => { const v = (i / 4096 - 1) * 2, a = Math.abs(v); curve[i] = a <= 0.95 ? v : Math.sign(v) * (0.95 + 0.05 * Math.tanh((a - 0.95) / 0.05)); });
    halve.gain.value = 0.5; soft.curve = curve; halve.connect(soft).connect(ctx.destination);
    master = halve; analyser.connect(master);
    const start = async () => {
      await ctx.audioWorklet.addModule('engine.js' + V);
      const n = new AudioWorkletNode(ctx, 'kizami-fx', { numberOfInputs: 2, outputChannelCount: [2], channelCount: 2, channelCountMode: 'explicit', processorOptions: { fx: S.fx } });
      n.connect(analyser); return n;
    };
    Promise.race([start(), new Promise((_, no) => setTimeout(no, 3000))]).catch(() => null).then(n => { fxNode = n || null; sendFx(); render(); });
  }
  if (ctx.state !== 'running') ctx.resume();
  return ctx;
}
const sendFx = () => { if (fxNode) fxNode.port.postMessage({ fx: S.fx }); };
const config = forExport => {
  const kept = S.steps.map(s => s >= 0 && S.removed[s] ? -1 : s);
  const sample = clip && !S.mute[0] && kept.some(s => s >= 0) ? { bars: S.bars[0], per: S.per[0], steps: kept, bounds: S.bounds, fx: S.fx[0] } : null;
  const drum = !S.mute[1] && S.drums.some((d, i) => hits[i] && d.steps.some(s => s >= 0)) ? { bars: S.bars[1], per: S.per[1], drums: S.drums.map(({ steps, level, tune }) => ({ steps, level, tune })), fx: S.fx[1] } : null;
  // the loop is as long as it takes for both layers to come round together
  return { bpm: S.bpm, sample, drum, bars: !forExport || (sample && drum) ? lcm(S.bars[0], S.bars[1]) : drum ? S.bars[1] : S.bars[0] };
};
function render() {                            // one job at a time; the newest settings win
  if (!wantPlay || fxNode === undefined) return;
  if (busy) { stale = true; return; }
  const cfg = config(), live = !!fxNode;
  if (live) for (const p of [cfg.sample, cfg.drum]) if (p) p.fx = { pitch: p.fx.pitch, fine: p.fx.fine, gate: p.fx.gate };   // the rest is done live
  const key = JSON.stringify([cfg, clipNo, hitIds]); stale = false;
  if (key === lastJob) return;
  busy = true; lastJob = key;
  worker.postMessage({ type: 'loop', cfg, live, have: playing ? Object.values(playing.parts).map(p => p.no) : [], rate: ctx.sampleRate, id: ++jobId });
  jobs[jobId] = { bars: cfg.bars, live };
}
worker.onmessage = ({ data: m }) => {
  if (m.type === 'export' || m.type === 'pads') { jobs[m.id](m); delete jobs[m.id]; return; }
  busy = false;
  const { bars, live } = jobs[m.id]; delete jobs[m.id];
  if (wantPlay) swap(m, bars, live);
  if (stale) render();
};
worker.onerror = () => { busy = false; say('The sound engine could not start. Reload the page.'); };
const fadeOut = (p, at, time) => { p.g.gain.setValueAtTime(1, at); p.g.gain.linearRampToValueAtTime(0, at + time); p.src.stop(at + time + 0.01); };
function swap(m, bars, live) {                 // change loops without losing the place
  const sr = ctx.sampleRate, bar = m.bar / sr, at = Math.ceil((ctx.currentTime + 0.03) * sr) / sr, old = playing, parts = {}, fade = live ? 0.012 : 0.04;
  // the start time stays put, so whatever did not change simply plays on
  const t0 = !old ? at : old.bar === bar ? old.t0 : at - Math.round((at - old.t0) / old.bar % old.bars * m.bar) / sr;
  for (const p of m.parts) {
    const was = old && old.parts[p.name];
    if (!p.L && was && was.no === p.no) { parts[p.name] = was; continue; }
    if (!p.L) { lastJob = ''; stale = true; continue; }
    const buf = ctx.createBuffer(2, p.L.length, sr), src = ctx.createBufferSource(), g = ctx.createGain();
    buf.copyToChannel(p.L, 0); buf.copyToChannel(p.R, 1);
    src.buffer = buf; src.loop = true; src.connect(g);
    live ? g.connect(fxNode, 0, p.name === 'd' ? 1 : 0) : g.connect(analyser);
    src.start(at, Math.round((at - t0) * sr) % p.L.length / sr);
    g.gain.setValueAtTime(old ? 0 : 1, at); if (old) g.gain.linearRampToValueAtTime(1, at + fade);
    parts[p.name] = { no: p.no, src, g };
  }
  if (old) for (const [k, p] of Object.entries(old.parts)) if (parts[k] !== p) fadeOut(p, at, fade);
  playing = { parts, t0, bar, bars };
  if (live) fxNode.port.postMessage({ clock: { at, t0, bar } });
}
function stop() {
  wantPlay = false; lastJob = ''; record(false);
  if (playing) { for (const p of Object.values(playing.parts)) { p.g.gain.setTargetAtTime(0, ctx.currentTime, 0.008); p.src.stop(ctx.currentTime + 0.06); } playing = null; if (fxNode) fxNode.port.postMessage({ clock: null }); }
}
const barNow = () => playing ? Math.max(0, (ctx.currentTime - playing.t0) / playing.bar) % playing.bars : -1;

let auditioning = null;
function hear(a, from, to, rate, db) {         // single slice or hit, without effects
  const x = audio(), i0 = Math.floor(from), n = Math.max(1, Math.floor(to) - i0), b = x.createBuffer(2, n, a.rate);
  b.copyToChannel(a.L.subarray(i0, i0 + n), 0); b.copyToChannel(a.R.subarray(i0, i0 + n), 1);
  const s = x.createBufferSource(), g = x.createGain();
  s.buffer = b; s.playbackRate.value = rate; g.gain.value = Math.pow(10, db / 20);
  if (auditioning) auditioning.stop();
  s.connect(g).connect(x.destination); s.start(); auditioning = s;
}
const hearSlice = i => clip && !S.removed[i] && hear(clip, S.bounds[i] * clip.L.length, S.bounds[i + 1] * clip.L.length, Math.pow(2, (S.fx[0].pitch + S.fx[0].fine / 100) / 12), 20 * Math.log10(K.sliceGains(clip, S.bounds)[i]) + S.fx[0].output);
const hearDrum = i => hits[i] && hear(hits[i], 0, hits[i].L.length, Math.pow(2, (S.drums[i].tune + S.fx[1].pitch + S.fx[1].fine / 100) / 12), S.drums[i].level + S.fx[1].output);

// ---- loading ----
async function decode(file) {
  const O = window.OfflineAudioContext || window.webkitOfflineAudioContext, data = await file.arrayBuffer();
  const b = await new Promise((ok, no) => { const p = new O(2, 1, 44100).decodeAudioData(data, ok, no); if (p) p.then(ok, no); });
  return { L: b.getChannelData(0), R: b.getChannelData(b.numberOfChannels > 1 ? 1 : 0), rate: b.sampleRate };
}
const bad = "Can't open this file. Try WAV, MP3, M4A or FLAC.";
async function openSong(file) {
  say('Loading...');
  try {
    song = await decode(file);
    if (song.L.length < 64) throw 0;
  } catch { say(bad); return; }
  S.name = file.name;
  const dur = song.L.length / song.rate;
  view.a = 0; view.len = dur; view.peaks = null;
  S.length = Math.min(4, dur); S.start = clamp(dur * 0.2, 0, dur - S.length);
  setLayer(0); select();
}
function select() {                            // copy the chosen range out of the song
  const a = Math.floor(S.start * song.rate), n = Math.max(64, Math.min(song.L.length - a, Math.floor(S.length * song.rate)));
  clip = { L: song.L.slice(a, a + n), R: song.R.slice(a, a + n), rate: song.rate };
  S.bounds = K.evenBounds(S.slices); S.removed.fill(false);
  sendClip(); changed();
}
let clipNo = 0; const hitIds = Array(K.numDrums).fill(0);
const sendClip = () => { clipNo++; worker.postMessage({ type: 'clip', clip }); };
function setHit(i, builtIn, name, data) {      // built-in number, -1 for a sound of your own, -2 for none
  hits[i] = data || (builtIn < 0 ? null : K.synthDrum(builtIn)); hitIds[i]++;
  Object.assign(S.drums[i], { name, builtIn });
  worker.postMessage({ type: 'drum', index: i, clip: builtIn < 0 ? hits[i] : null, builtIn });
}
function removeSound(r) {
  keep();
  if (S.layer) setHit(r, -2, 'Empty'); else S.removed[r] = !S.removed[r];
  changed();
}
async function openHit(i, file) {
  try {
    const a = await decode(file), h = K.trimHit(a.L, a.R, 0, Math.min(a.L.length, a.rate * 10), a.rate);
    if (!h) throw 0;
    keep(); setHit(i, -1, file.name.replace(/\.[^.]+$/, ''), h); S.drums[i].level = -4;
    if (!wantPlay) hearDrum(i);
    changed();
  } catch { say(bad); }
}

// ---- pattern edits ----
// One entry holds the pattern, the cuts and the drum sounds, so all of them can be undone and redone
const snap = () => ({ p: JSON.stringify({ bars: S.bars, per: S.per, steps: S.steps, drums: S.drums.map(d => d.steps), slices: S.slices, bounds: S.bounds, removed: S.removed }), clip: clipNo, hits: hits.slice(), meta: S.drums.map(({ name, builtIn, level, tune }) => ({ name, builtIn, level, tune })) });
const same = (a, b) => a.p === b.p && a.clip === b.clip && a.hits.every((h, i) => h === b.hits[i]);
function keep() { redo = []; const s = snap(); if (!undo.length || !same(undo.at(-1), s)) undo.push(s); if (undo.length > 50) undo.shift(); }
function restore(s) {
  const q = JSON.parse(s.p), here = s.clip === clipNo;    // after choosing another range, the cuts follow the new sound
  if (here) { S.bounds = q.bounds; S.removed = q.removed; } else if (q.slices !== S.slices) { S.bounds = K.evenBounds(q.slices); S.removed.fill(false); }
  Object.assign(S, { bars: q.bars, per: q.per, steps: q.steps, slices: q.slices });
  q.drums.forEach((v, i) => { S.drums[i].steps = v; });
  s.hits.forEach((h, i) => { if (h !== hits[i]) { setHit(i, s.meta[i].builtIn, s.meta[i].name, h); Object.assign(S.drums[i], s.meta[i]); } });
  changed();
}
function goBack() { const now = snap(); while (undo.length && same(undo.at(-1), now)) undo.pop(); if (!undo.length) { sync(); return; } redo.push(now); restore(undo.pop()); }
function goOn() { if (!redo.length) return; undo.push(snap()); restore(redo.pop()); }
// Notes: a step holds a slice number (or 1 for a drum), -1 for a rest, or HELD when joined to the step before
const HELD = K.HELD, lane = r => S.layer ? S.drums[r].steps : S.steps, mark = r => S.layer ? 1 : r;
const headOf = (v, i) => { while (i >= 0 && v[i] === HELD) i--; return i >= 0 && v[i] >= 0 ? i : -1; };
const dropTail = (v, i) => { for (let k = i + 1; k < v.length && v[k] === HELD; k++) v[k] = -1; };
const cellAt = (r, i) => { const v = lane(r); if (i < 0 || i >= v.length) return 0; const h = headOf(v, i); return h < 0 || (!S.layer && v[h] !== r) ? 0 : h === i ? 1 : 2; };   // 0 empty, 1 start, 2 held
function place(r, i) { const v = lane(r); dropTail(v, i); v[i] = mark(r); }
function erase(r, i) { if (!cellAt(r, i)) return; const v = lane(r), h = headOf(v, i); dropTail(v, h); v[h] = -1; }
function join(r, i) {                          // tap in Link mode: join to the step before, or split again
  const v = lane(r), now = cellAt(r, i);
  if (now === 2) v[i] = mark(r);
  else if (cellAt(r, i - 1)) { if (!now) dropTail(v, i); v[i] = HELD; }
  else if (!now) place(r, i);
}
function drawLong(r, a, b) { const v = lane(r); if (a > b) [a, b] = [b, a]; dropTail(v, b); v[a] = mark(r); for (let k = a + 1; k <= b; k++) v[k] = HELD; }
function setBars(n) { keep(); const more = v => Array.from({ length: n * S.per[S.layer] }, (_, i) => v[i % v.length]); if (S.layer) for (const d of S.drums) d.steps = more(d.steps); else S.steps = more(S.steps); S.bars[S.layer] = n; }
function setPer(n) {
  keep();
  const was = S.per[S.layer], remap = v => {
    const out = Array(v.length / was * n).fill(-1);    // exact positions first, then the nearest free step
    for (const pass of [true, false]) v.forEach((x, i) => {
      const to = Math.min(out.length - 1, Math.floor((i * n * 2 + was) / (was * 2)));
      if (x >= 0 && ((i * n) % was === 0) === pass && out[to] < 0) out[to] = x;
    });
    v.forEach((x, i) => {                      // keep the length of linked notes
      let c = 1; while (v[i + c] === HELD) c++;
      if (x < 0 || c < 2) return;
      const a = Math.floor((i * n * 2 + was) / (was * 2)), b = Math.min(out.length, Math.floor(((i + c) * n * 2 + was) / (was * 2)));
      for (let k = a + 1; k < b && out[k] === -1; k++) out[k] = HELD;
    });
    return out;
  };
  if (S.layer) for (const d of S.drums) d.steps = remap(d.steps); else S.steps = remap(S.steps);
  S.per[S.layer] = n;
}
const rnd = n => Math.floor(Math.random() * n), chance = c => Math.random() < c;
// Shuffle uses no forms and no repeats: every step is decided on its own, and so is how busy the result is
function shuffleSample() {
  do { const density = 0.15 + 0.8 * Math.random(); S.steps = S.steps.map(() => chance(density) ? rnd(S.slices) : -1); } while (S.steps.every(s => s < 0));
}
function shuffleDrums() {
  do for (const d of S.drums) { const density = 0.5 * Math.random(); d.steps = d.steps.map(() => chance(density) ? 1 : -1); } while (S.drums.every(d => d.steps.every(s => s < 0)));
}

// ---- drawing ----
function fit(c) {
  const d = Math.min(3, window.devicePixelRatio || 1), w = c.clientWidth, h = c.clientHeight;
  if (c.width !== Math.round(w * d) || c.height !== Math.round(h * d)) { c.width = Math.round(w * d); c.height = Math.round(h * d); }
  const g = c.getContext('2d'); g.setTransform(d, 0, 0, d, 0, 0); g.clearRect(0, 0, w, h); g.font = `500 ${13 * U}px Barlow, system-ui, sans-serif`; g.textBaseline = 'middle';
  return [g, w, h];
}
const rect = (g, c, x, y, w, h) => { g.fillStyle = c; g.fillRect(x, y, w, h); };
function peaks(a, from, to, w) {
  const out = new Float32Array(w), n = to - from;
  for (let x = 0; x < w; x++) {
    const s = Math.max(0, Math.floor(from + x * n / w)), e = Math.min(a.L.length, Math.max(s + 1, Math.floor(from + (x + 1) * n / w))), hop = Math.max(1, Math.floor((e - s) / 400));
    let p = 0;
    for (let i = s; i < e; i += hop) { const v = Math.max(Math.abs(a.L[i]), Math.abs(a.R[i])); if (v > p) p = v; }
    out[x] = p;
  }
  return out;
}
const view = { a: 0, len: 1, peaks: null, key: '', top: 1 };
function drawOverview() {
  if (!$('overview').clientWidth) return;
  if (!song) {
    const [g, w, h] = fit($('overview')); g.fillStyle = C.dim; g.textAlign = 'center';
    g.fillText(clip ? 'Open the recording again to choose another part' : 'Drop a track here, or press Open', w / 2, h / 2); g.textAlign = 'left'; return;
  }
  const [g, w, h] = fit($('overview')), key = [view.a, view.len, w].join();
  if (!view.peaks || view.key !== key) { view.peaks = peaks(song, view.a * song.rate, (view.a + view.len) * song.rate, Math.floor(w)); view.key = key; if (view.len >= song.L.length / song.rate * 0.999) view.top = Math.max(0.01, ...view.peaks); }
  const x = t => (t - view.a) / view.len * w, a = x(S.start), b = Math.max(a + 2, x(S.start + S.length));
  rect(g, C.pad, a, 0, b - a, h);
  view.peaks.forEach((p, i) => { const v = Math.max(1, Math.min(1, p / view.top) * (h - 8)); rect(g, i >= a && i < b ? C.wave : '#4b5159', i, (h - v) / 2, 1, v); });
  rect(g, C.accent, a - 0.5, 0, 1, h); rect(g, C.accent, b - 0.5, 0, 1, h);
  const dur = song.L.length / song.rate;
  if (view.len < dur * 0.999) rect(g, C.dim, view.a / dur * w, h - 2, Math.max(8, view.len / dur * w), 2);
}
let wavePeaks = null, waveKey = null;
function drawWave(now) {
  const [g, w, h] = fit($('wave')); if (!w) return;
  const drums = S.layer === 1, a = drums ? hits[S.track] : clip;
  if (!a) { const note = drums ? 'Empty. Choose a sound or load your own' : 'Open a recording to start chopping'; g.fillStyle = C.dim; g.textAlign = 'center'; g.font = `500 ${15 * U}px Barlow, system-ui, sans-serif`; g.fillText(note, w / 2, h / 2); g.textAlign = 'left'; return; }
  if (!waveKey || waveKey[0] !== a || waveKey[1] !== w) { wavePeaks = peaks(a, 0, a.L.length, Math.floor(w)); waveKey = [a, w]; }
  const norm = 1 / Math.max(0.001, ...wavePeaks), top = drums ? 4 : h < 40 ? 4 : 18, mid = top + (h - top) / 2;
  rect(g, C.line, 0, mid, w, 1);
  const bars = (c, x0, x1) => { g.fillStyle = c; for (let x = Math.floor(x0); x < x1 && x < wavePeaks.length; x++) { const v = Math.max(1, wavePeaks[x] * norm * (h - top - 8)); g.fillRect(x, mid - v / 2, 1, v); } };
  if (drums) { bars(colour(S.track, K.numDrums), 0, w); if (desk) { g.fillStyle = C.dim; g.textAlign = 'right'; g.fillText((a.L.length / a.rate).toFixed(2) + ' s', w - 8, 12 * U); g.textAlign = 'left'; } return; }
  const from = now >= 0 && !S.mute[0] ? headOf(S.steps, now) : -1, lit = from < 0 ? -1 : S.steps[from];
  for (let i = 0; i < S.slices; i++) {
    const x0 = S.bounds[i] * w, x1 = S.bounds[i + 1] * w, c = S.removed[i] ? C.hi : colour(i, S.slices);
    if (i === lit && !S.removed[i]) { g.globalAlpha = 0.16; rect(g, c, x0, 0, x1 - x0, h); g.globalAlpha = 1; }
    bars(S.removed[i] ? C.line : i === lit ? c : C.wave, x0, x1);
    rect(g, c, x0 + 1, 0, x1 - x0 - 1, 3);
    if (x1 - x0 > 18 || i % 2 === 0) g.fillText(i + 1, x0 + 4, 12);
    if (i) rect(g, C.dim, x0 - 0.5, 0, 1, h);
  }
}
// The grid shows one page: a bar, or part of a bar when the steps would be too small to tap
const PAD = () => desk ? Math.round((S.layer ? 120 : 44) * X) : S.layer ? 82 : 32;
const cols = () => { const room = (($('gridBox').clientWidth || $('main').clientWidth) - PAD()) / (17 * U); let c = S.per[S.layer]; while (c > room && c % 2 === 0) c /= 2; return c; };
const rows = () => S.layer ? K.numDrums : S.slices;
const wide = matchMedia('(orientation:landscape) and (min-width:560px)');
const rowH = () => {                           // fill the height, and scroll only when rows would get too thin
  if (desk) return Math.max(14 * Y, Math.floor(($('gridBox').clientHeight - 1) / rows()));
  return clamp(Math.floor(($('gridBox').clientHeight - 1) / rows()), S.layer ? 21 : wide.matches ? 24 : 26, 64);
};
function drawGrid(now) {
  const c = $('grid'), n = rows(), rh = rowH(); c.style.height = n * rh + 1 + 'px';
  const [g, w, h] = fit(c); if (!w) return;
  const pad = PAD(), k = cols(), cw = (w - pad) / k, first = S.pages[S.layer] * k, per = S.per[S.layer], group = per % 4 === 0 ? per / 4 : per / 2, muted = S.mute[S.layer];
  for (let i = 0; i < k; i++) if (Math.floor((first + i) % per / group) % 2 === 0) rect(g, C.beat, pad + i * cw, 0, cw, h);
  const col = now - first;
  if (now >= 0 && col >= 0 && col < k) { g.globalAlpha = 0.1; rect(g, C.text, pad + col * cw, 0, cw, h); g.globalAlpha = 1; }
  for (let r = 0; r <= n; r++) rect(g, C.line, 0, r * rh, w, 1);
  for (let i = 0; i < k; i++) rect(g, (first + i) % group === 0 ? C.hi : C.line, pad + i * cw, 0, 1, h);
  for (let r = 0; r < n; r++) {
    const off = gone(r), hue = off ? C.hi : colour(r, n), hot = now >= 0 && !muted && !off && cellAt(r, now) > 0, chosen = S.layer && r === S.track;
    rect(g, chosen ? C.hi : C.pad, 0, r * rh + 1, pad, rh - 1);
    if (hot) { g.globalAlpha = 0.45; rect(g, hue, 0, r * rh + 1, pad, rh - 1); g.globalAlpha = 1; }
    rect(g, hue, 0, r * rh + 1, 3, rh - 1);
    g.fillStyle = off && !chosen ? C.hi : hot || chosen ? C.text : C.dim;
    let t = S.layer ? S.drums[r].name : String(r + 1);
    if (g.measureText(t).width > pad - 11) { while (t && g.measureText(t + '…').width > pad - 11) t = t.slice(0, -1); t += '…'; }
    g.fillText(t, 8, r * rh + rh / 2 + 1);
    for (let i = 0; i < k; i++) {
      const s = first + i, on = cellAt(r, s), tail = on === 2 ? 3 : 0;
      if (!on) continue;
      g.globalAlpha = muted ? 0.3 : tail ? 0.72 : 1;
      rect(g, hue, pad + i * cw + 2 - tail, r * rh + 2, cw - 3 + tail, rh - 3);
      if (s === now) { g.globalAlpha = 0.45; rect(g, '#fff', pad + i * cw + 2, r * rh + 2, cw - 3, rh - 3); }
      g.globalAlpha = 1;
    }
  }
}
const fx = () => S.fx[S.layer];
const xOf = (hz, w) => Math.log(hz / 20) / Math.log(1000) * w, hzOf = (x, w) => 20 * Math.pow(1000, x / w);
const node = (b, w) => clamp(xOf(b ? K.lowPassHz(fx().low) : K.highPassHz(fx().high), w), 12, w - 12);
let grabbed = -1, bins = null;
function drawFilter() {
  const [g, w, h] = fit($('filter')), p = fx(), y = db => (9 - db) / 48 * h; if (!w) return;
  for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
    const label = { 100: '100', 1000: '1k', 10000: '10k' }[f];
    rect(g, label ? C.line : '#1b1e22', xOf(f, w), 0, 1, h);
    if (label) { g.fillStyle = C.dim; g.fillText(label, xOf(f, w) + 4, h - 9); }
  }
  for (const d of [0, -12, -24]) rect(g, d ? '#1b1e22' : C.line, 0, y(d), w, 1);
  if (playing) {
    bins = bins || new Float32Array(analyser.frequencyBinCount); analyser.getFloatFrequencyData(bins);
    const per = ctx.sampleRate / analyser.fftSize;
    g.beginPath(); g.moveTo(0, h);
    for (let x = 0; x <= w; x += 2) {
      let db = -120; const hz = hzOf(x, w);
      for (let i = Math.floor(hz / per); i <= hzOf(x + 2, w) / per && i < bins.length; i++) db = Math.max(db, bins[i]);
      g.lineTo(x, clamp((-6 - db - 4.5 * Math.log2(hz / 1000)) / 72 * h, 0, h));
    }
    g.lineTo(w, h); g.fillStyle = 'rgba(93,107,122,.45)'; g.fill();
  }
  const mag = (hz, fc, k, low) => { const q = hz / fc, re = 1 - q * q, im = k * q; return (low ? 1 : q * q) / Math.hypot(re, im); };
  g.beginPath();
  for (let x = 0; x <= w; x += 1.5) {
    const hz = hzOf(x, w), l = mag(hz, K.lowPassHz(p.low), K.lowPassDamping(p.low), true), q = mag(hz, K.highPassHz(p.high), K.highPassDamping, false), dry = K.lowPassDry(p.low), wet = K.highPassWet(p.high);
    g.lineTo(x, Math.min(h + 4, y(20 * Math.log10(Math.max(1e-4, (l + (1 - l) * dry) * (1 + (q - 1) * wet))))));
  }
  g.strokeStyle = C.accent; g.lineWidth = 1.6; g.stroke();
  g.lineTo(w, h + 4); g.lineTo(0, h + 4); g.fillStyle = 'rgba(226,176,74,.09)'; g.fill();
  for (const b of [0, 1]) { g.beginPath(); g.arc(node(b, w), y(0), b === grabbed ? 11 : 8, 0, TAU); g.fillStyle = b === grabbed ? C.accent : C.display; g.fill(); g.strokeStyle = C.accent; g.lineWidth = 2; g.stroke(); }
  const hz = f => f < 1000 ? Math.round(f) + ' Hz' : (f / 1000).toFixed(2) + ' kHz';
  $('highOut').textContent = p.high < 0.001 ? 'Off' : hz(K.highPassHz(p.high));
  $('lowOut').textContent = p.low > 0.999 ? 'Off' : hz(K.lowPassHz(p.low));
}

// ---- knobs ----
const signed = (v, u) => (v > 0 ? '+' : '') + v + u, percent = v => Math.round(v * 100) + '%';
const knobs = [['pitch', 'PITCH', 'TUNE', -12, 12, 1, v => signed(v, ' st')], ['fine', 'FINE', 'FINE', -100, 100, 1, v => signed(v, ' ct')], ['gate', 'GATE', 'DECAY', 0.05, 1, 0.01, percent], ['pump', 'PUMP', 'PUMP', 0, 1, 0.01, percent], ['drive', 'DRIVE', 'DRIVE', 0, 1, 0.01, percent], ['reverb', 'REVERB', 'REVERB', 0, 1, 0.01, percent], ['output', 'OUTPUT', 'OUTPUT', -36, 12, 0.5, v => v.toFixed(1) + ' dB']].map(([key, a, b, min, max, step, text]) => {
  const el = document.createElement('div'); el.className = 'knob'; el.tabIndex = 0; el.setAttribute('role', 'slider');
  el.innerHTML = '<span></span><canvas></canvas><output></output>'; $('knobs').append(el);
  const [name, cv, out] = el.children, rest = key === 'gate' ? max : min < 0 ? 0 : min;
  const set = v => { v = clamp(Math.round(v / step) * step, min, max); if (v !== fx()[key]) { fx()[key] = +v.toFixed(4); draw(); touch(); } };
  const draw = () => {
    const v = fx()[key], [g, w] = fit(cv); if (!w) return;
    const big = w / 50 > 1.4 ? 1.6 : 1, m = w / 2, r = m - 3 * big, A = t => Math.PI * (0.75 + 1.5 * (t - min) / (max - min));
    const arc = (c, x, y) => { g.beginPath(); g.arc(m, m, r, Math.min(x, y), Math.max(x, y)); g.strokeStyle = c; g.lineWidth = 3 * big; g.stroke(); };
    arc(C.display, A(min), A(max)); if (v !== rest) arc(C.accent, A(rest), A(v));
    const f = g.createLinearGradient(0, 6, 0, w - 6); f.addColorStop(0, '#484d55'); f.addColorStop(1, '#2b2e33');
    g.beginPath(); g.arc(m, m, r - 5 * big, 0, TAU); g.fillStyle = f; g.fill(); g.strokeStyle = '#14161a'; g.lineWidth = 1; g.stroke();
    g.beginPath(); g.moveTo(m + Math.cos(A(v)) * r * 0.45, m + Math.sin(A(v)) * r * 0.45); g.lineTo(m + Math.cos(A(v)) * (r - 8 * big), m + Math.sin(A(v)) * (r - 8 * big)); g.strokeStyle = C.text; g.lineWidth = 2 * big; g.stroke();
    name.textContent = S.layer ? b : a; out.textContent = text(v);
    el.setAttribute('aria-label', name.textContent); el.setAttribute('aria-valuemin', min); el.setAttribute('aria-valuemax', max); el.setAttribute('aria-valuenow', v); el.setAttribute('aria-valuetext', text(v));
  };
  let from = null, last = 0;
  el.onpointerdown = e => { el.setPointerCapture(e.pointerId); from = [e.clientY, e.clientX, fx()[key]]; if (e.timeStamp - last < 320) { set(rest); from = null; } last = e.timeStamp; };
  el.onpointermove = e => { if (from) set(from[2] + (from[0] - e.clientY + (e.clientX - from[1]) * 0.5) / 170 * (max - min)); };
  el.onpointerup = el.onpointercancel = () => { from = null; };
  el.onkeydown = e => { const d = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1 }[e.key]; if (d) { e.preventDefault(); set(fx()[key] + d * (step >= 0.5 ? step : 0.05)); } };
  return draw;
});

// ---- a small menu for one sound: right-click, or press and hold ----
const menu = $('menu'), HOLD = 550;
function openMenu(r, e) {
  if (!S.layer && !clip) return;
  if (S.layer) { S.track = r; sync(); }
  const item = (text, act) => { const b = document.createElement('button'); b.textContent = text; b.setAttribute('role', 'menuitem'); b.onclick = () => { menu.hidden = true; act(); }; return b; };
  const list = S.layer ? [item('Load sample', () => $('drumFile').click())] : [item((S.removed[r] ? 'Bring back slice ' : 'Remove slice ') + (r + 1), () => removeSound(r))];
  if (S.layer && hits[r]) list.unshift(item('Remove ' + S.drums[r].name, () => removeSound(r)));
  menu.replaceChildren(...list); menu.hidden = false;
  menu.style.left = clamp(e.clientX + 6, 6, innerWidth - menu.offsetWidth - 6) + 'px'; menu.style.top = clamp(e.clientY - menu.offsetHeight - 8, 6, innerHeight - menu.offsetHeight - 6) + 'px';
}
document.addEventListener('pointerdown', e => { if (!menu.contains(e.target)) menu.hidden = true; }, true);
addEventListener('keydown', e => { if (e.key === 'Escape') menu.hidden = true; });
addEventListener('resize', () => { menu.hidden = true; });
const rightClick = e => e.button === 2 || (e.pointerType === 'mouse' && e.ctrlKey);

// ---- touch ----
const at = (c, e) => { const r = c.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top, r.width, r.height]; };
{ // grid: tap to toggle, swipe sideways to draw, swipe up or down to scroll the page
  const c = $('grid'); let d = null, timer = 0;
  c.oncontextmenu = e => e.preventDefault();
  const where = e => { const [x, y, w] = at(c, e), pad = PAD(), k = cols(); return { r: clamp(Math.floor(y / rowH()), 0, rows() - 1), i: Math.floor((x - pad) / (w - pad) * k), k }; };
  const base = () => S.pages[S.layer] * d.k, saved = () => lane(d.r).slice(), back = () => { const v = lane(d.r); d.was.forEach((x, k) => { v[k] = x; }); };
  const put = (r, i) => { const s = base() + i; if (d.erase) erase(r, s); else if (cellAt(r, s) !== 1) place(r, s); };
  const begin = e => {
    d.on = true; keep(); d.from = d.i; d.link = S.link || e.shiftKey; d.was = saved();
    const s = base() + d.i;
    d.erase = !d.link && cellAt(d.r, s) > 0;
    d.link ? join(d.r, s) : put(d.r, d.i);
    if (!d.erase && !wantPlay) S.layer ? hearDrum(d.r) : hearSlice(d.r);
  };
  c.onpointerdown = e => {
    const p = where(e);
    if (rightClick(e)) { d = null; if (p.i < 0) openMenu(p.r, e); return; }
    if (e.button) return;
    d = { ...p, x: e.clientX, y: e.clientY }; c.setPointerCapture(e.pointerId);
    clearTimeout(timer); if (p.i < 0) timer = setTimeout(() => { if (d && d.i < 0) { d = null; openMenu(p.r, e); } }, HOLD);
  };
  c.onpointermove = e => {
    if (d && d.i < 0 && Math.hypot(e.clientX - d.x, e.clientY - d.y) > 10) clearTimeout(timer);
    if (!d || d.i < 0) return;
    if (!d.on && Math.abs(e.clientX - d.x) > 7) begin(e);
    if (d.on && d.link) { const i = clamp(where(e).i, 0, d.k - 1); back(); i === d.from ? join(d.r, base() + i) : drawLong(d.r, base() + d.from, base() + i); paint(); }
    else if (d.on) { const p = where(e); if (p.i >= 0 && p.i < d.k) for (let i = Math.min(p.i, d.i); i <= Math.max(p.i, d.i); i++) put(S.layer ? d.r : p.r, i); d.i = clamp(p.i, 0, d.k - 1); if (!S.layer) d.r = p.r; paint(); }
  };
  c.onpointerup = e => {
    clearTimeout(timer); if (!d) return;
    if (S.layer) S.track = d.r;
    if (d.i < 0) S.layer ? hearDrum(d.r) : hearSlice(d.r); else if (!d.on && Math.abs(e.clientY - d.y) < 10) begin(e);
    d = null; changed();
  };
  c.onpointercancel = () => { clearTimeout(timer); const was = d && d.on; d = null; if (was) changed(); };
}
{ // slices: tap to hear, drag a line to move the cut
  const c = $('wave'); let cutAt = 0, moved = false;
  c.onpointerdown = e => {
    const [x, , w] = at(c, e);
    if (S.layer) { hearDrum(S.track); return; }
    if (!clip) return;
    cutAt = 0; moved = false; let near = e.pointerType === 'mouse' ? 6 : Math.min(14, w / S.slices / 3);
    for (let i = 1; i < S.slices; i++) { const d = Math.abs(S.bounds[i] * w - x); if (d < near) { near = d; cutAt = i; } }
    c.setPointerCapture(e.pointerId);
    if (!cutAt) hearSlice(Math.max(0, S.bounds.findIndex((b, i) => i && x / w < b) - 1));
  };
  c.onpointermove = e => { if (!cutAt) return; if (!moved) { keep(); moved = true; } const [x, , w] = at(c, e); S.bounds[cutAt] = clamp(x / w, S.bounds[cutAt - 1] + 0.005, S.bounds[cutAt + 1] - 0.005); paint(); };
  c.onpointerup = c.onpointercancel = () => { if (cutAt) { cutAt = 0; changed(); } };
}
{ // overview: drag to choose, pinch or wheel to zoom, Shift + wheel to move
  const c = $('overview'), pts = new Map(); let m = null, pinch = null;
  const dur = () => song.L.length / song.rate;
  const zoom = (f, t) => { const r = (t - view.a) / view.len; view.len = clamp(view.len * f, Math.min(dur(), 2), dur()); view.a = clamp(t - r * view.len, 0, dur() - view.len); paint(); };
  $('zoomIn').onclick = () => { const t = S.start + S.length / 2; view.a = t - view.len / 2; zoom(0.5, t); };
  $('zoomOut').onclick = () => { const t = S.start + S.length / 2; view.a = t - view.len / 2; zoom(2, t); };
  c.onwheel = e => { if (!song) return; e.preventDefault(); const [x, , w] = at(c, e), d = e.deltaY || e.deltaX; if (e.shiftKey || Math.abs(e.deltaX) > Math.abs(e.deltaY)) { view.a = clamp(view.a + d / 500 * view.len, 0, dur() - view.len); paint(); } else zoom(Math.pow(1.0025, d), view.a + x / w * view.len); };
  c.onpointerdown = e => {
    if (!song) { $('songFile').click(); return; }
    const [x, , w] = at(c, e); c.setPointerCapture(e.pointerId); pts.set(e.pointerId, x);
    if (pts.size === 2) { if (m && m.moved) [S.start, S.length] = [m.a, m.len]; m = null; const [p, q] = [...pts.values()]; pinch = { gap: Math.max(20, Math.abs(p - q)), len: view.len, t: view.a + (p + q) / 2 / w * view.len }; return; }
    const a = (S.start - view.a) / view.len * w, b = (S.start + S.length - view.a) / view.len * w, tol = e.pointerType === 'mouse' ? 6 : 16;
    const wide = b - a > tol * 2.5, mode = wide && Math.abs(x - a) < tol ? 'left' : Math.abs(x - b) < tol && (wide || x > b) ? 'right' : x > a - (wide ? 0 : tol) && x < b ? 'move' : 'new';
    m = { mode, x, a: S.start, len: S.length, moved: false };
  };
  c.onpointermove = e => {
    if (!pts.has(e.pointerId)) return;
    const [x, , w] = at(c, e); pts.set(e.pointerId, x);
    if (pinch && pts.size === 2) { const [p, q] = [...pts.values()]; view.len = clamp(pinch.len * pinch.gap / Math.max(20, Math.abs(p - q)), Math.min(dur(), 2), dur()); view.a = clamp(pinch.t - (p + q) / 2 / w * view.len, 0, dur() - view.len); paint(); return; }
    if (!m || (!m.moved && Math.abs(x - m.x) < 5)) return;
    m.moved = true;
    const T = v => view.a + v / w * view.len;
    if (m.mode === 'move') S.start = clamp(m.a + (x - m.x) / w * view.len, 0, dur() - S.length);
    else { const anchor = m.mode === 'left' ? m.a + m.len : m.mode === 'right' ? m.a : T(m.x), t = clamp(T(x), 0, dur()); S.length = clamp(Math.abs(t - anchor), Math.min(0.25, dur()), Math.min(60, dur())); S.start = clamp(t < anchor ? anchor - S.length : anchor, 0, dur() - S.length); }
    info(); paint();
  };
  c.onpointerup = e => {
    const [x, , w] = at(c, e); if (!pts.delete(e.pointerId)) return;
    if (pinch) { if (!pts.size) pinch = null; return; }
    if (!m) return;
    if (!m.moved && m.mode === 'new') { S.start = clamp(view.a + x / w * view.len, 0, dur() - S.length); m.moved = true; }
    if (m.moved) select();
    m = null;
  };
  c.onpointercancel = e => { pts.delete(e.pointerId); if (!pts.size) pinch = null; if (m) { [S.start, S.length] = [m.a, m.len]; m = null; info(); paint(); } };
}
{ // filter points
  const c = $('filter'); let last = 0, off = 0;
  c.onpointerdown = e => {
    const [x, , w] = at(c, e), a = node(0, w), b = node(1, w), da = Math.abs(x - a), db = Math.abs(x - b);
    grabbed = Math.abs(da - db) < 1 ? (x < a ? 0 : 1) : da < db ? 0 : 1; off = (grabbed ? b : a) - x; c.setPointerCapture(e.pointerId);
    if (e.timeStamp - last < 320 && Math.abs(off) < 30) { grabbed ? fx().low = 1 : fx().high = 0; grabbed = -1; touch(); }
    last = e.timeStamp; paint();
  };
  c.onpointermove = e => {
    if (grabbed < 0) return;
    const [x0, , w] = at(c, e), x = x0 + off, hz = hzOf(clamp(x, 0, w), w);
    let v = grabbed ? Math.log(hz / 90) / Math.log(200) : Math.log(hz / 20) / Math.log(300);
    if (x <= 13) v = 0; if (x >= w - 13) v = 1;
    fx()[grabbed ? 'low' : 'high'] = clamp(v, 0, 1); touch();
  };
  c.onpointerup = c.onpointercancel = () => { grabbed = -1; paint(); };
}

// ---- pads ----
const spaces = [null, null];                   // a live reverb per layer, so tails ring on after a pad stops
let padSounds = [[], []], padKeys = ['', ''], padBusy = false, recording = false, holding = false;
const voices = new Set();
const padCount = () => S.layer ? K.numDrums : clip ? S.slices : 0;
function renderPads() {                        // sounds are made ahead of time, so a tap starts at once
  if (screen !== 'pads' || !ctx || padBusy) return;
  const l = S.layer, fx = S.fx[l], key = JSON.stringify(l ? [hitIds, S.drums.map(d => [d.level, d.tune]), fx] : [clipNo, S.bounds, fx]);
  if (padKeys[l] === key) return;
  if (!l && !clip) { padSounds[0] = []; return; }
  padBusy = true; const id = ++jobId;
  jobs[id] = m => {
    padSounds[l] = m.pads.map(p => { if (!p) return null; const b = ctx.createBuffer(2, p.L.length, ctx.sampleRate); b.copyToChannel(p.L, 0); b.copyToChannel(p.R, 1); return b; });
    setSpace(l, m.tail, fx.reverb || 0); padKeys[l] = key; padBusy = false; renderPads();
  };
  worker.postMessage({ type: 'pads', id, layer: l, fx, bounds: S.bounds, drums: S.drums.map(({ level, tune }) => ({ level, tune })), rate: ctx.sampleRate });
}
function setSpace(l, tail, amount) {
  const old = spaces[l];
  if (!tail) { if (old) old.dry.gain.value = 1; if (old) old.send.gain.value = 0; return; }
  const input = ctx.createGain(), dry = ctx.createGain(), send = ctx.createGain(), ir = ctx.createBuffer(4, tail[0].length, ctx.sampleRate), cv = ctx.createConvolver();
  tail.forEach((t, i) => ir.copyToChannel(t, i));
  cv.normalize = false; cv.buffer = ir; dry.gain.value = K.reverbDry(amount);
  input.channelCount = 2; input.channelCountMode = 'explicit';
  input.connect(dry).connect(master); input.connect(send).connect(cv).connect(master);
  spaces[l] = { input, dry, send };
  if (old) setTimeout(() => old.input.disconnect(), 4000);   // let the old tail finish
}
const heardAt = () => ctx.currentTime - (ctx.outputLatency || ctx.baseLatency || 0);
const stepAt = t => (t - playing.t0) / playing.bar * S.per[S.layer];
function press(r) {
  audio();
  if (gone(r)) return null;
  const l = S.layer, buf = padSounds[l][r];
  // one slice at a time, as in the pattern; drums overlap, except the two hats
  for (const v of [...voices]) if (v.layer === l && (l ? v.r === r || (hits[v.r] && hits[v.r].hat && hits[r] && hits[r].hat) : true)) release(v);
  const v = { layer: l, r, t: heardAt(), step: -1 };
  if (buf) {
    v.src = ctx.createBufferSource(); v.g = ctx.createGain(); v.src.buffer = buf; v.src.connect(v.g).connect(spaces[l] ? spaces[l].input : master); v.src.start();
    v.src.onended = () => { if (!holding) voices.delete(v); };
  } else l ? hearDrum(r) : hearSlice(r);
  if (recording && playing) { v.step = ((Math.round(stepAt(v.t)) % total()) + total()) % total(); place(r, v.step); touch(); }
  voices.add(v); lightPad(r, true);
  return v;
}
function release(v) {                          // finger up in Hold mode, or cut off by the next pad
  if (!voices.delete(v)) return;
  if (v.g) { v.g.gain.setTargetAtTime(0, ctx.currentTime, 0.004); v.src.stop(ctx.currentTime + 0.03); }
  if (holding && recording && playing && v.step >= 0 && v.layer === S.layer) {
    // up to the step the finger leaves in; rounding came out short, since fingers lift a little before the beat
    const cells = Math.ceil(stepAt(heardAt()) - Math.round(stepAt(v.t)) - 0.25);
    if (cells > 1 && cellAt(v.r, v.step) === 1) { drawLong(v.r, v.step, Math.min(total() - 1, v.step + cells - 1)); touch(); }
  }
}
const lightPad = (r, on) => { const b = $('padGrid').children[r]; if (b) b.classList.toggle('hit', on); };
function record(on) {
  if (on === recording) return;
  recording = on; $('rec').setAttribute('aria-pressed', on);
  if (on) { keep(); $('undo').disabled = false; $('redo').disabled = true; if (!wantPlay) $('play').click(); }
  padHint();
}
$('rec').onclick = () => { audio(); record(!recording); };
// Click plays the whole sound, Hold plays it only while the finger is down: always exactly one of the two
const playMode = hold => { if (hold === holding) return; for (const v of [...voices]) release(v); holding = hold; $('hold').setAttribute('aria-pressed', hold); $('click').setAttribute('aria-pressed', !hold); padHint(); };
$('hold').onclick = () => playMode(true);
$('click').onclick = () => playMode(false);
const padHint = () => { $('padHint').textContent = !padCount() ? 'Open a recording, or switch to Drums.' : recording ? 'Undo removes the take' : holding ? 'Sounds while held' : ''; if (screen === 'pads') $('deskHint').textContent = $('padHint').textContent; };
let padLayout = '';
function buildPads() {
  if (screen !== 'pads') return;
  const box = $('padGrid'), n = padCount(), side = box.clientWidth > box.clientHeight;
  const c = n <= 4 ? 2 : n <= 6 ? (side ? 3 : 2) : n <= 8 ? (side ? 4 : 2) : n <= 10 ? (side ? 5 : 2) : n <= 16 ? 4 : n <= 24 ? (side ? 6 : 4) : side ? 8 : 4;
  box.style.gridTemplate = `repeat(${Math.ceil(n / c)},minmax(0,1fr))/repeat(${c},minmax(0,1fr))`;
  const names = Array.from({ length: n }, (_, i) => S.layer ? S.drums[i].name : String(i + 1)), key = JSON.stringify([S.layer, names, S.layer ? hitIds : [clipNo, S.bounds, S.removed], box.clientWidth, box.clientHeight]);
  padHint();
  if (key === padLayout) return;
  padLayout = key;
  box.replaceChildren(...names.map((name, i) => {
    const b = document.createElement('button'), t = document.createElement('b'), cv = document.createElement('canvas'), off = gone(i); let v = null, timer = 0;
    b.className = off ? 'pad off' : 'pad'; b.style.setProperty('--c', off ? C.hi : colour(i, n)); t.textContent = name; b.setAttribute('aria-label', (S.layer ? name : 'Slice ' + name) + (off && !S.layer ? ', removed' : '')); b.append(cv, t);
    const up = () => { clearTimeout(timer); lightPad(i, false); if (v && holding) release(v); v = null; };
    b.onpointerdown = e => {
      e.preventDefault(); if (rightClick(e)) { openMenu(i, e); return; } if (e.button) return;
      b.setPointerCapture(e.pointerId); v = press(i); clearTimeout(timer);
      if (!holding && !recording) timer = setTimeout(() => { lightPad(i, false); openMenu(i, e); }, HOLD);
    };
    b.onpointerup = b.onpointercancel = up; b.oncontextmenu = e => e.preventDefault();
    b.onkeydown = e => { if ((e.key === 'Enter' || e.key === ' ') && !e.repeat) { e.preventDefault(); v = press(i); } };
    b.onkeyup = e => { if (e.key === 'Enter' || e.key === ' ') up(); };
    return b;
  }));
  [...box.children].forEach((b, i) => {        // the shape of each sound behind its name
    const [g, w, h] = fit(b.querySelector('canvas')); if (!w) return;
    const a = S.layer ? hits[i] : clip; if (!a || gone(i)) return;
    const len = a.L.length, p = peaks(a, S.layer ? 0 : S.bounds[i] * len, S.layer ? len : S.bounds[i + 1] * len, Math.floor(w)), top = Math.max(0.001, ...p);
    p.forEach((q, x) => { const v = Math.max(1, q / top * h * 0.6); rect(g, colour(i, n), x, h * 0.58 - v / 2, 1, v); });
  });
}
const KEYS = ['1234qwerasdfzxcv', '1234567890'], keyed = {};      // for a computer keyboard
addEventListener('keydown', e => { if (screen !== 'pads' || e.repeat || e.ctrlKey || e.metaKey || e.altKey || /INPUT|SELECT/.test(e.target.tagName)) return; const r = KEYS[S.layer].indexOf(e.key.toLowerCase()); if (r >= 0 && r < padCount() && e.key.length === 1) keyed[e.code] = [r, press(r)]; });
addEventListener('keyup', e => { const k = keyed[e.code]; if (k) { delete keyed[e.code]; lightPad(k[0], false); if (holding && k[1]) release(k[1]); } });

// ---- controls ----
const options = (el, list, text) => { el.replaceChildren(...list.map(v => new Option(text(v), v))); };
options($('slices'), [2, 4, 6, 8, 12, 16, 24, 32], v => v + ' slices');
options($('bars'), [1, 2, 3, 4, 6, 8], v => v + (v === 1 ? ' bar' : ' bars'));
const stepNames = () => options($('steps'), [4, 6, 8, 12, 16, 24, 32], v => v + (desk ? ' steps per bar' : ' steps'));
stepNames();
$('slices').onchange = e => { const n = +e.target.value; keep(); S.steps = S.steps.map(s => s < 0 ? s : clamp(Math.floor(s * n / S.slices), 0, n - 1)); S.slices = n; S.bounds = K.evenBounds(n); S.removed.fill(false); changed(); };
$('bars').onchange = e => { setBars(+e.target.value); changed(); };
$('steps').onchange = e => { setPer(+e.target.value); S.pages[S.layer] = 0; changed(); };
$('even').onclick = () => { keep(); S.bounds = K.evenBounds(S.slices); changed(); };
$('snap').onclick = () => { keep(); S.bounds = K.snapBounds(clip, S.slices); changed(); };
$('songFile').onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) openSong(f); };
$('drumFile').onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) openHit(S.track, f); };
for (const [id, tip] of Object.entries({ play: 'Play or stop (space bar)', openExport: 'Save the loop as WAV or MP3', even: 'Space the cuts evenly', snap: 'Move each cut to the strongest attack nearby', shuffle: 'Suggest a new pattern', undo: 'Undo (Ctrl+Z)', redo: 'Redo (Ctrl+Shift+Z)', clear: 'Empty the pattern', mute: "Silence this layer's pattern", link: 'Drag across steps to hold one long note, or click a step to join it to the one before', rec: 'Record what you play into the pattern. Undo removes the whole take', click: 'Play each sound to its end', hold: 'Play only while the pad is held down' })) $(id).title = tip;
addEventListener('dragover', e => e.preventDefault());
addEventListener('drop', e => { e.preventDefault(); const f = e.dataTransfer.files[0]; if (f) S.layer && $('gridBox').contains(e.target) ? openHit(clamp(Math.floor(at($('grid'), e)[1] / rowH()), 0, K.numDrums - 1), f) : openSong(f); });
$('sound').onchange = e => {
  const [kind, i] = e.target.value.split(':'), n = +i;
  if (kind === 'b') { keep(); setHit(S.track, n, K.drumNames[n]); S.drums[S.track].level = K.drumLevels[n]; }
  if (kind === 's') {
    const len = clip.L.length, a = Math.floor(S.bounds[n] * len), h = K.trimHit(clip.L, clip.R, a, Math.max(64, Math.floor(S.bounds[n + 1] * len) - a), clip.rate);
    if (h) { keep(); setHit(S.track, -1, 'Slice ' + (n + 1), h); S.drums[S.track].level = -4; }
  }
  if (!wantPlay) hearDrum(S.track);
  changed();
};
const slider = (id, get, set, text) => { $(id).oninput = e => { set(+e.target.value); $(id + 'Out').textContent = text(get()); touch(); }; $(id).ondblclick = () => {}; return () => { $(id).value = get(); $(id + 'Out').textContent = text(get()); }; };
const sliders = [
  slider('level', () => S.drums[S.track].level, v => { S.drums[S.track].level = v; }, v => v.toFixed(1) + ' dB'),
  slider('tune', () => S.drums[S.track].tune, v => { S.drums[S.track].tune = v; }, v => signed(v, ' st')),
  slider('deskFine', () => fx().fine, v => { fx().fine = v; }, v => signed(v, ' ct')),
  slider('deskOut', () => fx().output, v => { fx().output = v; }, v => v.toFixed(1) + ' dB'),
];
for (const [id, key] of [['deskFine', 'fine'], ['deskOut', 'output']]) $(id).ondblclick = () => { fx()[key] = fxDefaults(S.layer === 1)[key]; changed(); };
function setLayer(n) { if (n !== S.layer) for (const v of [...voices]) release(v); S.layer = n; sync(); }
// Sideways on a phone the buttons sit under the sound, which leaves the whole row to the bar tabs
const sideways = matchMedia('(orientation:landscape) and (min-width:560px) and (max-height:519px)');
const arrange = () => { const a = $('actions'), home = sideways.matches ? document.querySelector('.source') : document.querySelector('.edit'); if (a.parentNode !== home) home.append(a); };
sideways.addEventListener('change', arrange); arrange();
let screen = 'pattern';
const show = name => {
  screen = name; if (name !== 'pads') { record(false); for (const v of [...voices]) release(v); }
  $('app').classList.toggle('fxview', name === 'fx'); $('app').classList.toggle('padsview', name === 'pads');
  for (const [id, n] of [['viewPattern', 'pattern'], ['viewPads', 'pads'], ['viewFx', 'fx']]) $(id).setAttribute('aria-pressed', n === name);
  $('main').scrollTop = 0; if (name === 'pads') audio(); sync();
};
$('viewPattern').onclick = () => show('pattern');
$('viewPads').onclick = () => show('pads');
$('viewFx').onclick = () => show('fx');
$('tabSample').onclick = () => setLayer(0);
$('tabDrums').onclick = () => setLayer(1);
$('mute').onclick = () => { S.mute[S.layer] = !S.mute[S.layer]; changed(); };
$('bpm').onchange = e => { S.bpm = clamp(+e.target.value || S.bpm, 40, 220); changed(); };
$('bpm').onkeydown = e => { if (e.key === 'Enter') e.target.blur(); };
$('shuffle').onclick = () => { if (!S.layer && !clip) { say('Open a recording first, or switch to Drums.'); return; } keep(); S.layer ? shuffleDrums() : shuffleSample(); changed(); };
$('link').onclick = () => { S.link = !S.link; sync(); };
$('clear').onclick = () => { keep(); if (S.layer) for (const d of S.drums) d.steps.fill(-1); else S.steps.fill(-1); changed(); };
$('undo').onclick = goBack;
$('redo').onclick = goOn;
addEventListener('keydown', e => { if (!(e.ctrlKey || e.metaKey) || e.altKey || /INPUT/.test(e.target.tagName) || document.querySelector('dialog[open]')) return; const k = e.key.toLowerCase(); if (k === 'z') { e.preventDefault(); e.shiftKey ? goOn() : goBack(); } });
$('play').onclick = () => { if (wantPlay) stop(); else { audio(); wantPlay = true; render(); } $('play').textContent = wantPlay ? 'Stop' : 'Play'; $('app').classList.toggle('playing', wantPlay); paint(); };
addEventListener('keydown', e => { if (e.code === 'Space' && !/INPUT|SELECT|BUTTON/.test(e.target.tagName) && !document.querySelector('dialog[open]')) { e.preventDefault(); $('play').click(); } });

// ---- scroll bars that stay visible and can be dragged (phones hide their own) ----
const rails = [$('main'), $('gridBox')].map(box => {
  const rail = document.createElement('div'), thumb = document.createElement('i'); rail.className = 'rail'; rail.hidden = true; rail.append(thumb); box.after(rail);
  const place = () => { const t = Math.max(28, box.clientHeight ** 2 / box.scrollHeight); thumb.style.height = t + 'px'; thumb.style.top = box.scrollTop / Math.max(1, box.scrollHeight - box.clientHeight) * (rail.clientHeight - t) + 'px'; };
  const to = e => { const r = rail.getBoundingClientRect(), t = thumb.offsetHeight; box.scrollTop = (e.clientY - r.top - t / 2) / Math.max(1, r.height - t) * (box.scrollHeight - box.clientHeight); };
  rail.onpointerdown = e => { rail.setPointerCapture(e.pointerId); to(e); };
  rail.onpointermove = e => { if (rail.hasPointerCapture(e.pointerId)) to(e); };
  box.addEventListener('scroll', place, { passive: true });
  return () => { const need = getComputedStyle(box).overflowY === 'auto' && box.scrollHeight > box.clientHeight + 3; if (rail.hidden === need) rail.hidden = !need; if (need) place(); };
});

// ---- keeping everything in step ----
const say = t => { $('info').textContent = t; };
const info = () => {
  $('selInfo').textContent = (clip ? S.length.toFixed(2) + ' s' : '') + (song ? '\u2002 Drag to select. Scroll to zoom, Shift + scroll to move.' : '');
  if (desk) { say(clip ? S.name : ''); return; }
  phoneInfo();
};
const phoneInfo = () => say(clip ? S.length.toFixed(2) + ' s, ' + S.name : S.layer ? '' : 'Open a recording to chop');
let dirty = true, saveTimer = 0;
const paint = () => { dirty = true; };
function touch() { paint(); sendFx(); render(); renderPads(); clearTimeout(saveTimer); saveTimer = setTimeout(store, 600); }   // a value moved
function changed() { sync(); touch(); }                                                                // the layout may have changed too
function sync() {
  const d = S.layer === 1;
  info();
  $('app').classList.toggle('drums', d);
  $('overview').hidden = !desk && (d || !song);
  $('zoomIn').hidden = $('zoomOut').hidden = !song;
  $('tabSample').setAttribute('aria-pressed', !d); $('tabDrums').setAttribute('aria-pressed', d); $('mute').setAttribute('aria-pressed', S.mute[S.layer]);
  $('sampleTools').hidden = d; $('drumTools').hidden = $('hitTools').hidden = !d;
  $('link').setAttribute('aria-pressed', S.link);
  $('even').disabled = $('snap').disabled = !clip; $('undo').disabled = !undo.length; $('redo').disabled = !redo.length;
  $('slices').value = S.slices; $('bars').value = S.bars[S.layer]; $('steps').value = S.per[S.layer]; $('bpm').value = S.bpm;
  const cur = S.drums[S.track], group = (label, list) => { const g = document.createElement('optgroup'); g.label = label; g.append(...list); return g; };
  $('sound').replaceChildren(...(cur.builtIn < 0 ? [new Option(cur.name, 'own:0', true, true)] : []), group('Built-in', K.drumNames.map((n, i) => new Option(n, 'b:' + i, false, i === cur.builtIn))), ...(clip ? [group('From the sample layer', S.bounds.slice(1).map((_, i) => new Option('Slice ' + (i + 1), 's:' + i)))] : []));
  const k = cols(), parts = S.per[S.layer] / k, n = S.bars[S.layer] * parts;
  S.pages[S.layer] = clamp(S.pages[S.layer], 0, n - 1);
  $('pages').hidden = n < 2;
  $('pages').replaceChildren(...Array.from({ length: n }, (_, i) => { const b = document.createElement('button'); b.textContent = parts > 1 ? Math.floor(i / parts) + 1 + '.' + (i % parts + 1) : i + 1; b.setAttribute('aria-label', 'Bar ' + b.textContent); b.setAttribute('aria-pressed', i === S.pages[S.layer]); b.onclick = () => { S.pages[S.layer] = i; sync(); }; return b; }));
  const tab = $('pages').children[S.pages[S.layer]]; if (tab) $('pages').scrollLeft = tab.offsetLeft - $('pages').offsetLeft - 34;
  const empty = d ? S.drums.every(t => t.steps.every(s => s < 0)) : S.steps.every(s => s < 0);
  $('empty').textContent = empty && (d || clip) ? 'Tap the grid to place ' + (d ? 'hits' : 'slices') + ', or press Shuffle.' : '';
  $('deskHint').textContent = screen === 'pads' ? $('padHint').textContent : empty ? (d || clip ? 'Click the grid to place ' + (d ? 'hits' : 'slices') + ', or press Shuffle.' : '') : '';
  buildPads(); renderPads();
  rails.forEach(f => f()); sliders.forEach(f => f()); knobs.forEach(f => f()); paint();
}
let lastStep = -1;
function frame() {
  const p = barNow(), now = p < 0 ? -1 : Math.floor(p * S.per[S.layer] + 1e-6) % total();
  if (dirty || now !== lastStep) {
    if (screen === 'pads') [...$('padGrid').children].forEach((b, i) => b.classList.toggle('now', now >= 0 && !S.mute[S.layer] && !gone(i) && cellAt(i, now) > 0));
    if (dirty) drawOverview();
    drawWave(now); drawGrid(now); if (dirty) rails.forEach(f => f());
    const pg = now < 0 ? -1 : Math.floor(now / cols());
    [...$('pages').children].forEach((b, i) => b.classList.toggle('now', i === pg));
  }
  if (dirty || playing) drawFilter();
  dirty = false; lastStep = now;
  requestAnimationFrame(frame);
}
function chooseLayout() {
  // a computer keeps this layout even in a low window (Windows at 150 % leaves about 540 px): it gets flatter, and scrolls only below 500 px
  const phone = /Android|iPhone|iPad|iPod/.test(navigator.userAgent), on = !phone && matchMedia('(any-pointer:fine)').matches && innerWidth >= 735, was = desk;
  desk = on;
  Y = on ? clamp(innerHeight / 761, 0.66, 1.6) : 1; X = on ? clamp(innerWidth / 980, 0.75, Y * 1.6) : 1; U = on ? Math.min(X, Y * 1.2) : 1;
  if (on) Y = Math.min(Y, X * 1.15);                                                       // a tall, narrow window: do not stretch downwards
  if (on) U = Math.min(U, Y * 1.2);
  $('app').classList.toggle('desk', on); document.documentElement.classList.toggle('deskpage', on);
  for (const [k, v] of [['--x', X], ['--y', Y], ['--u', U], ['--k', Math.min(X, Y)], ['--top', Math.max(0, (innerHeight - 761 * Y) / 2)]]) $('app').style.setProperty(k, v + 'px');
  $('deskSliders').hidden = !on;
  if (on !== was) { stepNames(); padLayout = ''; if (on && screen === 'fx') { show('pattern'); return; } }
  sync();
}
addEventListener('resize', chooseLayout);
const resized = new ResizeObserver(() => sync()); resized.observe($('gridBox')); resized.observe($('app'));
if (document.fonts) document.fonts.ready.then(paint);

// ---- export ----
let ready = null;                              // rendered file, waiting for the tap that saves it
const saver = window.claude && window.claude.use ? window.claude.use('downloads') : Promise.resolve(null);
const crcTable = Uint32Array.from({ length: 256 }, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xedb88320 ^ (n >>> 1) : n >>> 1; return n >>> 0; });
function zip(name, data) {                     // a plain, uncompressed zip holding one file
  const u = new Uint8Array(data), nm = new TextEncoder().encode(name); let c = 0xffffffff;
  for (let i = 0; i < u.length; i++) c = crcTable[(c ^ u[i]) & 255] ^ (c >>> 8);
  c = (c ^ 0xffffffff) >>> 0;
  const now = new Date(), time = now.getHours() << 11 | now.getMinutes() << 5 | now.getSeconds() >> 1, date = (now.getFullYear() - 1980) << 9 | (now.getMonth() + 1) << 5 | now.getDate();
  const common = [[2, 20], [2, 0x800], [2, 0], [2, time], [2, date], [4, c], [4, u.length], [4, u.length], [2, nm.length], [2, 0]];
  const bytes = f => { const b = new DataView(new ArrayBuffer(f.reduce((a, [s]) => a + s, 0))); let o = 0; for (const [s, v] of f) { s === 2 ? b.setUint16(o, v, true) : b.setUint32(o, v, true); o += s; } return b.buffer; };
  const head = bytes([[4, 0x04034b50], ...common]), dir = bytes([[4, 0x02014b50], [2, 20], ...common, [2, 0], [2, 0], [2, 0], [4, 0], [4, 0]]);
  return new Blob([head, nm, u, dir, nm, bytes([[4, 0x06054b50], [2, 0], [2, 0], [2, 1], [2, 1], [4, dir.byteLength + nm.length], [4, head.byteLength + nm.length + u.length], [2, 0]])]);
}
const exportable = () => { const c = config(true); return c.sample || c.drum; };
function exInfo() {
  ready = null; $('save').textContent = 'Render'; $('save').disabled = !exportable();
  const mp3 = $('type').value === 'MP3', bars = config(true).bars;
  $('bitsBox').hidden = mp3; $('kbpsBox').hidden = !mp3;
  $('exInfo').textContent = bars + (bars === 1 ? ' bar' : ' bars') + ' at ' + S.bpm.toFixed(1) + ' BPM, ' + (bars * 240 / S.bpm * $('repeat').value).toFixed(2) + ' s';
  $('exInfo').textContent += mp3 ? '. MP3 made with LAME (lame.sourceforge.net).' : '';
  $('exStatus').textContent = exportable() ? '' : 'Both layers are empty or muted.';
}
$('openExport').onclick = () => { exInfo(); $('exporter').showModal(); };
const about = async () => {
  $('exporter').close(); $('about').showModal();
  if (!$('aboutText').textContent) $('aboutText').textContent = await fetch('THIRD-PARTY-LICENSES.txt').then(r => r.ok ? r.text() : Promise.reject()).catch(() => 'Could not load the licence text. Kizami is under the GNU GPL v3: gnu.org/licenses/gpl-3.0.html');
};
$('openAbout').onclick = $('aboutTop').onclick = $('logo').onclick = about;
$('aboutClose').onclick = () => $('about').close();
$('exClose').onclick = () => $('exporter').close();
for (const id of ['type', 'bits', 'kbps', 'rate', 'repeat']) $(id).onchange = exInfo;
$('save').onclick = async () => {
  if (ready) return deliver();
  $('save').disabled = true; $('exStatus').textContent = 'Rendering...';
  const id = ++jobId, mp3 = $('type').value === 'MP3';
  const m = await new Promise(ok => { jobs[id] = ok; worker.postMessage({ type: 'export', id, cfg: config(true), mp3, rate: +$('rate').value, bits: +$('bits').value, kbps: +$('kbps').value, repeats: +$('repeat').value }); });
  const base = ((S.name.replace(/\.[^.]+$/, '') || 'Kizami') + ' ' + Math.round(S.bpm) + ' BPM').replace(/[\\/:*?"<>|]/g, '');
  if (!m.file) { $('exStatus').textContent = 'Could not make the file. Try WAV.'; $('save').disabled = false; return; }
  ready = { name: base, ext: mp3 ? '.mp3' : '.wav', file: m.file };
  const over = 20 * Math.log10(Math.max(1e-6, m.peak));
  $('exStatus').textContent = over > 3 ? 'Ready, but limited by ' + over.toFixed(1) + ' dB. Lower OUTPUT.' : 'Ready to save.';
  $('save').textContent = 'Save'; $('save').disabled = false;
};
async function deliver() {
  const { name, ext, file } = ready, d = await saver;
  if (!d && window.top === window) {           // opened outside Claude: an ordinary download
    const a = document.createElement('a'); a.href = URL.createObjectURL(new Blob([file])); a.download = name + ext; a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 60000); $('exStatus').textContent = 'Saved.'; return;
  }
  if (!d) { $('exStatus').textContent = 'Saving is not available in this view.'; return; }
  try {
    const mp3 = ext === '.mp3';              // pages may save mp3 directly, but wav only inside a zip
    await d.save(mp3 ? { filename: name + ext, data: new Blob([file]) } : { filename: name + '.zip', data: zip(name + ext, file) });
    $('exStatus').textContent = mp3 ? 'Saved.' : 'Saved as a zip. Open it to get the WAV.';
  } catch (e) {
    $('exStatus').textContent = { declined: 'Not saved.', rate_limited: 'Wait a moment, then try again.', too_large: 'Too large. Choose fewer repeats.', host_unavailable: 'This app cannot save files. Open this page in a browser.' }[e.code] || 'Saving is not available in this view.';
  }
}

// ---- remember the work in this browser ----
const db = new Promise(ok => { try { const r = indexedDB.open('kizami', 1); r.onupgradeneeded = () => r.result.createObjectStore('s'); r.onsuccess = () => ok(r.result); r.onerror = () => ok(null); } catch { ok(null); } });
async function store() { const d = await db; if (!d) return; try { d.transaction('s', 'readwrite').objectStore('s').put({ state: JSON.parse(JSON.stringify(S)), clip, hits: hits.map((h, i) => S.drums[i].builtIn < 0 ? h : null) }, 'last'); } catch { /* storage full or blocked: carry on without it */ } }
addEventListener('pagehide', store);
document.addEventListener('visibilitychange', () => { if (document.hidden) store(); });
(async () => {
  let was = null;
  const d = await db;
  if (d) was = await new Promise(ok => { try { const r = d.transaction('s').objectStore('s').get('last'); r.onsuccess = () => ok(r.result); r.onerror = () => ok(null); } catch { ok(null); } });
  if (was && was.state && !song) { Object.assign(S, was.state); if (!Array.isArray(S.bars)) { S.bars = [S.bars, S.bars]; S.pages = [0, 0]; delete S.page; } if (!Array.isArray(S.per)) S.per = [S.per, S.per];
    for (const f of S.fx) f.reverb = f.reverb || 0;
    while (S.drums.length < K.numDrums) { const i = S.drums.length; S.drums.push({ name: K.drumNames[i], builtIn: i, level: K.drumLevels[i], tune: 0, steps: Array(S.drums[0].steps.length).fill(-1) }); }
    clip = was.clip; if (clip) sendClip(); }
  S.drums.forEach((t, i) => t.builtIn === -2 ? setHit(i, -2, 'Empty') : t.builtIn < 0 && was && was.hits[i] ? setHit(i, -1, t.name, was.hits[i]) : setHit(i, Math.max(0, t.builtIn), K.drumNames[Math.max(0, t.builtIn)]));
  chooseLayout(); requestAnimationFrame(frame);
})();
}
