// Kizami. Copyright (C) 2026 Sakamoto Mahito (坂本真人)
// SPDX-License-Identifier: GPL-3.0-or-later
'use strict';
{
const $ = id => document.getElementById(id);
const C = { chrome: '#22252a', pad: '#1d2024', display: '#0e1012', beat: '#15181b', line: '#2c3036', hi: '#474d55', text: '#d3d6da', dim: '#9aa0a9', wave: '#a9afb7', accent: '#e2b04a' };
const HUES = ['#c79a52', '#c87a55', '#b9606d', '#9a72ab', '#6f82c2', '#579cb8', '#5da68b', '#93a65b'];
const DRUM_HUES = ['#c79a52', '#c87a55', '#b9606d', '#ae6a94', '#8f76b5', '#6f82c2', '#579cb8', '#55a5a0', '#6ba678', '#98a758'];
const { SAMPLE, DRUM, BASS, SAMPLE2 } = K, LAYERS = [SAMPLE, DRUM, BASS, SAMPLE2];
const drum = (l = S.layer) => l === DRUM, bass = (l = S.layer) => l === BASS;
const colour = (i, n) => bass() ? HUES[Math.floor(i % 12 * 8 / 12)] : drum() ? DRUM_HUES[i] : HUES[clamp(Math.floor(i * 8 / Math.max(1, n)), 0, 7)];
const fxDefaults = l => ({ pitch: 0, fine: 0, gate: l === DRUM ? 1 : 0.85, low: 1, high: 0, pump: l === DRUM ? 0 : 0.5, drive: l === DRUM || l === BASS ? 0 : 0.2, reverb: 0, output: l === DRUM || l === BASS ? -3 : 0 });

// ---- state ----
// Lists with four entries are in the order of LAYERS. Sample and Sample2 each have a recording and cuts of their own
const newSource = () => ({ name: '', slices: 8, bounds: K.evenBounds(8), start: 0, length: 4, removed: Array(K.maxSlices).fill(false) });
const S = {
  bpm: 120, bars: [1, 1, 1, 1], per: [16, 16, 16, 16], pages: [0, 0, 0, 0], fx: LAYERS.map(fxDefaults), mute: [false, false, false, false], layer: 0, track: 0, link: false,
  src: [newSource(), newSource()], steps: LAYERS.map(l => drum(l) ? null : Array(16).fill(-1)), bass: { sound: 1, root: 0, minor: false, all: false },
  drums: K.drumNames.slice(0, K.numDrums).map((name, i) => ({ name, builtIn: i, level: K.drumLevels[i], tune: 0, steps: Array(16).fill(-1) })),
  xy: { types: [0, -1], newer: 0, mute: false, bars: 1, motion: [0, 1].map(() => Array(K.motionPerBar).fill(0)) },       // the FX page: effects on the left and right, and recorded moves, one number per point
  mix: { bars: 1, tracks: LAYERS.map(() => Array(K.motionPerBar).fill(0)) },         // recorded fader and mute moves, one list per layer
};
// The recordings themselves: the whole song, the chosen part, how often it changed, and the part of the song in view
const tapes = [0, 1].map(() => ({ song: null, clip: null, no: 0, view: { a: 0, len: 1, peaks: null, key: '', top: 1 } }));
const which = (l = S.layer) => l === SAMPLE2 ? 1 : 0, src = l => S.src[which(l)], tape = l => tapes[which(l)];   // Bass and Drums show the first one
let undo = [], redo = [];
const hits = Array(K.numDrums).fill(null);              // decoded audio per drum row
const gone = r => drum() ? !hits[r] : !bass() && src().removed[r];   // a sound the user took away
// On a computer the page is laid out like the standalone app: 980 x 761 units. One unit is X pixels across and Y down; U scales the type
let desk = false, U = 1, X = 1, Y = 1;
const total = (l = S.layer) => S.bars[l] * S.per[l];    // steps in one layer
// Bass notes count semitones up from C0. In a key only its own notes are listed, with any others already in use
const SHARPS = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'], FLATS = ['C', 'Db', 'D', 'Eb', 'E', 'F', 'Gb', 'G', 'Ab', 'A', 'Bb', 'B'];
// Spelling follows the circle of fifths. F# and Gb have six signs each; Gb goes with Eb minor, which is written more often than D# minor
const names = root => [1, 3, 5, 6, 8, 10].includes(root) ? FLATS : SHARPS, keyName = root => names(root)[root] + ' major (' + names(root)[(root + 9) % 12] + ' minor)';
const MAJOR = [0, 2, 4, 5, 7, 9, 11], MINOR = [0, 2, 3, 5, 7, 8, 10];
const noteName = n => names(S.bass.root)[n % 12] + Math.floor(n / 12), inKey = (b, n) => (b.minor ? MINOR : MAJOR).includes((n - b.root + 12) % 12);
const bassNotes = used => Array.from({ length: K.bassNotes }, (_, n) => n).filter(n => S.bass.all || inKey(S.bass, n) || (used && S.steps[BASS].includes(n)));
function moveToKey(n, from, to) {              // keep each note's place in the scale
  const rel = n - from.root + 24, pc = rel % 12, a = from.minor ? MINOR : MAJOR, b = to.minor ? MINOR : MAJOR;
  let d = 6; while (a[d] > pc) d--;
  let shift = to.root - from.root; if (shift > 6) shift -= 12; if (shift < -5) shift += 12;
  let m = from.root + shift + (Math.floor(rel / 12) - 2) * 12 + b[d] + pc - a[d];
  while (m < 0) m += 12; while (m >= K.bassNotes) m -= 12;
  return m;
}
const lcm = (a, b) => { let x = a, y = b; while (y) [x, y] = [y, x % y]; return a / x * b; };

// ---- audio ----
const V = new URL(document.currentScript.src).search;      // the website adds a version here, so an update is never mixed with old files
const worker = new Worker('engine.js' + V);
let ctx = null, analyser = null, master = null, playing = null, wantPlay = false, busy = false, stale = false, jobs = {}, jobId = 0, lastJob = '';
const touchXy = [0, 1].map(() => ({ on: false, x: 0.5, y: 0.5 })); let holdXy = false, shift = false; const byShift = [false, false];   // fingers on the left and right half
let padBus = null;                             // pads join the mix here, so the XY effects reach them too
let fxNode;                                    // effects on the audio thread; null where the browser has none, undefined until known

function audio() {
  if (!ctx) {
    if (navigator.audioSession) navigator.audioSession.type = 'playback';   // iPhone: play even with the silent switch on
    ctx = new (window.AudioContext || window.webkitAudioContext)();
    analyser = ctx.createAnalyser(); analyser.fftSize = 4096; analyser.smoothingTimeConstant = 0.6;
    // loop and pads together can pass full scale, so round off only the very top
    const halve = ctx.createGain(), soft = ctx.createWaveShaper(), curve = new Float32Array(8193);
    curve.forEach((_, i) => { const v = (i / 4096 - 1) * 2, a = Math.abs(v); curve[i] = a <= 0.95 ? v : Math.sign(v) * (0.95 + 0.05 * Math.tanh((a - 0.95) / 0.05)); });
    padBus = ctx.createGain(); padBus.channelCount = 2; padBus.channelCountMode = 'explicit'; padBus.connect(halve);
    halve.gain.value = 0.5; soft.curve = curve; halve.connect(soft).connect(ctx.destination);
    master = halve; analyser.connect(master);
    const start = async () => {
      await ctx.audioWorklet.addModule('engine.js' + V);
      const n = new AudioWorkletNode(ctx, 'kizami-fx', { numberOfInputs: K.numLayers + 1, outputChannelCount: [2], channelCount: 2, channelCountMode: 'explicit', processorOptions: { fx: S.fx } });
      n.connect(analyser); return n;
    };
    Promise.race([start(), new Promise((_, no) => setTimeout(no, 3000))]).catch(() => null).then(n => { fxNode = n || null; if (n) { padBus.disconnect(); padBus.connect(n, 0, K.numLayers); n.port.onmessage = ({ data }) => { data.forEach((v, i) => { peaksNow[i] = Math.max(peaksNow[i], v); }); if (screen === 'mix') { falling = true; wake(); } }; } sendFx(); sendXy(); sendMotion(); sendMix(true); render(); });
  }
  if (ctx.state !== 'running') ctx.resume();
  restLater();
  return ctx;
}
// With nothing to play for a while, the audio thread is put to rest. The next sound wakes it
let restTimer = 0;
function restLater() {
  clearTimeout(restTimer);
  restTimer = setTimeout(() => { if (playing || wantPlay || (holding && voices.size) || touchXy.some(t => t.on)) restLater(); else ctx.suspend(); }, 20000);
}
const sendFx = () => { if (fxNode) fxNode.port.postMessage({ fx: S.fx }); sendMix(); };
// ---- mixer moves. A fader or mute that is touched wins over its recording until the timeline starts again ----
const live = LAYERS.map(() => ({ held: 0, latched: 0 })), peaksNow = [0, 0, 0, 0];
let take = null, mixPoint = -1;                // levels from before a take: whatever is not touched keeps them
const hasMute = l => S.mix.tracks[l].some(K.hasMute), hasMix = () => S.mix.tracks.some(t => t.some(Boolean));
function sendMix(tracks, touched, bits = 0) {
  if (fxNode) fxNode.port.postMessage({ meters: screen === 'mix', mix: LAYERS.map(l => ({ db: S.fx[l].output, mute: S.mute[l], baseDb: take ? take[l].db : S.fx[l].output, baseMute: take ? take[l].mute : S.mute[l], mixing: !!take, held: live[l].held, touch: l === touched ? bits : 0, ...(tracks ? { track: S.mix.tracks[l], hasFader: S.mix.tracks[l].some(K.hasFader), hasMute: hasMute(l) } : {}) })) });
}
function touchMix(l, bits) { if (playing) live[l].latched |= bits; recordMix(); sendMix(false, l, bits); }
function recordMix() {                         // follow the loop, and write what is touched into every point passed
  if (!playing) { for (const v of live) v.latched = 0; mixPoint = -1; return; }
  const n = S.mix.tracks[0].length, k = Math.floor(barNow() * K.motionPerBar) % n;
  const write = (a, b) => { if (take) LAYERS.forEach(l => { const t = S.mix.tracks[l], on = live[l].latched; if (on) for (let i = a; i <= b; i++) { if (on & K.FADER) t[i] = K.withFader(t[i], S.fx[l].output); if (on & K.MUTE) t[i] = K.withMute(t[i], S.mute[l]); } }); };
  if (mixPoint >= 0 && k < mixPoint) { write(mixPoint + 1, n - 1); for (const v of live) v.latched = v.held; write(0, k); }
  else write(mixPoint < 0 || k === mixPoint ? k : mixPoint + 1, k);
  mixPoint = k;
}
function mixNow(l) {                           // what a layer is set to at this moment
  const t = S.mix.tracks[l], v = playing ? t[Math.floor(barNow() * K.motionPerBar) % t.length] : 0, own = playing ? live[l].latched : 3, base = take ? take[l] : { db: S.fx[l].output, mute: S.mute[l] };
  return { db: own & K.FADER ? S.fx[l].output : K.hasFader(v) ? K.faderOf(v) : base.db, mute: own & K.MUTE ? S.mute[l] : K.hasMute(v) ? K.muteOf(v) : base.mute };
}
const heldXy = () => touchXy.map((t, k) => t.on && S.xy.types[k] >= 0 ? { type: S.xy.types[k], x: t.x, y: t.y } : null), moves = () => !S.xy.mute && S.xy.motion.some(m => m.some(Boolean));
const sendXy = () => { if (fxNode) fxNode.port.postMessage({ xy: heldXy().map((p, k) => p || { type: -1, x: touchXy[k].x, y: touchXy[k].y }), tempo: 240 / S.bpm }); };
const sendMotion = () => { if (fxNode) fxNode.port.postMessage({ motion: moves() ? S.xy.motion : null }); };
const config = forExport => {
  const layers = LAYERS.map(l => {
    if (S.mute[l] && !take && !hasMute(l)) return null;      // a layer with recorded mutes keeps running and is silenced by its fader
    const c = { bars: S.bars[l], per: S.per[l], fx: S.fx[l] };
    if (drum(l)) return S.drums.some((d, i) => hits[i] && d.steps.some(s => s >= 0)) ? { ...c, drums: S.drums.map(({ steps, level, tune }) => ({ steps, level, tune })) } : null;
    if (bass(l)) return S.steps[l].some(s => s >= 0) ? { ...c, steps: S.steps[l], sound: S.bass.sound } : null;
    const steps = S.steps[l].map(s => s >= 0 && src(l).removed[s] ? -1 : s);
    return tape(l).clip && steps.some(s => s >= 0) ? { ...c, steps, bounds: src(l).bounds } : null;
  });
  // the loop is as long as it takes for all layers to come round together
  const held = heldXy(), any = held.some(Boolean), xy = (forExport || !fxNode) && (any || moves()) ? { held, motion: S.xy.mute ? S.xy.motion.map(() => [0]) : S.xy.motion } : null;
  const mix = (forExport || !fxNode) && hasMix() ? S.mix.tracks : null, levels = LAYERS.map(l => ({ db: S.fx[l].output, mute: S.mute[l] }));
  return { bpm: S.bpm, layers, xy, mix, levels, bars: [...LAYERS.filter(l => !forExport || layers[l]).map(l => S.bars[l]), ...(!forExport || (xy && moves()) ? [S.xy.bars] : []), ...(!forExport || mix ? [S.mix.bars] : [])].reduce(lcm, 1) };
};
function render() {                            // one job at a time; the newest settings win
  if (!wantPlay || fxNode === undefined) return;
  if (busy) { stale = true; return; }
  const cfg = config(), live = !!fxNode; if (live) cfg.levels = [];
  if (live) for (const p of cfg.layers) if (p) p.fx = { pitch: p.fx.pitch, fine: p.fx.fine, gate: p.fx.gate };   // the rest is done live
  const key = JSON.stringify([cfg, tapes.map(t => t.no), hitIds]); stale = false;
  if (key === lastJob) return;
  busy = true; lastJob = key;
  worker.postMessage({ type: 'loop', cfg, live, have: playing ? Object.values(playing.parts).map(p => p.no) : [], rate: ctx.sampleRate, id: ++jobId });
  jobs[jobId] = { bars: cfg.bars, live };
}
worker.onmessage = ({ data: m }) => {
  if (m.type === 'export' || m.type === 'pads') { jobs[m.id](m); delete jobs[m.id]; return; }
  if (m.type === 'sound') { builtInSound(m.builtIn).take(m); paint(); return; }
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
    const was = old && old.parts[p.layer];
    if (!p.L && was && was.no === p.no) { parts[p.layer] = was; continue; }
    if (!p.L) { lastJob = ''; stale = true; continue; }
    const buf = ctx.createBuffer(2, p.L.length, sr), src = ctx.createBufferSource(), g = ctx.createGain();
    buf.copyToChannel(p.L, 0); buf.copyToChannel(p.R, 1);
    src.buffer = buf; src.loop = true; src.connect(g);
    live ? g.connect(fxNode, 0, p.layer) : g.connect(analyser);
    src.start(at, Math.round((at - t0) * sr) % p.L.length / sr);
    g.gain.setValueAtTime(old ? 0 : 1, at); if (old) g.gain.linearRampToValueAtTime(1, at + fade);
    parts[p.layer] = { no: p.no, src, g };
  }
  if (old) for (const [k, p] of Object.entries(old.parts)) if (parts[k] !== p) fadeOut(p, at, fade);
  playing = { parts, t0, bar, bars };
  if (live) fxNode.port.postMessage({ clock: { at, t0, bar } });
}
function stop() {
  wantPlay = false; lastJob = ''; record(false); if (ctx) restLater();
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
const hearSlice = i => { const { clip } = tape(), { bounds, removed } = src(), f = fx(); if (clip && !removed[i]) hear(clip, bounds[i] * clip.L.length, bounds[i + 1] * clip.L.length, Math.pow(2, (f.pitch + f.fine / 100) / 12), 20 * Math.log10(K.sliceGains(clip, bounds)[i]) + f.output); };
function bassSound(sound, n, time, rate) {     // one note, computed here
  const v = K.bassVoice(sound, K.bassLowest + n, rate), L = new Float32Array(Math.floor(time * rate)), end = 0.012 * rate;
  for (let i = 0; i < L.length; i++) L[i] = v.tick(1) * Math.min(1, (i + 1) / (0.003 * rate), (L.length - i) / end);
  return { L, R: L, rate };
}
function hearBass(n, time = 0.3) {             // on the audio thread, through the layer's effects. time -1 is until it is let go
  audio();
  if (fxNode) fxNode.port.postMessage({ note: { sound: S.bass.sound, pitch: n, time } });
  else { const a = bassSound(S.bass.sound, n, time < 0 ? 1.5 : time, ctx.sampleRate); hear(a, 0, a.L.length, Math.pow(2, (S.fx[BASS].pitch + S.fx[BASS].fine / 100) / 12), S.fx[BASS].output); }
}
const hearRow = r => drum() ? hearDrum(r) : bass() ? hearBass(r) : hearSlice(r);
const hearDrum = i => hits[i] && hear(hits[i], 0, hits[i].L.length, Math.pow(2, (S.drums[i].tune + S.fx[1].pitch + S.fx[1].fine / 100) / 12), S.drums[i].level + S.fx[1].output);

// ---- loading ----
async function decode(file) {
  const O = window.OfflineAudioContext || window.webkitOfflineAudioContext, data = await file.arrayBuffer();
  const b = await new Promise((ok, no) => { const p = new O(2, 1, 44100).decodeAudioData(data, ok, no); if (p) p.then(ok, no); });
  return { L: b.getChannelData(0), R: b.getChannelData(b.numberOfChannels > 1 ? 1 : 0), rate: b.sampleRate };
}
const bad = "Can't open this file. Try WAV, MP3, M4A or FLAC.";
async function openSong(file) {
  const l = S.layer === SAMPLE2 ? SAMPLE2 : SAMPLE, t = tape(l), s = src(l);
  say('Loading...');
  try {
    const song = await decode(file);
    if (song.L.length < 64) throw 0;
    t.song = song;
  } catch { say(bad); return; }
  s.name = file.name;
  const dur = t.song.L.length / t.song.rate;
  t.view.a = 0; t.view.len = dur; t.view.peaks = null;
  s.length = Math.min(4, dur); s.start = clamp(dur * 0.2, 0, dur - s.length);
  setLayer(l); select();
}
function select() {                            // copy the chosen range out of the song
  const s = src(), t = tape(), { song } = t;
  const a = Math.floor(s.start * song.rate), n = Math.max(64, Math.min(song.L.length - a, Math.floor(s.length * song.rate)));
  t.clip = { L: song.L.slice(a, a + n), R: song.R.slice(a, a + n), rate: song.rate };
  s.bounds = K.evenBounds(s.slices); s.removed.fill(false);
  sendClip(which()); changed();
}
const hitIds = Array(K.numDrums).fill(0);
const sendClip = k => { tapes[k].no++; worker.postMessage({ type: 'clip', index: k, clip: tapes[k].clip }); };
// Built-in sounds come from the worker. Should one be needed sooner, it is computed here
const builtIns = {};
function builtInSound(t) {
  if (builtIns[t]) return builtIns[t];
  let made = null; const get = () => made || (made = K.synthDrum(t));
  return builtIns[t] = { rate: 48000, hat: t === 3 || t === 4, get L() { return get().L; }, get R() { return get().R; }, take(m) { made = made || m; } };
}
function setHit(i, builtIn, name, data) {      // built-in number, -1 for a sound of your own, -2 for none
  hits[i] = data || (builtIn < 0 ? null : builtInSound(builtIn)); hitIds[i]++;
  Object.assign(S.drums[i], { name, builtIn });
  worker.postMessage({ type: 'drum', index: i, clip: builtIn < 0 ? hits[i] : null, builtIn });
}
function removeSound(r) {
  keep();
  if (drum()) setHit(r, -2, 'Empty'); else src().removed[r] = !src().removed[r];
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
const snap = () => ({ p: JSON.stringify({ xy: [S.xy.bars, S.xy.motion], mix: S.mix, bars: S.bars, per: S.per, steps: S.steps, bass: S.bass, drums: S.drums.map(d => d.steps), src: S.src.map(({ slices, bounds, removed }) => ({ slices, bounds, removed })) }), clips: tapes.map(t => t.no), hits: hits.slice(), meta: S.drums.map(({ name, builtIn, level, tune }) => ({ name, builtIn, level, tune })) });
const same = (a, b) => a.p === b.p && a.clips.every((c, i) => c === b.clips[i]) && a.hits.every((h, i) => h === b.hits[i]);
function keep() { redo = []; const s = snap(); if (!undo.length || !same(undo.at(-1), s)) undo.push(s); if (undo.length > 50) undo.shift(); }
function restore(s) {
  const q = JSON.parse(s.p);
  S.src.forEach((d, k) => {                    // after choosing another range, the cuts follow the new sound
    const o = q.src[k];
    if (s.clips[k] === tapes[k].no) { d.bounds = o.bounds; d.removed = o.removed; } else if (o.slices !== d.slices) { d.bounds = K.evenBounds(o.slices); d.removed.fill(false); }
    d.slices = o.slices;
  });
  Object.assign(S, { bars: q.bars, per: q.per, steps: q.steps, bass: q.bass });
  [S.xy.bars, S.xy.motion] = q.xy; S.mix = q.mix; sendMotion(); sendMix(true);
  q.drums.forEach((v, i) => { S.drums[i].steps = v; });
  s.hits.forEach((h, i) => { if (h !== hits[i]) { setHit(i, s.meta[i].builtIn, s.meta[i].name, h); Object.assign(S.drums[i], s.meta[i]); } });
  changed();
}
function goBack() { const now = snap(); while (undo.length && same(undo.at(-1), now)) undo.pop(); if (!undo.length) { sync(); return; } redo.push(now); restore(undo.pop()); }
function goOn() { if (!redo.length) return; undo.push(snap()); restore(redo.pop()); }
// Notes: a step holds a slice number, a bass note (or 1 for a drum), -1 for a rest, or HELD when joined to the step before
const HELD = K.HELD, lane = r => drum() ? S.drums[r].steps : S.steps[S.layer], mark = r => drum() ? 1 : r;
const headOf = (v, i) => { while (i >= 0 && v[i] === HELD) i--; return i >= 0 && v[i] >= 0 ? i : -1; };
const dropTail = (v, i) => { for (let k = i + 1; k < v.length && v[k] === HELD; k++) v[k] = -1; };
const cellAt = (r, i) => { const v = lane(r); if (i < 0 || i >= v.length) return 0; const h = headOf(v, i); return h < 0 || (!drum() && v[h] !== r) ? 0 : h === i ? 1 : 2; };   // 0 empty, 1 start, 2 held
function place(r, i) { const v = lane(r); dropTail(v, i); v[i] = mark(r); }
function erase(r, i) { if (!cellAt(r, i)) return; const v = lane(r), h = headOf(v, i); dropTail(v, h); v[h] = -1; }
function join(r, i) {                          // tap in Link mode: join to the step before, or split again
  const v = lane(r), now = cellAt(r, i);
  if (now === 2) v[i] = mark(r);
  else if (cellAt(r, i - 1)) { if (!now) dropTail(v, i); v[i] = HELD; }
  else if (!now) place(r, i);
}
function drawLong(r, a, b) { const v = lane(r); if (a > b) [a, b] = [b, a]; dropTail(v, b); v[a] = mark(r); for (let k = a + 1; k <= b; k++) v[k] = HELD; }
function setBars(n) { keep(); const more = v => Array.from({ length: n * S.per[S.layer] }, (_, i) => v[i % v.length]); if (drum()) for (const d of S.drums) d.steps = more(d.steps); else S.steps[S.layer] = more(S.steps[S.layer]); S.bars[S.layer] = n; }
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
  if (drum()) for (const d of S.drums) d.steps = remap(d.steps); else S.steps[S.layer] = remap(S.steps[S.layer]);
  S.per[S.layer] = n;
}
const rnd = n => Math.floor(Math.random() * n), chance = c => Math.random() < c;
// Shuffle uses no forms and no repeats: every step is decided on its own, and so is how busy the result is
function shuffleNotes(list) {
  const l = S.layer;
  do { const density = 0.15 + 0.8 * Math.random(); S.steps[l] = S.steps[l].map(() => chance(density) ? list[rnd(list.length)] : -1); } while (S.steps[l].every(s => s < 0));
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
// Whatever stays the same between frames is drawn once, on a canvas of its own, and copied from there
const stills = {};
function still(slot, g, w, h, key, draw) {
  const m = g.canvas; key += '|' + [m.id, m.width, m.height, document.fonts ? document.fonts.status : ''];
  const s = stills[slot] || (stills[slot] = { c: document.createElement('canvas'), key: '' });
  if (s.key !== key) {
    s.key = key; if (s.c.width !== m.width || s.c.height !== m.height) { s.c.width = m.width; s.c.height = m.height; }
    const q = s.c.getContext('2d'); q.setTransform(g.getTransform()); q.clearRect(0, 0, w, h); q.font = g.font; q.textBaseline = 'middle'; q.textAlign = 'left'; q.globalAlpha = 1; draw(q);
  }
  g.save(); g.setTransform(1, 0, 0, 1, 0, 0); g.drawImage(s.c, 0, 0); g.restore();
}
const digest = lists => { let k = 0; for (const list of lists) { k = Math.imul(k ^ list.length, 16777619); for (let i = 0; i < list.length; i++) k = Math.imul(k ^ list[i], 16777619); } return k; };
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
function drawOverview() {
  if (!$('overview').clientWidth) return;
  const { song, clip, view } = tape(), { start, length } = src();
  if (!song) {
    const [g, w, h] = fit($('overview')); g.fillStyle = C.dim; g.textAlign = 'center';
    g.fillText(clip ? 'Open the recording again to choose another part' : 'Drop a track here, or press Open', w / 2, h / 2); g.textAlign = 'left'; return;
  }
  const [g, w, h] = fit($('overview')), key = [view.a, view.len, w].join();
  if (!view.peaks || view.key !== key) { view.peaks = peaks(song, view.a * song.rate, (view.a + view.len) * song.rate, Math.floor(w)); view.key = key; if (view.len >= song.L.length / song.rate * 0.999) view.top = Math.max(0.01, ...view.peaks); }
  const x = t => (t - view.a) / view.len * w, a = x(start), b = Math.max(a + 2, x(start + length));
  rect(g, C.pad, a, 0, b - a, h);
  view.peaks.forEach((p, i) => { const v = Math.max(1, Math.min(1, p / view.top) * (h - 8)); rect(g, i >= a && i < b ? C.wave : '#4b5159', i, (h - v) / 2, 1, v); });
  rect(g, C.accent, a - 0.5, 0, 1, h); rect(g, C.accent, b - 0.5, 0, 1, h);
  const dur = song.L.length / song.rate;
  if (view.len < dur * 0.999) rect(g, C.dim, view.a / dur * w, h - 2, Math.max(8, view.len / dur * w), 2);
}
let wavePeaks = null, waveKey = null, waveTop = 1;
function drawWave(now) {
  const [g, w, h] = fit($('wave')); if (!w) return;
  if (bass()) { drawNote(g, w, h, now); return; }
  const { clip } = tape(), q = src(), drums = drum(), a = drums ? hits[S.track] : clip;
  if (!a) { const note = drums ? 'Empty. Choose a sound or load your own' : 'Open a recording to start chopping'; g.fillStyle = C.dim; g.textAlign = 'center'; g.font = `500 ${15 * U}px Barlow, system-ui, sans-serif`; g.fillText(note, w / 2, h / 2); g.textAlign = 'left'; return; }
  if (!waveKey || waveKey[0] !== a || waveKey[1] !== w) { wavePeaks = peaks(a, 0, a.L.length, Math.floor(w)); waveKey = [a, w]; waveTop = Math.max(0.001, ...wavePeaks); }
  const norm = 1 / waveTop, top = drums ? 4 : h < 40 ? 4 : 18, mid = top + (h - top) / 2;
  rect(g, C.line, 0, mid, w, 1);
  const bars = (c, x0, x1) => { g.fillStyle = c; for (let x = Math.floor(x0); x < x1 && x < wavePeaks.length; x++) { const v = Math.max(1, wavePeaks[x] * norm * (h - top - 8)); g.fillRect(x, mid - v / 2, 1, v); } };
  if (drums) { bars(colour(S.track, K.numDrums), 0, w); if (desk) { g.fillStyle = C.dim; g.textAlign = 'right'; g.fillText((a.L.length / a.rate).toFixed(2) + ' s', w - 8, 12 * U); g.textAlign = 'left'; } return; }
  const from = now >= 0 && !S.mute[S.layer] ? headOf(S.steps[S.layer], now) : -1, lit = from < 0 ? -1 : S.steps[S.layer][from];
  for (let i = 0; i < q.slices; i++) {
    const x0 = q.bounds[i] * w, x1 = q.bounds[i + 1] * w, c = q.removed[i] ? C.hi : colour(i, q.slices);
    if (i === lit && !q.removed[i]) { g.globalAlpha = 0.16; rect(g, c, x0, 0, x1 - x0, h); g.globalAlpha = 1; }
    bars(q.removed[i] ? C.line : i === lit ? c : C.wave, x0, x1);
    rect(g, c, x0 + 1, 0, x1 - x0 - 1, 3);
    if (x1 - x0 > 18 || i % 2 === 0) g.fillText(i + 1, x0 + 4, 12);
    if (i) rect(g, C.dim, x0 - 0.5, 0, 1, h);
  }
}
let note = 9, notePath = null, noteKey = '';
function drawNote(g, w, h, now) {              // the shape of the bass sound
  const at = now >= 0 && !S.mute[BASS] ? headOf(S.steps[BASS], now) : -1, lit = at >= 0;
  if (lit) note = S.steps[BASS][at];
  const mid = h / 2, key = [S.bass.sound, note, w, h].join();
  if (key !== noteKey) {                       // the outline of the wave: its top and bottom at every half pixel
    const a = bassSound(S.bass.sound, note, 0.5, 24000).L, n = Math.max(1, Math.floor(w * 2)), y = v => mid - clamp(v * 1.35, -1, 1) * (mid - 6); noteKey = key; notePath = new Path2D();
    for (let k = 0; k < n; k++) {
      const from = Math.floor(k * a.length / n), end = Math.max(from + 1, Math.floor((k + 1) * a.length / n)); let lo = from, hi = from;
      for (let i = from; i < end; i++) { if (a[i] < a[lo]) lo = i; if (a[i] > a[hi]) hi = i; }
      for (const i of lo < hi ? [lo, hi] : [hi, lo]) notePath.lineTo(i / a.length * w, y(a[i]));
    }
  }
  rect(g, C.line, 0, mid, w, 1);
  g.strokeStyle = colour(note); g.globalAlpha = lit ? 1 : 0.8; g.lineWidth = 1.3; g.stroke(notePath); g.globalAlpha = 1;
  g.fillStyle = C.dim; g.textAlign = 'right'; g.fillText(noteName(note), w - 8, 12 * U); g.textAlign = 'left';
}
// The grid shows one page: a bar, or part of a bar when the steps would be too small to tap
const PAD = () => desk ? Math.round((drum() ? 120 : bass() ? 48 : 44) * X) : drum() ? 82 : bass() ? 38 : 32;
const cols = () => { const room = (($('gridBox').clientWidth || $('main').clientWidth) - PAD()) / (17 * U); let c = S.per[S.layer]; while (c > room && c % 2 === 0) c /= 2; return c; };
const rowList = () => drum() ? [...S.drums.keys()] : bass() ? bassNotes(true).reverse() : [...Array(src().slices).keys()];   // from the top
const rows = () => rowList().length;
const wide = matchMedia('(orientation:landscape) and (min-width:560px)');
const rowH = () => {                           // fill the height, and scroll only when rows would get too thin
  if (desk) return Math.max(14 * Y, Math.floor(($('gridBox').clientHeight - 1) / rows()));
  return clamp(Math.floor(($('gridBox').clientHeight - 1) / rows()), drum() ? 21 : wide.matches ? 24 : 26, 64);
};
const scrolls = LAYERS.map(l => l === BASS ? 1e6 : 0); let scrollTo = null;                // the bass opens at its low notes
function drawGrid(now) {
  const c = $('grid'), list = rowList(), n = list.length, rh = rowH(), tall = n * rh + 1, box = $('gridBox'), under = parseFloat(c.style.height) - box.scrollTop;
  c.style.height = tall + 'px';
  if (scrollTo !== null) { box.scrollTop = scrollTo; scrollTo = null; }                     // another layer: back to where it was
  else if (bass() && c.dataset.rows !== String(n)) box.scrollTop = tall - under;           // more or fewer notes: keep the low ones in place
  c.dataset.rows = n;
  const [g, w, h] = fit(c); if (!w) return;
  const pad = PAD(), k = cols(), cw = (w - pad) / k, first = S.pages[S.layer] * k, per = S.per[S.layer], group = per % 4 === 0 ? per / 4 : per / 2, muted = S.mute[S.layer];
  for (let i = 0; i < k; i++) if (Math.floor((first + i) % per / group) % 2 === 0) rect(g, C.beat, pad + i * cw, 0, cw, h);
  const col = now - first;
  if (now >= 0 && col >= 0 && col < k) { g.globalAlpha = 0.1; rect(g, C.text, pad + col * cw, 0, cw, h); g.globalAlpha = 1; }
  for (let r = 0; r <= n; r++) rect(g, C.line, 0, r * rh, w, 1);
  for (let i = 0; i < k; i++) rect(g, (first + i) % group === 0 ? C.hi : C.line, pad + i * cw, 0, 1, h);
  if (bass() && desk) g.font = `500 ${12 * U}px Barlow, system-ui, sans-serif`;
  for (let r = 0; r < n; r++) {
    const v = list[r], off = gone(v), hue = off ? C.hi : colour(v, n), hot = now >= 0 && !muted && !off && cellAt(v, now) > 0, chosen = drum() && r === S.track, root = bass() && (v % 12 === S.bass.root || v % 12 === (S.bass.root + 9) % 12);
    rect(g, chosen ? C.hi : root ? '#30343a' : C.pad, 0, r * rh + 1, pad, rh - 1);
    if (hot) { g.globalAlpha = 0.45; rect(g, hue, 0, r * rh + 1, pad, rh - 1); g.globalAlpha = 1; }
    rect(g, hue, 0, r * rh + 1, 3, rh - 1);
    g.fillStyle = off && !chosen ? C.hi : hot || chosen || root ? C.text : C.dim;
    let t = drum() ? S.drums[r].name : bass() ? noteName(v) : String(r + 1);
    if (g.measureText(t).width > pad - 11) { while (t && g.measureText(t + '…').width > pad - 11) t = t.slice(0, -1); t += '…'; }
    g.fillText(t, 8, r * rh + rh / 2 + 1);
    for (let i = 0; i < k; i++) {
      const s = first + i, on = cellAt(v, s), tail = on === 2 ? 3 : 0;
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
let grabbed = -1, bins = null, bands = null, bandsKey = '', curve = null, curveKey = '';
const put = (id, t) => { const e = $(id); if (e.textContent !== t) e.textContent = t; };
function drawFilter() {
  const [g, w, h] = fit($('filter')), p = fx(), y = db => (9 - db) / 48 * h; if (!w) return;
  still('filter', g, w, h, '', q => {
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
      const label = { 100: '100', 1000: '1k', 10000: '10k' }[f];
      rect(q, label ? C.line : '#1b1e22', xOf(f, w), 0, 1, h);
      if (label) { q.fillStyle = C.dim; q.fillText(label, xOf(f, w) + 4, h - 9); }
    }
    for (const d of [0, -12, -24]) rect(q, d ? '#1b1e22' : C.line, 0, y(d), w, 1);
  });
  if (playing) {
    bins = bins || new Float32Array(analyser.frequencyBinCount); analyser.getFloatFrequencyData(bins);
    if (bandsKey !== w + ',' + ctx.sampleRate) {
      const per = ctx.sampleRate / analyser.fftSize; bandsKey = w + ',' + ctx.sampleRate; bands = [];
      for (let x = 0; x <= w; x += 2) bands.push([Math.floor(hzOf(x, w) / per), Math.min(bins.length - 1, Math.floor(hzOf(x + 2, w) / per)), 4.5 * Math.log2(hzOf(x, w) / 1000)]);
    }
    g.beginPath(); g.moveTo(0, h);
    bands.forEach(([a, b, tilt], k) => { let db = -120; for (let i = a; i <= b; i++) if (bins[i] > db) db = bins[i]; g.lineTo(k * 2, clamp((-6 - db - tilt) / 72 * h, 0, h)); });
    g.lineTo(w, h); g.fillStyle = 'rgba(93,107,122,.45)'; g.fill();
  }
  if (curveKey !== [p.low, p.high, w, h].join()) {
    const mag = (hz, fc, k, low) => { const q = hz / fc, re = 1 - q * q, im = k * q; return (low ? 1 : q * q) / Math.hypot(re, im); };
    const fl = K.lowPassHz(p.low), fh = K.highPassHz(p.high), damp = K.lowPassDamping(p.low), dry = K.lowPassDry(p.low), wet = K.highPassWet(p.high); curveKey = [p.low, p.high, w, h].join(); curve = [new Path2D(), null];
    for (let x = 0; x <= w; x += 1.5) { const hz = hzOf(x, w), l = mag(hz, fl, damp, true), q = mag(hz, fh, K.highPassDamping, false); curve[0].lineTo(x, Math.min(h + 4, y(20 * Math.log10(Math.max(1e-4, (l + (1 - l) * dry) * (1 + (q - 1) * wet)))))); }
    curve[1] = new Path2D(curve[0]); curve[1].lineTo(w, h + 4); curve[1].lineTo(0, h + 4);
  }
  g.strokeStyle = C.accent; g.lineWidth = 1.6; g.stroke(curve[0]); g.fillStyle = 'rgba(226,176,74,.09)'; g.fill(curve[1]);
  for (const b of [0, 1]) { g.beginPath(); g.arc(node(b, w), y(0), b === grabbed ? 11 : 8, 0, TAU); g.fillStyle = b === grabbed ? C.accent : C.display; g.fill(); g.strokeStyle = C.accent; g.lineWidth = 2; g.stroke(); }
  const hz = f => f < 1000 ? Math.round(f) + ' Hz' : (f / 1000).toFixed(2) + ' kHz';
  put('highOut', p.high < 0.001 ? 'Off' : hz(K.highPassHz(p.high)));
  put('lowOut', p.low > 0.999 ? 'Off' : hz(K.lowPassHz(p.low)));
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
    name.textContent = drum() ? b : a; out.textContent = text(v);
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
  if (bass() || (!drum() && !tape().clip)) return;
  if (drum()) { S.track = r; sync(); }
  const item = (text, act) => { const b = document.createElement('button'); b.textContent = text; b.setAttribute('role', 'menuitem'); b.onclick = () => { menu.hidden = true; act(); }; return b; };
  const list = drum() ? [item('Load sample', () => $('drumFile').click())] : [item((src().removed[r] ? 'Bring back slice ' : 'Remove slice ') + (r + 1), () => removeSound(r))];
  if (drum() && hits[r]) list.unshift(item('Remove ' + S.drums[r].name, () => removeSound(r)));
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
  const where = e => { const [x, y, w] = at(c, e), pad = PAD(), k = cols(); const list = rowList(); return { r: list[clamp(Math.floor(y / rowH()), 0, list.length - 1)], i: Math.floor((x - pad) / (w - pad) * k), k }; };
  const base = () => S.pages[S.layer] * d.k, saved = () => lane(d.r).slice(), back = () => { const v = lane(d.r); d.was.forEach((x, k) => { v[k] = x; }); };
  const put = (r, i) => { const s = base() + i; if (d.erase) erase(r, s); else if (cellAt(r, s) !== 1) place(r, s); };
  const begin = e => {
    d.on = true; keep(); d.from = d.i; d.link = S.link || e.shiftKey; d.was = saved();
    const s = base() + d.i;
    d.erase = !d.link && cellAt(d.r, s) > 0;
    d.link ? join(d.r, s) : put(d.r, d.i);
    if (!d.erase && !wantPlay) hearRow(d.r);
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
    else if (d.on) { const p = where(e); if (p.i >= 0 && p.i < d.k) for (let i = Math.min(p.i, d.i); i <= Math.max(p.i, d.i); i++) put(drum() ? d.r : p.r, i); d.i = clamp(p.i, 0, d.k - 1); if (!drum()) d.r = p.r; paint(); }
  };
  c.onpointerup = e => {
    clearTimeout(timer); if (!d) return;
    if (drum()) S.track = d.r;
    if (d.i < 0) hearRow(d.r); else if (!d.on && Math.abs(e.clientY - d.y) < 10) begin(e);
    d = null; changed();
  };
  c.onpointercancel = () => { clearTimeout(timer); const was = d && d.on; d = null; if (was) changed(); };
}
{ // slices: tap to hear, drag a line to move the cut
  const c = $('wave'); let cutAt = 0, moved = false;
  c.onpointerdown = e => {
    const [x, , w] = at(c, e);
    if (drum()) { hearDrum(S.track); return; }
    if (bass()) { hearBass(note, 0.5); return; }
    if (!tape().clip) return;
    const q = src();
    cutAt = 0; moved = false; let near = e.pointerType === 'mouse' ? 6 : Math.min(14, w / q.slices / 3);
    for (let i = 1; i < q.slices; i++) { const d = Math.abs(q.bounds[i] * w - x); if (d < near) { near = d; cutAt = i; } }
    c.setPointerCapture(e.pointerId);
    if (!cutAt) hearSlice(Math.max(0, q.bounds.findIndex((b, i) => i && x / w < b) - 1));
  };
  c.onpointermove = e => { if (!cutAt) return; if (!moved) { keep(); moved = true; } const [x, , w] = at(c, e), b = src().bounds; b[cutAt] = clamp(x / w, b[cutAt - 1] + 0.005, b[cutAt + 1] - 0.005); paint(); };
  c.onpointerup = c.onpointercancel = () => { if (cutAt) { cutAt = 0; changed(); } };
}
{ // overview: drag to choose, pinch or wheel to zoom, Shift + wheel to move
  const c = $('overview'), pts = new Map(); let m = null, pinch = null;
  const dur = () => { const { song } = tape(); return song.L.length / song.rate; };
  const zoom = (f, t) => { const r = (t - tape().view.a) / tape().view.len; tape().view.len = clamp(tape().view.len * f, Math.min(dur(), 2), dur()); tape().view.a = clamp(t - r * tape().view.len, 0, dur() - tape().view.len); paint(); };
  $('zoomIn').onclick = () => { const t = src().start + src().length / 2; tape().view.a = t - tape().view.len / 2; zoom(0.5, t); };
  $('zoomOut').onclick = () => { const t = src().start + src().length / 2; tape().view.a = t - tape().view.len / 2; zoom(2, t); };
  c.onwheel = e => { if (!tape().song) return; e.preventDefault(); const [x, , w] = at(c, e), d = e.deltaY || e.deltaX; if (e.shiftKey || Math.abs(e.deltaX) > Math.abs(e.deltaY)) { tape().view.a = clamp(tape().view.a + d / 500 * tape().view.len, 0, dur() - tape().view.len); paint(); } else zoom(Math.pow(1.0025, d), tape().view.a + x / w * tape().view.len); };
  c.onpointerdown = e => {
    if (!tape().song) { $('songFile').click(); return; }
    const [x, , w] = at(c, e); c.setPointerCapture(e.pointerId); pts.set(e.pointerId, x);
    if (pts.size === 2) { if (m && m.moved) [src().start, src().length] = [m.a, m.len]; m = null; const [p, q] = [...pts.values()]; pinch = { gap: Math.max(20, Math.abs(p - q)), len: tape().view.len, t: tape().view.a + (p + q) / 2 / w * tape().view.len }; return; }
    const a = (src().start - tape().view.a) / tape().view.len * w, b = (src().start + src().length - tape().view.a) / tape().view.len * w, tol = e.pointerType === 'mouse' ? 6 : 16;
    const wide = b - a > tol * 2.5, mode = wide && Math.abs(x - a) < tol ? 'left' : Math.abs(x - b) < tol && (wide || x > b) ? 'right' : x > a - (wide ? 0 : tol) && x < b ? 'move' : 'new';
    m = { mode, x, a: src().start, len: src().length, moved: false };
  };
  c.onpointermove = e => {
    if (!pts.has(e.pointerId)) return;
    const [x, , w] = at(c, e); pts.set(e.pointerId, x);
    if (pinch && pts.size === 2) { const [p, q] = [...pts.values()]; tape().view.len = clamp(pinch.len * pinch.gap / Math.max(20, Math.abs(p - q)), Math.min(dur(), 2), dur()); tape().view.a = clamp(pinch.t - (p + q) / 2 / w * tape().view.len, 0, dur() - tape().view.len); paint(); return; }
    if (!m || (!m.moved && Math.abs(x - m.x) < 5)) return;
    m.moved = true;
    const T = v => tape().view.a + v / w * tape().view.len;
    if (m.mode === 'move') src().start = clamp(m.a + (x - m.x) / w * tape().view.len, 0, dur() - src().length);
    else { const anchor = m.mode === 'left' ? m.a + m.len : m.mode === 'right' ? m.a : T(m.x), t = clamp(T(x), 0, dur()); src().length = clamp(Math.abs(t - anchor), Math.min(0.25, dur()), Math.min(60, dur())); src().start = clamp(t < anchor ? anchor - src().length : anchor, 0, dur() - src().length); }
    info(); paint();
  };
  c.onpointerup = e => {
    const [x, , w] = at(c, e); if (!pts.delete(e.pointerId)) return;
    if (pinch) { if (!pts.size) pinch = null; return; }
    if (!m) return;
    if (!m.moved && m.mode === 'new') { src().start = clamp(tape().view.a + x / w * tape().view.len, 0, dur() - src().length); m.moved = true; }
    if (m.moved) select();
    m = null;
  };
  c.onpointercancel = e => { pts.delete(e.pointerId); if (!pts.size) pinch = null; if (m) { [src().start, src().length] = [m.a, m.len]; m = null; info(); paint(); } };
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
const spaces = [null, null, null, null];                   // a live reverb per layer, so tails ring on after a pad stops
let padSounds = [[], [], [], []], padKeys = ['', '', '', ''], padBusy = false, recording = false, holding = false;
const voices = new Set();
const padList = () => {                         // bass pads run upwards from the bottom left, an octave to a row where there is room
  if (!bass()) return drum() ? [...S.drums.keys()] : tape().clip ? [...Array(src().slices).keys()] : [];
  const n = bassNotes(), c = padColumns(n.length), out = []; for (let i = n.length - c; i >= 0; i -= c) out.push(...n.slice(i, i + c)); return out;
};
const padColumns = n => { const box = $('padGrid'), side = box.clientWidth > box.clientHeight; if (bass()) return n === 14 ? 7 : side ? 12 : 6; return n <= 4 ? 2 : n <= 6 ? (side ? 3 : 2) : n <= 8 ? (side ? 4 : 2) : n <= 10 ? (side ? 5 : 2) : n <= 16 ? 4 : n <= 24 ? (side ? 6 : 4) : side ? 8 : 4; };
function renderPads() {                        // sounds are made ahead of time, so a tap starts at once
  if (screen !== 'pads' || !ctx || padBusy || bass()) return;   // bass notes are made on the audio thread as they are played
  const l = S.layer, fx = S.fx[l], { clip, no } = tape(), { bounds } = src(), key = JSON.stringify(drum() ? [hitIds, S.drums.map(d => [d.level, d.tune]), fx] : [no, bounds, fx]);
  if (padKeys[l] === key) return;
  if (!drum() && !clip) { padSounds[l] = []; return; }
  padBusy = true; const id = ++jobId;
  jobs[id] = m => {
    padSounds[l] = m.pads.map(p => { if (!p) return null; const b = ctx.createBuffer(2, p.L.length, ctx.sampleRate); b.copyToChannel(p.L, 0); b.copyToChannel(p.R, 1); return b; });
    setSpace(l, m.tail, fx.reverb || 0); padKeys[l] = key; padBusy = false; renderPads();
  };
  worker.postMessage({ type: 'pads', id, layer: l, fx, bounds, drums: S.drums.map(({ level, tune }) => ({ level, tune })), rate: ctx.sampleRate });
}
function setSpace(l, tail, amount) {
  const old = spaces[l];
  if (!tail) { if (old) old.dry.gain.value = 1; if (old) old.send.gain.value = 0; return; }
  const input = ctx.createGain(), dry = ctx.createGain(), send = ctx.createGain(), ir = ctx.createBuffer(4, tail[0].length, ctx.sampleRate), cv = ctx.createConvolver();
  tail.forEach((t, i) => ir.copyToChannel(t, i));
  cv.normalize = false; cv.buffer = ir; dry.gain.value = K.reverbDry(amount);
  input.channelCount = 2; input.channelCountMode = 'explicit';
  input.connect(dry).connect(padBus); input.connect(send).connect(cv).connect(padBus);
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
  for (const v of [...voices]) if (v.layer === l && (drum(l) ? v.r === r || (hits[v.r] && hits[v.r].hat && hits[r] && hits[r].hat) : true)) release(v);
  const v = { layer: l, r, t: heardAt(), step: -1 };
  if (bass()) { note = r; paint(); hearBass(r, holding ? -1 : 0.5); }
  else if (buf) {
    v.src = ctx.createBufferSource(); v.g = ctx.createGain(); v.src.buffer = buf; v.src.connect(v.g).connect(spaces[l] ? spaces[l].input : padBus); v.src.start();
    v.src.onended = () => { if (!holding) voices.delete(v); };
  } else hearRow(r);
  if (recording && playing) { v.step = ((Math.round(stepAt(v.t)) % total()) + total()) % total(); place(r, v.step); touch(); }
  voices.add(v); lightPad(r, true);
  return v;
}
function release(v) {                          // finger up in Hold mode, or cut off by the next pad
  if (!voices.delete(v)) return;
  if (bass(v.layer) && holding && fxNode) fxNode.port.postMessage({ off: true });
  if (v.g) { v.g.gain.setTargetAtTime(0, ctx.currentTime, 0.004); v.src.stop(ctx.currentTime + 0.03); }
  if (holding && recording && playing && v.step >= 0 && v.layer === S.layer) {
    // up to the step the finger leaves in; rounding came out short, since fingers lift a little before the beat
    const cells = Math.ceil(stepAt(heardAt()) - Math.round(stepAt(v.t)) - 0.25);
    if (cells > 1 && cellAt(v.r, v.step) === 1) { drawLong(v.r, v.step, Math.min(total() - 1, v.step + cells - 1)); touch(); }
  }
}
const lightPad = (r, on) => { const b = $('padGrid').children[padList().indexOf(r)]; if (b) b.classList.toggle('hit', on); };
function record(on) {
  if (on === recording) return;
  recording = on; lastPoint.fill(-1); for (const id of ['rec', 'xyRec', 'mixRec']) $(id).setAttribute('aria-pressed', on);
  if (on) { keep(); $('undo').disabled = false; $('redo').disabled = true; if (!wantPlay) $('play').click(); }
  if (on && screen === 'mix') { take = LAYERS.map(l => ({ db: S.fx[l].output, mute: S.mute[l] })); mixPoint = -1; sendMix(true); render(); }
  if (!on && take) {                           // the moves are in the timeline now, so the faders go back to where they were
    recordMix(); LAYERS.forEach(l => { S.fx[l].output = take[l].db; S.mute[l] = take[l].mute; live[l].latched = live[l].held; });
    take = null; sendMix(true); touch();
  }
  padHint(); if (screen === 'xy' && !on) sendMotion(); sync();
}
$('rec').onclick = $('xyRec').onclick = $('mixRec').onclick = () => { audio(); record(!recording); };
// Click plays the whole sound, Hold plays it only while the finger is down: always exactly one of the two
const playMode = hold => { if (hold === holding) return; for (const v of [...voices]) release(v); holding = hold; $('hold').setAttribute('aria-pressed', hold); $('click').setAttribute('aria-pressed', !hold); padHint(); };
$('hold').onclick = () => playMode(true);
$('click').onclick = () => playMode(false);
const padHint = () => { $('padHint').textContent = !padList().length ? 'Open a recording, or switch to Bass or Drums.' : recording ? 'Undo removes the take' : holding ? 'Sounds while held' : ''; if (screen === 'pads') $('deskHint').textContent = $('padHint').textContent; };
let padLayout = '';
function buildPads() {
  if (screen !== 'pads') return;
  const box = $('padGrid'), list = padList(), n = list.length, c = padColumns(n), { clip, no } = tape(), { bounds, removed } = src();
  box.style.gridTemplate = `repeat(${Math.ceil(n / c)},minmax(0,1fr))/repeat(${c},minmax(0,1fr))`;
  const names = list.map(i => drum() ? S.drums[i].name : bass() ? noteName(i) : String(i + 1)), key = JSON.stringify([S.layer, names, drum() ? hitIds : bass() ? 0 : [no, bounds, removed], box.clientWidth, box.clientHeight]);
  padHint();
  if (key === padLayout) return;
  padLayout = key;
  box.replaceChildren(...names.map((name, k) => {
    const i = list[k], b = document.createElement('button'), t = document.createElement('b'), cv = document.createElement('canvas'), off = gone(i); let v = null, timer = 0;
    b.className = off ? 'pad off' : 'pad'; b.style.setProperty('--c', off ? C.hi : colour(i, n)); t.textContent = name; b.setAttribute('aria-label', (drum() || bass() ? name : 'Slice ' + name) + (off && !drum() ? ', removed' : '')); b.append(cv, t);
    const up = () => { clearTimeout(timer); lightPad(i, false); if (v && holding) release(v); v = null; };
    b.onpointerdown = e => {
      e.preventDefault(); if (rightClick(e)) { openMenu(i, e); return; } if (e.button) return;
      b.setPointerCapture(e.pointerId); v = press(i); clearTimeout(timer);
      if (!holding && !recording && !bass()) timer = setTimeout(() => { lightPad(i, false); openMenu(i, e); }, HOLD);
    };
    b.onpointerup = b.onpointercancel = up; b.oncontextmenu = e => e.preventDefault();
    b.onkeydown = e => { if ((e.key === 'Enter' || e.key === ' ') && !e.repeat) { e.preventDefault(); v = press(i); } };
    b.onkeyup = e => { if (e.key === 'Enter' || e.key === ' ') up(); };
    return b;
  }));
  if (!bass()) [...box.children].forEach((b, i) => {        // the shape of each sound behind its name
    const [g, w, h] = fit(b.querySelector('canvas')); if (!w) return;
    const a = drum() ? hits[i] : clip; if (!a || gone(i)) return;
    const len = a.L.length, p = peaks(a, drum() ? 0 : bounds[i] * len, drum() ? len : bounds[i + 1] * len, Math.floor(w)), top = Math.max(0.001, ...p);
    p.forEach((q, x) => { const v = Math.max(1, q / top * h * 0.6); rect(g, colour(i, n), x, h * 0.58 - v / 2, 1, v); });
  });
}
// in a key, each row of letters is an octave; with all notes they follow a piano
const KEYS = () => drum() ? '1234567890' : !bass() ? '1234qwerasdfzxcv' : S.bass.all ? 'zsxdcvgbhnjmq2w3er5t6y7u' : 'zxcvbnmasdfghj', keyed = {};      // for a computer keyboard
addEventListener('keydown', e => { if (screen !== 'pads' || e.repeat || e.ctrlKey || e.metaKey || e.altKey || /INPUT|SELECT/.test(e.target.tagName)) return; const list = padList().sort((a, b) => a - b), r = e.key.length === 1 ? list[KEYS().indexOf(e.key.toLowerCase())] : undefined; if (r !== undefined) keyed[e.code] = [r, press(r)]; });
addEventListener('keyup', e => { const k = keyed[e.code]; if (k) { delete keyed[e.code]; lightPad(k[0], false); if (holding && k[1]) release(k[1]); } });

// ---- the FX page: a large pad for effects on the whole mix. Two effects share it, left and right ----
const XY_X = ['LOW PASS / HIGH PASS', 'RATE', 'LENGTH', 'LENGTH', 'TIME', 'SPEED', 'SAMPLE RATE'], XY_Y = ['RESONANCE', 'CHOP', 'PITCH', 'AMOUNT', 'AMOUNT', 'DEPTH', 'BITS'];
const XY_COLS = [2, 6, 5, 4, 5, 4, 4], XY_ROWS = [4, 4, 5, 4, 4, 4, 4], xyColour = t => HUES[Math.floor(t * 8 / 7)], lastPoint = [-1, -1];
function letGo(k) { touchXy.forEach((t, i) => { if (k === undefined || i === k) t.on = false; }); sendXy(); }
function chooseXy(t) {                         // a chosen one goes off again, both can be off, and the left side fills first; and a third takes the place of the older one
  const x = S.xy, k = x.types.indexOf(t);
  if (k >= 0) { letGo(k); x.types[k] = -1; x.newer = 1 - k; }
  else { x.newer = x.types[0] < 0 ? 0 : x.types[1] < 0 ? 1 : 1 - x.newer; x.types[x.newer] = t; }
  sendXy(); changed();
}
$('xyFx').replaceChildren(...K.xyNames.map((name, t) => { const b = document.createElement('button'); b.textContent = name; b.style.setProperty('--c', xyColour(t)); b.title = ['Left closes the low pass, right opens the high pass', 'Chop the mix in time with the beat', 'Repeat the last moment', 'Put the mix in a large space', 'Echo in time with the beat', 'Sweeping comb filter', 'Lower the sample rate and the bits'][t]; b.onclick = () => chooseXy(t); return b; }));
function recordMove() {                        // write each finger into every point passed since last time
  touchXy.forEach((f, s) => {
    if (!recording || !playing || !f.on || S.xy.types[s] < 0 || screen !== 'xy') { lastPoint[s] = -1; return; }
    const m = S.xy.motion[s], n = m.length, k = Math.floor(barNow() * K.motionPerBar) % n, v = K.packXy(S.xy.types[s], f.x, f.y);
    if (k === lastPoint[s]) return;
    for (let i = lastPoint[s] < 0 ? k : (lastPoint[s] + 1) % n, left = n; left--; i = (i + 1) % n) { m[i] = v; if (i === k) break; }
    lastPoint[s] = k; paint();
  });
}
const lineH = () => desk ? Math.round(74 * Y) : sideways.matches ? 50 : 66;                 // height of the timeline
const pane = (k, w) => S.xy.types[k] < 0 ? null : S.xy.types[1 - k] < 0 ? [0, w] : k ? [w / 2 + 1, w / 2 - 1] : [0, w / 2 - 1];
{
  const c = $('xyPad'), fingers = new Map();
  const move = (e, k) => { const [x, y, w, h] = at(c, e), [x0, pw] = pane(k, w) || [0, w], t = touchXy[k]; t.x = clamp((x - x0) / pw, 0, 1); t.y = clamp(1 - y / (h - lineH() - 2), 0, 1); sendXy(); recordMove(); paint(); };
  c.onpointerdown = e => {
    const [x, y, w, h] = at(c, e); if (S.xy.types[0] < 0 && S.xy.types[1] < 0) return; const k = S.xy.types[0] >= 0 && (S.xy.types[1] < 0 || x < w / 2) ? 0 : 1;
    if (e.button || y > h - lineH() || [...fingers.values()].includes(k)) return;
    audio(); fingers.set(e.pointerId, k); c.setPointerCapture(e.pointerId); byShift[k] = false; touchXy[k].on = true; move(e, k);
  };
  c.onpointermove = e => { if (fingers.has(e.pointerId)) move(e, fingers.get(e.pointerId)); };
  c.onpointerup = c.onpointercancel = e => { const k = fingers.get(e.pointerId); if (k === undefined) return; fingers.delete(e.pointerId); if (!holdXy) { if (e.shiftKey || shift) byShift[k] = shift = true; else letGo(k); } if (recording) { sendMotion(); touch(); } if (!fxNode) render(); paint(); };
  c.oncontextmenu = e => e.preventDefault();
  $('xyHold').onclick = () => { holdXy = !holdXy; if (!holdXy) letGo(); byShift.fill(false); sync(); };
  // Shift works as Hold while it is down. Let go of it, and whatever no finger is on goes back
  const setShift = on => { if (on === shift) return; shift = on; if (!on) [0, 1].forEach(k => { if (byShift[k]) { byShift[k] = false; if (!holdXy) { letGo(k); if (recording) { sendMotion(); touch(); } if (!fxNode) render(); } } }); if (screen === 'xy') { sync(); paint(); } };
  addEventListener('keydown', e => { if (e.key === 'Shift') setShift(true); });
  addEventListener('keyup', e => { if (e.key === 'Shift') setShift(false); });
  addEventListener('blur', () => setShift(false));
}
const type = (g, size, weight = 500) => { g.font = `${weight} ${size}px Barlow, system-ui, sans-serif`; };
function drawXy() {
  const [g, w, H] = fit($('xyPad')); if (!w) return;
  const h = H - lineH() - 2, pos = playing ? barNow() * K.motionPerBar % S.xy.motion[0].length : -1, held = heldXy(), plays = pos >= 0 && moves();
  const each = (q, draw) => { for (const k of [0, 1]) { const p = pane(k, w); if (!p) continue; q.save(); q.beginPath(); q.rect(p[0], 0, p[1], h); q.clip(); q.translate(p[0], 0); draw(p[1], k); q.restore(); } };
  still('page', g, w, H, [S.xy.types, S.xy.mute, recording, digest(S.xy.motion)].join(), q => {
    rect(q, C.chrome, 0, 0, w, H); each(q, (pw, k) => drawPane(q, pw, h, k));
    if (S.xy.types[0] < 0 && S.xy.types[1] < 0) [0, 1].forEach(k => { rect(q, C.display, k ? w / 2 + 1 : 0, 0, w / 2 - 1, h); type(q, 40 * U, 600); q.fillStyle = C.hi; q.textAlign = 'center'; q.fillText(k + 1, w * (k + 0.5) / 2, h / 2); q.textAlign = 'left'; });
    drawTimeline(q, w, H - lineH(), lineH());
  });
  each(g, (pw, k) => drawMark(g, pw, h, k, held[k] || (plays ? K.unpackXy(S.xy.motion[k][Math.floor(pos)]) : null)));
  drawPlayhead(g, w, H - lineH(), lineH(), pos / S.xy.motion[0].length);
}
function drawPane(g, w, h, k) {               // the ground of one side, with its recorded moves
  const t = S.xy.types[k], steps = t === 1 || t === 2 || t === 4, nx = XY_COLS[t], ny = XY_ROWS[t], X = p => p.x * w, Y = p => (1 - p.y) * h;
  rect(g, C.display, 0, 0, w, h); type(g, Math.min(13 * U, w / nx / 2.9));
  for (let i = 0; i < nx; i++) {
    if (steps && i % 2 === 0) rect(g, C.beat, i * w / nx, 0, w / nx, h);
    if (i) rect(g, t ? C.line : C.hi, i * w / nx, 0, 1, h);
    if (steps) { g.fillStyle = C.dim; g.textAlign = 'center'; g.fillText(K.xyX(t, (i + 0.5) / nx), (i + 0.5) * w / nx, h - 36 * U); }
  }
  for (let i = 1; i < ny; i++) rect(g, C.line, 0, i * h / ny, w, 1);
  g.lineWidth = 1.6;                           // recorded moves. With one effect on the page, those of the other side show faintly
  S.xy.motion.forEach((m, s) => {
    if (s !== k && S.xy.types[s] >= 0) return;
    const step = Math.max(1, S.xy.bars / 8);
    for (let i = 0, was = -1, line = null; i <= m.length; i += step) {
      const p = i < m.length ? K.unpackXy(m[Math.floor(i)]) : { type: -1 };
      if (p.type !== was && line) { g.globalAlpha = S.xy.mute ? 0.15 : was === t ? 0.55 : 0.25; g.strokeStyle = xyColour(was); g.stroke(line); line = null; }
      if (p.type >= 0) (line = line || new Path2D()).lineTo(X(p), Y(p));
      was = p.type;
    }
  });
  g.globalAlpha = 1; type(g, 13 * U); g.fillStyle = C.dim; g.textAlign = 'center'; g.fillText(XY_X[t], w / 2, h - 14 * U);
  g.save(); g.translate(14 * U, h / 2); g.rotate(-Math.PI / 2); g.fillText(XY_Y[t], 0, 0); g.restore(); g.textAlign = 'left';
}
function drawMark(g, w, h, k, now) {           // where the finger or the recording is
  const t = S.xy.types[k], X = p => p.x * w, Y = p => (1 - p.y) * h, on = now && now.type >= 0, name = K.xyNames[on ? now.type : t];
  if (on) {
    const c = xyColour(now.type);
    g.globalAlpha = 0.4; rect(g, c, X(now), 0, 1, h); rect(g, c, 0, Y(now), w, 1); g.globalAlpha = 1;
    g.beginPath(); g.arc(X(now), Y(now), (desk ? 11 : 16) * U, 0, TAU); g.fillStyle = c; g.fill(); g.strokeStyle = C.text; g.lineWidth = 1.5; g.stroke();
  }
  const values = on ? K.xyX(now.type, now.x) + '   ' + K.xyY(now.type, now.y) : '', narrow = w < 300 * U;
  g.fillStyle = on ? C.text : C.dim; type(g, 17 * U, 600); g.fillText(narrow || !on ? name : name + '   ' + values, (narrow ? 12 : 34) * U, 20 * U);
  if (narrow && on) { type(g, Math.min(14 * U, w / 11.5)); g.fillText(values, 12 * U, 40 * U); }
}
// The ground of every timeline: numbered bars above, beats in stripes below
function drawRuler(g, w, y0, h, bars) {
  const ruler = 18 * U, top = y0 + ruler, bar = w / bars, beat = bar / 4, every = bar >= 24 ? 1 : bar >= 12 ? 2 : 4, fine = beat >= 10;
  rect(g, '#191b1f', 0, y0, w, h); rect(g, C.display, 0, top, w, h - ruler); type(g, 13 * U); g.textAlign = 'left';
  for (let i = 0; i < bars * 4; i++) {
    const first = i % 4 === 0, b = i >> 2;
    if (fine ? i % 2 === 0 : first && b % 2 === 0) rect(g, C.beat, i * beat, top, fine ? beat : bar, h - ruler);
    if (first || fine) rect(g, first ? C.hi : C.line, i * beat, first ? y0 : top - 5, 1, first ? h : h - ruler + 5);
    if (first && b % every === 0) { g.fillStyle = C.dim; g.fillText((bar > 60 ? 'Bar ' : '') + (b + 1), i * beat + 5, y0 + ruler / 2); }
  }
}
function drawPlayhead(g, w, y0, h, at) {
  if (at < 0) return;
  const x = at * w; g.fillStyle = recording ? '#e0503c' : C.text;
  g.fillRect(x - 1, y0 + 6, 2, h - 6); g.beginPath(); g.moveTo(x - 6, y0 + 2); g.lineTo(x + 6, y0 + 2); g.lineTo(x, y0 + 11); g.fill();
}
// While pads are recorded, the notes of the layer over time
function drawPadTime() {
  const [g, w, h] = fit($('padTime')); if (!w) return;
  const n = total(), ruler = 18 * U, top = ruler + 2, list = drum() ? S.drums.map(d => d.steps) : [S.steps[S.layer]], rowsN = drum() ? K.numDrums : bass() ? K.bassNotes : src().slices, rh = (h - ruler - 4) / rowsN, cw = w / n;
  still('line', g, w, h, [S.layer, S.bars[S.layer], rowsN, digest(list)].join(), g => {
  drawRuler(g, w, 0, h, S.bars[S.layer]);
  list.forEach((steps, d) => steps.forEach((v, i) => {
    if (v < 0) return;
    let k = 1; while (i + k < n && steps[i + k] === K.HELD) k++;
    const row = drum() ? d : bass() ? rowsN - 1 - v : v; rect(g, colour(drum() ? d : v, rowsN), i * cw + 1, top + row * rh, Math.max(2, k * cw - 2), Math.max(2.5, rh - 1));
  }));
  });
  const p = barNow(); drawPlayhead(g, w, 0, h, p < 0 ? -1 : p % S.bars[S.layer] / S.bars[S.layer]);
}
// Recorded moves over time: bars and beats, one row per side, and the up and down of each move inside its block
function drawTimeline(g, w, y0, h) {
  const { bars, motion, mute } = S.xy, n = motion[0].length, ruler = 18 * U, top = y0 + ruler, used = motion.map(m => m.some(Boolean)), two = used[0] && used[1], row = (h - ruler) / (two ? 2 : 1), step = Math.max(1, bars / 8);
  drawRuler(g, w, y0, h, bars);
  motion.forEach((m, k) => {
    const y = top + (two ? row * k : 0);
    for (let i = 0; i < n;) {
      const from = i, t = K.unpackXy(m[i]).type, line = new Path2D();
      for (; i < n; i++) { const p = K.unpackXy(m[i]); if (p.type !== t) break; if (i === from || i % step < 1) line.lineTo((i + 0.5) / n * w, y + 4 + (1 - p.y) * (row - 8)); }
      if (t < 0) continue;
      const x = from / n * w, bw = (i - from) / n * w, dim = mute ? 0.4 : 1;
      g.globalAlpha = 0.38 * dim; rect(g, xyColour(t), x, y + 1, bw, row - 2); g.globalAlpha = dim; rect(g, xyColour(t), x, y + 1, Math.min(3, bw), row - 2);
      g.strokeStyle = xyColour(t); g.lineWidth = 1.4; g.stroke(line); g.globalAlpha = 1;
      if (bw > 46 * U) { g.fillStyle = mute ? C.dim : C.text; g.fillText(K.xyNames[t], x + 8, y + row / 2 + 1); }
    }
  });
  if (!used[0] && !used[1]) { g.fillStyle = C.dim; g.textAlign = 'center'; g.fillText(recording ? 'Move on the pad to record' : w < 420 ? 'Press Rec and move on the pad' : 'Press Rec, then move on the pad. Your moves appear here', w / 2, top + (h - ruler) / 2); g.textAlign = 'left'; }
}

// ---- the mixer page ----
const STRIPS = [SAMPLE, DRUM, SAMPLE2, BASS], STRIP_NAMES = ['Sample', 'Drums', 'Sample2', 'Bass'], STRIP_HUES = [0, 5, 3, 6].map(i => HUES[i]);
const shownPeak = [0, 0, 0, 0]; let falling = false;
function mixLayout(w, H) {                     // sizes for a computer, a phone and a phone on its side
  const low = sideways.matches && !desk, line = desk ? Math.round(122 * Y) : low ? 62 : 86, h = H - line - 4, sw = w / 4, mh = desk ? 32 * Y : low ? 28 : 38;
  const top = (desk ? 58 : low ? 34 : 52) * (desk ? Y : 1), foot = mh + (desk ? 52 * Y : low ? 26 : 44);
  return { line, h, sw, mh, top, bottom: h - foot, capW: Math.min(58 * U, sw * 0.5), capH: (desk ? 28 : low ? 22 : 30) * U, muteW: Math.min(110 * U, sw - 14), muteY: h - mh - (desk ? 10 * Y : low ? 5 : 10) };
}
const faderY = (m, db) => m.bottom - (db - K.faderLow) / (K.faderHigh - K.faderLow) * (m.bottom - m.top);
{
  const c = $('mixPad'), grabs = new Map();
  const setDb = (l, db) => { S.fx[l].output = clamp(Math.round(db * 10) / 10, K.faderLow, K.faderHigh); touchMix(l, K.FADER); touch(); };
  const find = e => { const [x, y, w, H] = at(c, e), m = mixLayout(w, H), s = clamp(Math.floor(x / m.sw), 0, 3); return { m, y, s, l: STRIPS[s], inside: y < m.h, mute: y > m.muteY - 6 }; };
  const move = e => { const { m, y } = find(e), q = grabs.get(e.pointerId); setDb(q.l, K.faderLow + (m.bottom - y - q.offset) / (m.bottom - m.top) * (K.faderHigh - K.faderLow)); };
  c.onpointerdown = e => {
    if (e.button) return; const f = find(e); if (!f.inside) return; audio();
    if (f.mute) { S.mute[f.l] = !mixNow(f.l).mute; touchMix(f.l, K.MUTE); changed(); return; }
    if (f.y < 26 || [...grabs.values()].some(q => q.l === f.l)) return;
    const now = mixNow(f.l).db, y = faderY(f.m, now), cap = Math.abs(f.y - y) < f.m.capH * 0.8;       // on the cap it is taken from where it is
    grabs.set(e.pointerId, { l: f.l, offset: cap ? y - f.y : 0 }); live[f.l].held = K.FADER; c.setPointerCapture(e.pointerId);
    if (cap) setDb(f.l, now); move(e);
  };
  c.onpointermove = e => { if (grabs.has(e.pointerId)) move(e); };
  c.onpointerup = c.onpointercancel = e => { const q = grabs.get(e.pointerId); if (!q) return; grabs.delete(e.pointerId); live[q.l].held = 0; sendMix(); };
  c.ondblclick = e => { const f = find(e); if (f.inside && !f.mute) setDb(f.l, fxDefaults(f.l).output); };
  c.addEventListener('wheel', e => { const f = find(e); if (f.inside && e.deltaY) { e.preventDefault(); setDb(f.l, mixNow(f.l).db + (e.deltaY < 0 ? 0.5 : -0.5)); } }, { passive: false });
  c.oncontextmenu = e => e.preventDefault();
}
const round = (g, c, x, y, w, h, r) => { g.fillStyle = c; g.beginPath(); g.roundRect ? g.roundRect(x, y, w, h, r) : g.rect(x, y, w, h); g.fill(); };
function drawMix() {
  const [g, w, H] = fit($('mixPad')); if (!w) return;
  const m = mixLayout(w, H), now = STRIPS.map(mixNow), wide = m.sw > 120 * U, { bars, tracks } = S.mix, y0 = H - m.line, span = m.bottom - m.top; falling = false;
  const midOf = s => (s + 0.5) * m.sw + (wide ? 0 : 4), mx = s => midOf(s) + m.capW / 2 + (wide ? 14 * U : 5), mw = wide ? 10 * U : 6;
  still('page', g, w, H, [now.map(v => v.mute), digest(tracks)].join(), g => {
    rect(g, C.chrome, 0, 0, w, H);
    STRIPS.forEach((l, s) => {
      const x = s * m.sw, mid = midOf(s), c = STRIP_HUES[s], mute = now[s].mute;
      rect(g, s % 2 ? C.display : C.beat, x, 0, m.sw, m.h); g.globalAlpha = mute ? 0.35 : 1; rect(g, c, x, 0, m.sw, 3); g.globalAlpha = 1; if (s) rect(g, C.hi, x, 0, 1, m.h);
      type(g, 16 * U, 600); g.textAlign = 'center'; g.fillStyle = mute ? C.dim : C.text; g.fillText(STRIP_NAMES[s], mid, 18 * U);
      type(g, wide ? 12 * U : m.sw < 86 ? 10 : 11); g.textAlign = 'right';
      for (const mark of span > 200 ? [12, 6, 0, -6, -12, -18, -24, -30, -36] : [12, 0, -12, -24, -36]) {
        const my = faderY(m, mark), half = m.capW * 0.45; rect(g, mark ? C.hi : C.dim, mid - half, my - 0.5, half * 2, 1);
        g.fillStyle = C.dim; g.fillText(mark === -36 ? '-\u221e' : (mark > 0 ? '+' : '') + mark, mid - m.capW / 2 - (wide ? 8 : 3), my);
      }
      rect(g, '#30343a', mx(s), m.top, mw, span); round(g, '#30343a', mid - 3, m.top, 6, span, 3);
      round(g, mute ? '#c04a3c' : '#30343a', mid - m.muteW / 2, m.muteY, m.muteW, m.mh, 3); type(g, 15 * U, mute ? 600 : 500); g.textAlign = 'center'; g.fillStyle = mute ? '#fff' : C.text; g.fillText('MUTE', mid, m.muteY + m.mh / 2 + 1); g.textAlign = 'left';
    });
    drawMoves(g, w, y0, H, m.line, bars, tracks);
  });
  type(g, 14 * U); g.textAlign = 'center';
  STRIPS.forEach((l, s) => {
    const mid = midOf(s), c = STRIP_HUES[s], { db, mute } = now[s], y = faderY(m, db);
    shownPeak[l] = Math.max(peaksNow[l], shownPeak[l] * 0.85); peaksNow[l] = 0; if (shownPeak[l] < 1e-4) shownPeak[l] = 0; else falling = true;
    if (shownPeak[l] > 0) { const ly = clamp(faderY(m, 20 * Math.log10(shownPeak[l])), m.top, m.bottom), over = faderY(m, 0); rect(g, c, mx(s), ly, mw, m.bottom - ly); if (ly < over) rect(g, '#e0503c', mx(s), ly, mw, over - ly); }
    g.globalAlpha = mute ? 0.3 : 0.8; round(g, c, mid - 3, y, 6, m.bottom - y, 3); g.globalAlpha = 1;
    round(g, C.display, mid - m.capW / 2 - 2, y - m.capH / 2 - 2, m.capW + 4, m.capH + 4, 5); round(g, mute ? C.hi : '#c9ced6', mid - m.capW / 2, y - m.capH / 2, m.capW, m.capH, 4); rect(g, C.display, mid - m.capW * 0.4, y - 1, m.capW * 0.8, 2);
    g.fillStyle = C.text; g.fillText(db <= K.faderLow + 0.05 ? '-\u221e dB' : db.toFixed(1) + ' dB', mid, m.muteY - 12 * (desk ? Y : 1));
  });
  g.textAlign = 'left';
  drawPlayhead(g, w, y0, m.line, playing ? barNow() % bars / bars : -1);
}
function drawMoves(g, w, y0, H, line0, bars, tracks) {      // recorded moves: the line is the fader, red is muted
  const n = tracks[0].length, top = y0 + 18 * U, row = (H - top) / 4, X = i => i / n * w, step = Math.max(1, bars / 8);
  drawRuler(g, w, y0, line0, bars);
  STRIPS.forEach((l, s) => {
    const t = tracks[l], y = top + s * row, c = STRIP_HUES[s]; rect(g, C.line, 0, y, w, 1);
    for (let a = 0, b; a < n; a = b) {
      const kind = t[a] >> 16; for (b = a; b < n && t[b] >> 16 === kind;) b++;
      if (kind === 2) { g.globalAlpha = 0.55; rect(g, '#c04a3c', X(a), y + 1, X(b) - X(a), row - 1); g.globalAlpha = 1; if (X(b) - X(a) > 44) { type(g, 12 * U); g.textAlign = 'right'; g.fillStyle = C.text; g.fillText('MUTE', X(b) - 6, y + row / 2 + 1); g.textAlign = 'left'; } }
      if (kind === 1) { g.globalAlpha = 0.16; rect(g, c, X(a), y + 1, X(b) - X(a), row - 1); g.globalAlpha = 1; }
    }
    for (let a = 0; a < n; a++) {
      if (!K.hasFader(t[a])) continue;
      const line = new Path2D(), under = new Path2D(); let b = a, ly = 0; under.moveTo(X(a), y + row);
      for (; b < n && K.hasFader(t[b]); b++) if (b === a || b % step < 1 || b + 1 === n || !K.hasFader(t[b + 1])) { ly = y + row - 2 - (K.faderOf(t[b]) - K.faderLow) / (K.faderHigh - K.faderLow) * (row - 4); line.lineTo(X(b), ly); under.lineTo(X(b), ly); }
      line.lineTo(X(b), ly); under.lineTo(X(b), ly); under.lineTo(X(b), y + row); under.closePath();
      g.globalAlpha = 0.28; g.fillStyle = c; g.fill(under); g.globalAlpha = 1; g.strokeStyle = c; g.lineWidth = 1.5; g.stroke(line); a = b;
    }
    type(g, 12 * U); g.fillStyle = C.dim; g.fillText(STRIP_NAMES[s], 6, y + row / 2 + 1);
  });
}

// ---- controls ----
const options = (el, list, text) => { el.replaceChildren(...list.map(v => new Option(text(v), v))); };
options($('slices'), [2, 4, 6, 8, 12, 16, 24, 32], v => v + ' slices');
options($('bars'), [1, 2, 3, 4, 6, 8], v => v + (v === 1 ? ' bar' : ' bars'));
for (const id of ['xyBars', 'mixBars']) options($(id), [1, 2, 3, 4, 6, 8, 12, 16, 24, 32], v => v + (v === 1 ? ' bar' : ' bars'));
$('xyBars').onchange = e => { keep(); const n = +e.target.value; S.xy.motion = S.xy.motion.map(old => Array.from({ length: n * K.motionPerBar }, (_, i) => old[i % old.length])); S.xy.bars = n; sendMotion(); changed(); };
$('mixBars').onchange = e => { keep(); const n = +e.target.value; S.mix.tracks = S.mix.tracks.map(old => Array.from({ length: n * K.motionPerBar }, (_, i) => old[i % old.length])); S.mix.bars = n; mixPoint = -1; sendMix(true); changed(); };
const stepNames = () => options($('steps'), [4, 6, 8, 12, 16, 24, 32], v => v + (desk ? ' steps per bar' : ' steps'));
stepNames();
$('slices').onchange = e => { const n = +e.target.value, q = src(), l = S.layer; keep(); S.steps[l] = S.steps[l].map(s => s < 0 ? s : clamp(Math.floor(s * n / q.slices), 0, n - 1)); q.slices = n; q.bounds = K.evenBounds(n); q.removed.fill(false); changed(); };
$('bars').onchange = e => { setBars(+e.target.value); changed(); };
$('steps').onchange = e => { setPer(+e.target.value); S.pages[S.layer] = 0; changed(); };
$('even').onclick = () => { keep(); src().bounds = K.evenBounds(src().slices); changed(); };
$('snap').onclick = () => { keep(); src().bounds = K.snapBounds(tape().clip, src().slices); changed(); };
options($('bassSound'), [0, 1, 2, 3], v => K.bassNames[v]);
options($('bassKey'), Array.from({ length: 12 }, (_, i) => i), keyName);
function setBass(change) {
  const old = S.bass, now = { ...old, ...change }; keep();
  if (!now.all && (now.root !== old.root || now.minor !== old.minor)) S.steps[BASS] = S.steps[BASS].map(s => s < 0 ? s : moveToKey(s, old, now));
  S.bass = now; changed();
}
$('bassSound').onchange = e => { setBass({ sound: +e.target.value }); if (!wantPlay) hearBass(note, 0.5); };
$('bassKey').onchange = e => setBass({ root: +e.target.value });
$('allNotes').onclick = () => setBass({ all: !S.bass.all });
$('songFile').onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) openSong(f); };
$('drumFile').onchange = e => { const f = e.target.files[0]; e.target.value = ''; if (f) openHit(S.track, f); };
for (const [id, tip] of Object.entries({ play: 'Play or stop (space bar)', openExport: 'Save the loop as WAV or MP3', bassSound: 'Choose the bass sound. With Acid, a linked note slides into the note right after it', bassKey: 'Key of the bass line. Changing it moves the notes with it', allNotes: 'Show all twelve notes instead of the notes in the key', tabSample: 'Chop a recording', tabSample2: 'Chop another recording and lay it on top', tabBass: 'Write a bass line', tabDrums: 'Program drums', even: 'Space the cuts evenly', snap: 'Move each cut to the strongest attack nearby', shuffle: 'Suggest a new pattern', undo: 'Undo (Ctrl+Z)', redo: 'Redo (Ctrl+Shift+Z)', clear: 'Empty the pattern', mute: "Silence this layer's pattern", link: 'Drag across steps to hold one long note, or click a step to join it to the one before', xyRec: 'Record your moves into the loop. Undo removes the whole take', xyHold: 'Keep the effect on after you let go. Shift does the same while it is down', xyBars: 'Length of the timeline. New bars repeat the recorded moves', viewXy: 'Effects for the whole mix, played on a large pad', mixRec: 'Record fader and mute moves. Each one is written from where you touch it to the end of the timeline', mixBars: 'Length of the timeline. New bars repeat the recorded moves', viewMix: 'Level and mute of every layer', rec: 'Record what you play into the pattern. Undo removes the whole take', click: 'Play each sound to its end', hold: 'Play only while the pad is held down' })) $(id).title = tip;
addEventListener('dragover', e => e.preventDefault());
addEventListener('drop', e => { e.preventDefault(); const f = e.dataTransfer.files[0]; if (f) drum() && screen !== 'xy' && screen !== 'mix' && $('gridBox').contains(e.target) ? openHit(clamp(Math.floor(at($('grid'), e)[1] / rowH()), 0, K.numDrums - 1), f) : openSong(f); });
$('sound').onchange = e => {
  const [kind, i] = e.target.value.split(':'), n = +i;
  if (kind === 'b') { keep(); setHit(S.track, n, K.drumNames[n]); S.drums[S.track].level = K.drumLevels[n]; }
  if (kind === 's') {
    const { clip } = tapes[0], { bounds } = S.src[0], len = clip.L.length, a = Math.floor(bounds[n] * len), h = K.trimHit(clip.L, clip.R, a, Math.max(64, Math.floor(bounds[n + 1] * len) - a), clip.rate);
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
  slider('deskOut', () => fx().output, v => { fx().output = v; touchMix(S.layer, K.FADER); }, v => v.toFixed(1) + ' dB'),
];
for (const [id, key] of [['deskFine', 'fine'], ['deskOut', 'output']]) $(id).ondblclick = () => { fx()[key] = fxDefaults(S.layer)[key]; changed(); };
function setLayer(n) { if (n !== S.layer) { for (const v of [...voices]) release(v); scrolls[S.layer] = $('gridBox').scrollTop; scrollTo = scrolls[n]; } S.layer = n; sync(); }
// Sideways on a phone the buttons sit under the sound, which leaves the whole row to the bar tabs
const sideways = matchMedia('(orientation:landscape) and (min-width:560px) and (max-height:519px)');
const arrange = () => { const a = $('actions'), home = sideways.matches ? document.querySelector('.source') : document.querySelector('.edit'); if (a.parentNode !== home) home.append(a); };
sideways.addEventListener('change', arrange); arrange();
let screen = 'pattern';
const show = name => {
  if (name !== screen) record(false);
  screen = name; if (name !== 'pads') for (const v of [...voices]) release(v);
  if (name !== 'xy' && !holdXy) { letGo(); byShift.fill(false); }
  $('app').classList.toggle('xyview', name === 'xy'); $('app').classList.toggle('mixview', name === 'mix'); $('app').classList.toggle('whole', name === 'xy' || name === 'mix'); sendMix();
  $('app').classList.toggle('fxview', name === 'fx'); $('app').classList.toggle('padsview', name === 'pads');
  for (const [id, n] of [['viewPattern', 'pattern'], ['viewPads', 'pads'], ['viewXy', 'xy'], ['viewMix', 'mix'], ['viewFx', 'fx']]) $(id).setAttribute('aria-pressed', n === name);
  $('main').scrollTop = 0; if (name === 'pads' || name === 'xy' || name === 'mix') audio(); sync();
};
$('viewPattern').onclick = () => show('pattern');
$('viewPads').onclick = () => show('pads');
let cameFrom = 'pattern';                      // XY sits next to Export, and pressing it again goes back
for (const [id, name] of [['viewXy', 'xy'], ['viewMix', 'mix']]) $(id).onclick = () => { if (screen === name) show(cameFrom); else { if (screen !== 'xy' && screen !== 'mix') cameFrom = screen; show(name); } };
$('viewFx').onclick = () => show('fx');
const TABS = ['tabSample', 'tabDrums', 'tabBass', 'tabSample2'];
TABS.forEach((id, l) => { $(id).onclick = () => { if (screen === 'xy' || screen === 'mix') show('pattern'); setLayer(l); }; });
$('mute').onclick = () => { if (screen === 'xy') { S.xy.mute = !S.xy.mute; sendMotion(); } else { S.mute[S.layer] = !S.mute[S.layer]; touchMix(S.layer, K.MUTE); } changed(); };
$('bpm').onchange = e => { S.bpm = clamp(+e.target.value || S.bpm, 40, 220); sendXy(); changed(); };
$('bpm').onkeydown = e => { if (e.key === 'Enter') e.target.blur(); };
const rowPool = () => bass() ? bassNotes() : rowList();
$('shuffle').onclick = () => { if (!drum() && !bass() && !tape().clip) { say('Open a recording first, or switch to Bass or Drums.'); return; } keep(); drum() ? shuffleDrums() : shuffleNotes(rowPool()); changed(); };
$('link').onclick = () => { S.link = !S.link; sync(); };
$('clear').onclick = $('xyClear').onclick = $('mixClear').onclick = () => { keep(); if (screen === 'mix') { for (const t of S.mix.tracks) t.fill(0); sendMix(true); } else if (screen === 'xy') { for (const m of S.xy.motion) m.fill(0); sendMotion(); } else if (drum()) for (const d of S.drums) d.steps.fill(-1); else S.steps[S.layer].fill(-1); changed(); };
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
  $('selInfo').textContent = (tape().clip ? src().length.toFixed(2) + ' s' : '') + (tape().song ? '\u2002 Drag to select. Scroll to zoom, Shift + scroll to move.' : '');
  if (desk) { say(tape().clip ? src().name : ''); return; }
  phoneInfo();
};
const phoneInfo = () => say(bass() || drum() ? '' : tape().clip ? src().length.toFixed(2) + ' s, ' + src().name : 'Open a recording to chop');
let dirty = true, saveTimer = 0;
let looping = false, drawn = 0, wasPlaying = null;
const wake = () => { if (!looping) { looping = true; requestAnimationFrame(frame); } };      // the loop runs only while something moves
const paint = () => { dirty = true; wake(); };
function touch() { paint(); sendFx(); render(); renderPads(); clearTimeout(saveTimer); saveTimer = setTimeout(store, 600); }   // a value moved
function changed() { sync(); touch(); }                                                                // the layout may have changed too
function sync() {
  const d = drum(), b = bass(), { song, clip } = tape();
  info();
  $('app').classList.toggle('drums', d); $('app').classList.toggle('bass', b);
  $('overview').hidden = !desk && (d || b || !song);
  $('zoomIn').hidden = $('zoomOut').hidden = !song;
  const onXy = screen === 'xy', whole = onXy || screen === 'mix'; $('app').classList.toggle('recpads', screen === 'pads' && recording); $('mixBars').value = S.mix.bars; TABS.forEach((id, l) => $(id).setAttribute('aria-pressed', !whole && l === S.layer));
  $('xyBars').value = S.xy.bars; $('xyHold').setAttribute('aria-pressed', holdXy || shift); [...$('xyFx').children].forEach((b, t) => b.setAttribute('aria-pressed', S.xy.types.includes(t))); $('mute').setAttribute('aria-pressed', onXy ? S.xy.mute : S.mute[S.layer]);
  $('sampleTools').hidden = d || b; $('bassTools').hidden = !b; $('bassSound').value = S.bass.sound; $('bassKey').value = S.bass.root; $('allNotes').setAttribute('aria-pressed', S.bass.all); $('drumTools').hidden = $('hitTools').hidden = !d;
  $('link').setAttribute('aria-pressed', S.link);
  $('even').disabled = $('snap').disabled = !clip; $('undo').disabled = !undo.length; $('redo').disabled = !redo.length;
  $('slices').value = src().slices; $('bars').value = S.bars[S.layer]; $('steps').value = S.per[S.layer]; $('bpm').value = S.bpm;
  const cur = S.drums[S.track], group = (label, list) => { const g = document.createElement('optgroup'); g.label = label; g.append(...list); return g; };
  $('sound').replaceChildren(...(cur.builtIn < 0 ? [new Option(cur.name, 'own:0', true, true)] : []), group('Built-in', K.drumNames.map((n, i) => new Option(n, 'b:' + i, false, i === cur.builtIn))), ...(tapes[0].clip ? [group('From the sample layer', S.src[0].bounds.slice(1).map((_, i) => new Option('Slice ' + (i + 1), 's:' + i)))] : []));
  const k = cols(), parts = S.per[S.layer] / k, n = S.bars[S.layer] * parts;
  S.pages[S.layer] = clamp(S.pages[S.layer], 0, n - 1);
  $('pages').hidden = n < 2;
  $('pages').replaceChildren(...Array.from({ length: n }, (_, i) => { const b = document.createElement('button'); b.textContent = parts > 1 ? Math.floor(i / parts) + 1 + '.' + (i % parts + 1) : i + 1; b.setAttribute('aria-label', 'Bar ' + b.textContent); b.setAttribute('aria-pressed', i === S.pages[S.layer]); b.onclick = () => { S.pages[S.layer] = i; sync(); }; return b; }));
  const tab = $('pages').children[S.pages[S.layer]]; if (tab) $('pages').scrollLeft = tab.offsetLeft - $('pages').offsetLeft - 34;
  $('deskHint').textContent = whole ? (recording ? 'Undo removes the take' : '') : screen === 'pads' ? $('padHint').textContent : '';
  buildPads(); renderPads();
  rails.forEach(f => f()); sliders.forEach(f => f()); knobs.forEach(f => f()); paint();
}
let lastStep = -1;
function frame(t) {
  const busy = () => playing || wantPlay || recording || falling;
  if (!dirty && busy() && playing === wasPlaying && t - drawn < 30) { requestAnimationFrame(frame); return; }      // 30 pictures a second, and at once when something is touched
  drawn = t; if (playing !== wasPlaying) dirty = true; wasPlaying = playing;
  recordMix(); recordMove();
  if (screen === 'xy' || screen === 'mix') { if (dirty) drawOverview(); if (screen === 'xy') drawXy(); else drawMix(); }
  else {
    if (recording && screen === 'pads') drawPadTime();
    const p = barNow(), now = p < 0 ? -1 : Math.floor(p * S.per[S.layer] + 1e-6) % total();
    if (dirty || now !== lastStep) {
      if (screen === 'pads') { const list = padList(); [...$('padGrid').children].forEach((b, k) => { const i = list[k]; b.classList.toggle('now', now >= 0 && !S.mute[S.layer] && !gone(i) && cellAt(i, now) > 0); }); }
      if (dirty) drawOverview();
      drawWave(now); drawGrid(now); if (dirty) rails.forEach(f => f());
      const pg = now < 0 ? -1 : Math.floor(now / cols());
      [...$('pages').children].forEach((b, i) => b.classList.toggle('now', i === pg));
    }
    if (dirty || playing) drawFilter();
    lastStep = now; falling = false;
  }
  dirty = false;
  if (busy()) requestAnimationFrame(frame); else looping = false;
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
const exportable = () => config(true).layers.some(Boolean);
function exInfo() {
  ready = null; $('save').textContent = 'Render'; $('save').disabled = !exportable();
  const mp3 = $('type').value === 'MP3', bars = config(true).bars;
  $('bitsBox').hidden = mp3; $('kbpsBox').hidden = !mp3;
  $('exInfo').textContent = bars + (bars === 1 ? ' bar' : ' bars') + ' at ' + S.bpm.toFixed(1) + ' BPM, ' + (bars * 240 / S.bpm * $('repeat').value).toFixed(2) + ' s';
  $('exInfo').textContent += mp3 ? '. MP3 made with LAME (lame.sourceforge.net).' : '';
  $('exStatus').textContent = exportable() ? '' : 'Every layer is empty or muted.';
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
  const base = (((S.src[0].name || S.src[1].name).replace(/\.[^.]+$/, '') || 'Kizami') + ' ' + Math.round(S.bpm) + ' BPM').replace(/[\\/:*?"<>|]/g, '');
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
async function store() { const d = await db; if (!d) return; try { d.transaction('s', 'readwrite').objectStore('s').put({ state: JSON.parse(JSON.stringify(S)), clips: tapes.map(t => t.clip), hits: hits.map((h, i) => S.drums[i].builtIn < 0 ? h : null) }, 'last'); } catch { /* storage full or blocked: carry on without it */ } }
addEventListener('pagehide', store);
document.addEventListener('visibilitychange', () => { if (document.hidden) store(); });
(async () => {
  let was = null;
  const d = await db;
  if (d) was = await new Promise(ok => { try { const r = d.transaction('s').objectStore('s').get('last'); r.onsuccess = () => ok(r.result); r.onerror = () => ok(null); } catch { ok(null); } });
  if (was && was.state && !tapes[0].song) {
    const o = was.state, four = (v, d) => LAYERS.map(l => (Array.isArray(v) ? v[l] : l < 2 ? v : undefined) ?? d(l));
    if (!o.src) {                              // saved before Bass and Sample2 existed
      o.src = [Object.assign(newSource(), Object.fromEntries(Object.keys(newSource()).filter(k => k in o).map(k => [k, o[k]]))), newSource()];
      for (const k of Object.keys(newSource())) delete o[k];
      o.steps = LAYERS.map(l => l === SAMPLE ? o.steps : S.steps[l]); delete o.page;
      was.clips = [was.clip, null];
    }
    Object.assign(o, { bars: four(o.bars, () => 1), per: four(o.per, () => 16), pages: four(o.pages, () => 0), mute: four(o.mute, () => false), fx: four(o.fx, fxDefaults) });
    o.steps[BASS] = o.steps[BASS].map(s => s >= K.bassNotes ? s - Math.ceil((s - K.bassNotes + 1) / 12) * 12 : s);    // 0.12 had a third octave
    if (o.xy && !o.xy.types) o.xy = { types: [o.xy.type, -1], newer: 0, mute: o.xy.mute, bars: o.xy.bars, motion: [o.xy.motion, o.xy.motion.map(() => 0)] };   // 0.13 had one effect
    if (o.bass && o.bass.minor) { o.bass.root = (o.bass.root + 3) % 12; o.bass.minor = false; }                       // up to 0.14 minor keys were listed on their own
    Object.assign(S, o);
    for (const f of S.fx) f.reverb = f.reverb || 0;
    while (S.drums.length < K.numDrums) { const i = S.drums.length; S.drums.push({ name: K.drumNames[i], builtIn: i, level: K.drumLevels[i], tune: 0, steps: Array(S.drums[0].steps.length).fill(-1) }); }
    was.clips.forEach((c, k) => { if (c) { tapes[k].clip = c; sendClip(k); } });
    scrollTo = scrolls[S.layer];
  }
  S.drums.forEach((t, i) => t.builtIn === -2 ? setHit(i, -2, 'Empty') : t.builtIn < 0 && was && was.hits[i] ? setHit(i, -1, t.name, was.hits[i]) : setHit(i, Math.max(0, t.builtIn), K.drumNames[Math.max(0, t.builtIn)]));
  chooseLayout(); wake();
})();
}
