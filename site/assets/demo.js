// Browser demo of a plugin: the visitor's own audio file -> the plugin's WebAssembly DSP -> speakers.
// The file is decoded in the browser and never leaves the visitor's computer.
// Everything plugin-specific comes from the page's manifest.json; this file is shared by all plugins.

import { valueFromText } from './value-text.js';

const root = document.querySelector('[data-demo]');
const base = new URL(root.dataset.demo, location.href);
const manifest = await (await fetch(base)).json();
const params = manifest.params;
const values = params.map((p) => p.default);
const indexOf = Object.fromEntries(params.map((p, i) => [p.id, i]));

// ---------- value mapping (same as JUCE NormalisableRange with setSkewForCentre) ----------
function skewOf(p) {
  return p.centre ? Math.log(0.5) / Math.log((p.centre - p.min) / (p.max - p.min)) : 1;
}
function toNorm(p, v) {
  if (p.log) return Math.log(Math.max(p.min, v) / p.min) / Math.log(p.max / p.min); // even steps in octaves
  const x = (v - p.min) / (p.max - p.min);
  return x <= 0 ? 0 : Math.pow(x, skewOf(p));
}
function fromNorm(p, n) {
  n = Math.min(1, Math.max(0, n));
  if (p.log) return p.min * (p.max / p.min) ** n;
  return p.min + (p.max - p.min) * Math.exp(Math.log(n) / skewOf(p));
}
// Signed number with a real minus sign, as the plugins print it (+3, −1.50, 0)
function signed(v, decimals) {
  if (Math.abs(v) < 0.5 * 10 ** -decimals) v = 0;
  return (v > 0 ? '+' : v < 0 ? '−' : '') + Math.abs(v).toFixed(decimals);
}
function format(p, v) {
  if (p.type === 'choice') return String(p.options[Math.round(v)]);
  switch (p.unit) {
    case 'pct': return p.zeroOff && v < 0.005 ? 'Off' : `${Math.round(v * 100)} %`;
    case 'hz': return v >= 1000 ? `${(v / 1000).toFixed(2)} kHz` : `${Math.round(v)} Hz`;
    case 'hzEq': return v >= 1000 ? `${(v / 1000).toFixed(v >= 9995 ? 1 : 2)} kHz` : `${Math.round(v)} Hz`;
    case 'q': return v.toFixed(v < 9.995 ? 2 : 1);
    case 'hz1': return v >= 1000 ? `${(v / 1000).toFixed(1)} kHz` : `${Math.round(v)} Hz`;
    case 's': return `${v.toFixed(v < 1 ? 2 : 1)} s`;
    case 'ms0': return `${Math.round(v)} ms`;
    case 'hz2': return `${v.toFixed(2)} Hz`;
    case 'ms': return `${v.toFixed(1)} ms`;
    case 'db': return `${(Math.abs(v) < 0.05 ? 0 : v).toFixed(1)} dB`;
    case 'hzRef': return `${v.toFixed(2)} Hz`;
    case 'dbSigned': { if (Math.abs(v) < 0.05) v = 0; return `${v > 0 ? '+' : ''}${v.toFixed(1)} dB`; }
    case 'msAuto': return v < 10 ? `${v.toFixed(1)} ms` : `${Math.round(v)} ms`;
    case 'ratio': return `${v.toFixed(1)} : 1`;
    case 'hpf': return v <= 20.5 ? 'Off' : format({ unit: 'hz' }, v);
    case 'lpf': return v >= 19500 ? 'Off' : format({ unit: 'hz' }, v);
    case 'steps': return signed(Math.round(v), 0);
    case 'count': return String(Math.round(v));
    case 'cents': return `${signed(v, 2)} ¢`;
    case 'deg': return `${v.toFixed(1)} deg`;
    case 'm': return `${v.toFixed(2)} m`;
    case 'm1': return `${v.toFixed(1)} m`;
    case 'itd': return v >= 3999.5 ? 'Full' : `${Math.round(v)} Hz`;
    case 'gate': return v <= -79.9 ? 'Off' : `${v.toFixed(1)} dB`;
    default: return v.toFixed(2);
  }
}

// ---------- audio engine ----------
let ctx = null, node = null, buffer = null, source = null;
let keyBuffer = null, keySource = null; // the sidechain track, for plugins that have one (manifest.sidechain)
let keyMonitor = null;                   // gain (0 or 1) -> delay (the plugin's latency) -> speakers: hearing the sidechain too
let keyMonitorOn = false;
let playing = false, startedAt = 0, startOffset = 0;
let loop = { start: 0, end: 0 };
let bypass = false;
let match = true;

function send(msg) { if (node) node.port.postMessage(msg); }

async function fetchOk(url) {
  const r = await fetch(url);
  if (!r.ok) throw new Error(`${r.status} ${url}`);
  return r;
}

let enginePromise = null;
function ensureEngine() {
  enginePromise ??= (async () => {
    ctx ??= new AudioContext({ latencyHint: 'interactive' });
    const [wasm] = await Promise.all([
      fetchOk(new URL(manifest.wasm, base)).then((r) => r.arrayBuffer()),
      ctx.audioWorklet.addModule(new URL('worklet.js', import.meta.url)),
    ]);
    node = new AudioWorkletNode(ctx, 'plugin-demo', {
      numberOfInputs: manifest.sidechain ? 2 : 1, numberOfOutputs: 1, outputChannelCount: [2],
      channelCount: 2, channelCountMode: 'explicit', channelInterpretation: 'speakers',
      processorOptions: { wasm, defaults: values.slice(), meterCount: manifest.meterCount ?? 4, sidechain: !!manifest.sidechain, tapInput: manifest.tapInput ?? false, tapOutput: manifest.tapOutput ?? false },
    });
    node.port.onmessage = (e) => {
      if (e.data.type !== 'meters') return;
      // The sidechain we hear waits for the plugin's latency, as a DAW's delay compensation would
      if (keyMonitor) keyMonitor.delay.delayTime.value = e.data.latency / e.data.sampleRate;
      onMeters(e.data);
    };
    node.connect(ctx.destination);
    if (manifest.sidechain) {
      const gain = new GainNode(ctx, { gain: keyMonitorOn ? 1 : 0 });
      const delay = new DelayNode(ctx, { maxDelayTime: 0.5 });
      gain.connect(delay).connect(ctx.destination);
      keyMonitor = { gain, delay };
    }
    send({ type: 'bypass', on: bypass });
    send({ type: 'match', on: match });
  })().catch((err) => { enginePromise = null; throw err; });
  return enginePromise;
}

function position() {
  if (!buffer) return 0;
  if (!playing) return startOffset;
  const len = loop.end - loop.start;
  const t = startOffset + Math.max(0, ctx.currentTime - startedAt); // playback starts 20 ms after the press
  return t < loop.end || len <= 0 ? t : loop.start + ((t - loop.start) % len);
}

function startAt(offset) {
  stopSource();
  source = new AudioBufferSourceNode(ctx, { buffer, loop: true, loopStart: loop.start, loopEnd: loop.end });
  source.connect(node);
  const when = ctx.currentTime + 0.02; // both tracks start on the same sample
  source.start(when, offset);
  if (keyBuffer) {
    // The other track follows the same loop when it is long enough, otherwise it loops on its own
    const kd = keyBuffer.duration;
    const fits = loop.end <= kd;
    keySource = new AudioBufferSourceNode(ctx, { buffer: keyBuffer, loop: true, loopStart: fits ? loop.start : 0, loopEnd: fits ? loop.end : kd });
    keySource.connect(node, 0, 1);
    if (keyMonitor) keySource.connect(keyMonitor.gain);
    keySource.start(when, fits ? offset : offset % kd);
  }
  startedAt = when;
  startOffset = offset;
  playing = true;
  send({ type: 'playing', on: true });
}
function stopSource() {
  if (source) { source.stop(); source.disconnect(); source = null; }
  if (keySource) { keySource.stop(); keySource.disconnect(); keySource = null; }
}

async function play() {
  if (!buffer) return;
  await ensureEngine();
  await ctx.resume();
  let off = startOffset;
  if (off < loop.start || off >= loop.end) off = loop.start;
  startAt(off);
  ui.update();
}
function stop() {
  if (!playing) return;
  startOffset = position();
  stopSource();
  playing = false;
  send({ type: 'playing', on: false });
  ui.update();
}

let loads = 0; // the last file asked for wins, whichever is decoded first
async function loadFile(file) {
  const mine = ++loads;
  ui.setStatus('loading', file.name);
  try {
    await ensureEngine();
    const data = await file.arrayBuffer();
    const decoded = await ctx.decodeAudioData(data);
    if (mine !== loads) return;
    stop();
    buffer = decoded;
    loop = { start: 0, end: buffer.duration };
    startOffset = 0;
    ui.setStatus('ready', file.name + (manifest.monoInput && buffer.numberOfChannels > 1
      ? '　（ステレオの音源はプラグインと同じく L と R を混ぜてから処理します）' : ''));
    waveform.setBuffer(buffer);
    ui.update(); // ready; playback starts only when the visitor presses play
  } catch (err) {
    console.error(err);
    if (mine === loads) ui.setStatus('error', file.name);
  }
}

function setLoop(start, end) {
  if (!buffer) return;
  const min = 0.05;
  start = Math.max(0, Math.min(start, buffer.duration - min));
  end = Math.max(start + min, Math.min(end, buffer.duration));
  const pos = position();
  loop = { start, end };
  const off = pos >= start && pos < end ? pos : start;
  if (playing) startAt(off); else startOffset = off;
  ui.update();
}

// ---------- UI: transport ----------
const $ = (sel) => root.querySelector(sel);
const playBtn = $('.play');
const bypassBtn = $('.bypass');
const matchBox = $('.match input');
const matchValue = $('.match .gain');
const fileInputs = [...root.querySelectorAll('input[type=file]')].filter((i) => !i.closest('.key-row'));
const drop = $('.wave');
const statusEl = $('.file-name');

const ui = {
  setStatus(state, name) {
    drop.dataset.state = state;
    statusEl.textContent = state === 'loading' ? `読み込み中… ${name}`
      : state === 'error' ? `読み込めませんでした: ${name}。WAV・MP3・FLAC・OGG などの音声ファイルを選んでください`
      : name;
  },
  update() {
    playBtn.disabled = !buffer;
    playBtn.setAttribute('aria-pressed', String(playing));
    playBtn.setAttribute('aria-label', playing ? '停止' : '再生');
    bypassBtn.setAttribute('aria-pressed', String(bypass));
    root.classList.toggle('is-bypassed', bypass);
  },
};

playBtn.addEventListener('click', () => (playing ? stop() : play()));
bypassBtn.addEventListener('click', () => setBypass(!bypass));
function setBypass(on) { bypass = on; send({ type: 'bypass', on }); ui.update(); }
matchBox.addEventListener('change', () => { match = matchBox.checked; send({ type: 'match', on: match }); });

fileInputs.forEach((input) => input.addEventListener('change', () => {
  if (input.files[0]) loadFile(input.files[0]);
  input.value = ''; // so the same file can be chosen again
}));
$('.use-sample').addEventListener('click', async () => {
  const url = new URL('sample.wav', import.meta.url), name = '見本：ギターのアルペジオ（モノラル）';
  try { loadFile(new File([await (await fetchOk(url)).blob()], name)); }
  catch (err) { console.error(err); ui.setStatus('error', name); return; }
  if (manifest.sidechain && !keyBuffer) keyTrack?.useSample(); // the stand-in sidechain comes with it
});

// ---------- the sidechain track, for plugins that listen to one ----------
const keyTrack = (() => {
  const row = $('.key-row');
  if (!manifest.sidechain || !row) return null;
  row.hidden = false;
  const nameEl = row.querySelector('.key-name'), clearBtn = row.querySelector('.key-clear');
  const restart = () => { if (playing) startAt(position()); };
  const monitorBox = row.querySelector('.key-monitor input');
  monitorBox.addEventListener('change', () => {
    keyMonitorOn = monitorBox.checked;
    if (keyMonitor) keyMonitor.gain.gain.setTargetAtTime(keyMonitorOn ? 1 : 0, ctx.currentTime, 0.01);
  });

  // Waveform of the sidechain: the same loop as the main track when it is long enough, and its own playhead
  const canvas = row.querySelector('.key-wave canvas'), g = canvas.getContext('2d');
  const css = getComputedStyle(root);
  let peaks = null;
  function setPeaks() {
    if (!keyBuffer) { peaks = null; return; }
    const cols = Math.max(1, Math.floor(canvas.clientWidth));
    peaks = new Float32Array(cols * 2);
    const chans = [...Array(keyBuffer.numberOfChannels).keys()].map((c) => keyBuffer.getChannelData(c));
    const per = keyBuffer.length / cols;
    for (let x = 0; x < cols; x++) {
      let lo = 0, hi = 0;
      const a = Math.floor(x * per), b = Math.min(keyBuffer.length, Math.floor((x + 1) * per));
      for (const d of chans) for (let i = a; i < b; i++) { const v = d[i]; if (v < lo) lo = v; if (v > hi) hi = v; }
      peaks[2 * x] = lo; peaks[2 * x + 1] = hi;
    }
  }
  function keyPosition() {
    if (!keyBuffer) return 0;
    const kd = keyBuffer.duration, fits = loop.end <= kd;
    if (fits) return position();
    return playing ? (startOffset + (ctx.currentTime - startedAt)) % kd : startOffset % kd;
  }
  (function frame() {
    const dpr = devicePixelRatio || 1, w = canvas.clientWidth, h = canvas.clientHeight;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr); setPeaks();
    }
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    if (peaks && keyBuffer) {
      const kd = keyBuffer.duration, fits = loop.end <= kd && buffer;
      const sel = fits ? loop : { start: 0, end: kd };
      const whole = sel.start === 0 && sel.end >= kd;
      if (!whole) { g.fillStyle = css.getPropertyValue('--loop'); g.fillRect((sel.start / kd) * w, 0, ((sel.end - sel.start) / kd) * w, h); }
      const mid = h / 2, cols = peaks.length / 2;
      for (let x = 0; x < cols; x++) {
        const t = (x / cols) * kd;
        g.fillStyle = whole || (t >= sel.start && t < sel.end) ? '#e57a96' : '#5a3943';
        const y0 = mid - peaks[2 * x + 1] * mid * 0.95, y1 = mid - peaks[2 * x] * mid * 0.95;
        g.fillRect(x, y0, 1, Math.max(1, y1 - y0));
      }
      g.fillStyle = css.getPropertyValue('--text');
      g.fillRect(Math.round((keyPosition() / kd) * w) - 1, 0, 2, h);
    }
    requestAnimationFrame(frame);
  })();
  async function load(file) {
    nameEl.textContent = `読み込み中… ${file.name}`;
    try {
      await ensureEngine();
      keyBuffer = await ctx.decodeAudioData(await file.arrayBuffer());
      setPeaks();
      row.classList.add('has-key');
      nameEl.textContent = file.name;
      clearBtn.hidden = false;
      restart();
    } catch (err) {
      console.error(err);
      nameEl.textContent = `読み込めませんでした: ${file.name}`;
    }
  }
  async function useSample() {
    const url = new URL(manifest.keySample.file, base);
    load(new File([await (await fetchOk(url)).blob()], manifest.keySample.name));
  }
  row.querySelector('input[type=file]').addEventListener('change', (e) => {
    if (e.target.files[0]) load(e.target.files[0]);
    e.target.value = '';
  });
  row.querySelector('.key-sample').addEventListener('click', useSample);
  clearBtn.addEventListener('click', () => {
    keyBuffer = null; setPeaks(); row.classList.remove('has-key');
    nameEl.textContent = 'なし'; clearBtn.hidden = true; restart();
  });
  ['dragenter', 'dragover'].forEach((t) => row.addEventListener(t, (e) => { e.preventDefault(); row.classList.add('is-over'); }));
  ['dragleave', 'drop'].forEach((t) => row.addEventListener(t, () => row.classList.remove('is-over')));
  row.addEventListener('drop', (e) => { e.preventDefault(); if (e.dataTransfer.files[0]) load(e.dataTransfer.files[0]); });
  return { useSample };
})();
['dragenter', 'dragover'].forEach((t) => drop.addEventListener(t, (e) => { e.preventDefault(); drop.classList.add('is-over'); }));
['dragleave', 'drop'].forEach((t) => drop.addEventListener(t, () => drop.classList.remove('is-over')));
drop.addEventListener('drop', (e) => {
  e.preventDefault();
  const f = e.dataTransfer.files[0];
  if (f) loadFile(f);
});

document.addEventListener('keydown', (e) => {
  if (e.ctrlKey || e.metaKey || e.altKey || e.target.closest('input')) return;
  if (e.code === 'Space') {
    if (e.target.closest('button, label') || !buffer) return; // a focused button handles its own Space
    e.preventDefault(); playing ? stop() : play();
  } else if (e.key === 'b' || e.key === 'B') setBypass(!bypass);
});

// ---------- UI: waveform with loop selection ----------
const waveform = (() => {
  const canvas = $('.wave canvas');
  const g = canvas.getContext('2d');
  let peaks = null;
  let drag = null; // new selection {t0, x0, moved, t1} or an edge being moved {edge: 'start'|'end', t}
  const GRAB = 6;     // px either side of a loop edge that picks the edge up
  const css = getComputedStyle(root);

  function setBuffer(buf) {
    const w = canvas.clientWidth;
    const cols = Math.max(1, Math.floor(w));
    peaks = new Float32Array(cols * 2);
    const chans = [...Array(buf.numberOfChannels).keys()].map((c) => buf.getChannelData(c));
    const per = buf.length / cols;
    for (let x = 0; x < cols; x++) {
      let lo = 0, hi = 0;
      const a = Math.floor(x * per), b = Math.min(buf.length, Math.floor((x + 1) * per));
      for (const d of chans) for (let i = a; i < b; i++) { const v = d[i]; if (v < lo) lo = v; if (v > hi) hi = v; }
      peaks[2 * x] = lo; peaks[2 * x + 1] = hi;
    }
  }

  function draw() {
    const dpr = devicePixelRatio || 1;
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr);
      if (buffer) setBuffer(buffer);
    }
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    if (!peaks || !buffer) return;
    const dur = buffer.duration;
    const sel = selection();
    const xs = (sel.start / dur) * w, xe = (sel.end / dur) * w;
    const whole = sel.start === 0 && sel.end === dur;
    if (!whole) {
      g.fillStyle = css.getPropertyValue('--loop');
      g.fillRect(xs, 0, xe - xs, h);
    }
    const mid = h / 2, cols = peaks.length / 2;
    for (let x = 0; x < cols; x++) {
      const t = (x / cols) * dur;
      g.fillStyle = whole || (t >= sel.start && t < sel.end) ? css.getPropertyValue('--wave') : css.getPropertyValue('--wave-dim');
      const y0 = mid - peaks[2 * x + 1] * mid * 0.95, y1 = mid - peaks[2 * x] * mid * 0.95;
      g.fillRect(x, y0, 1, Math.max(1, y1 - y0));
    }
    if (!whole) { // grips on the loop edges
      g.fillStyle = css.getPropertyValue('--text');
      for (const x of [xs, xe]) { g.fillRect(Math.round(x) - 1, 0, 2, h); g.fillRect(Math.round(x) - 4, 0, 8, 10); }
    }
    const px = (position() / dur) * w;
    g.fillStyle = css.getPropertyValue('--text');
    g.fillRect(Math.round(px) - 1, 0, 2, h);
  }

  function selection() {
    if (!drag) return loop;
    if (drag.edge === 'start') return { start: Math.min(drag.t, loop.end - 0.05), end: loop.end };
    if (drag.edge === 'end') return { start: loop.start, end: Math.max(drag.t, loop.start + 0.05) };
    return drag.moved ? { start: Math.min(drag.t0, drag.t1), end: Math.max(drag.t0, drag.t1) } : loop;
  }
  const timeAt = (e) => {
    const r = canvas.getBoundingClientRect();
    return Math.min(1, Math.max(0, (e.clientX - r.left) / r.width)) * buffer.duration;
  };
  function edgeAt(e) { // the loop edge under the pointer, if the loop is not the whole file
    if (!buffer || (loop.start === 0 && loop.end === buffer.duration)) return null;
    const r = canvas.getBoundingClientRect();
    const x = e.clientX - r.left, xs = (loop.start / buffer.duration) * r.width, xe = (loop.end / buffer.duration) * r.width;
    const ds = Math.abs(x - xs), de = Math.abs(x - xe);
    if (Math.min(ds, de) > GRAB) return null;
    return ds <= de ? 'start' : 'end';
  }
  canvas.addEventListener('pointerdown', (e) => {
    if (!buffer) return;
    canvas.setPointerCapture(e.pointerId);
    const edge = edgeAt(e);
    drag = edge ? { edge, t: timeAt(e) } : { t0: timeAt(e), x0: e.clientX, moved: false };
  });
  canvas.addEventListener('pointermove', (e) => {
    if (!drag) { canvas.style.cursor = edgeAt(e) ? 'ew-resize' : ''; return; }
    if (drag.edge) { drag.t = timeAt(e); return; }
    if (Math.abs(e.clientX - drag.x0) > 4) drag.moved = true;
    if (drag.moved) drag.t1 = timeAt(e);
  });
  canvas.addEventListener('pointerup', (e) => {
    if (!drag) return;
    const t = timeAt(e);
    if (drag.edge) { drag.t = t; const sel = selection(); drag = null; setLoop(sel.start, sel.end); return; }
    if (drag.moved) setLoop(Math.min(drag.t0, t), Math.max(drag.t0, t));
    else { // click: whole file, play from here
      loop = { start: 0, end: buffer.duration };
      if (playing) startAt(t); else startOffset = t;
      ui.update();
    }
    drag = null;
  });

  (function frame() { draw(); requestAnimationFrame(frame); })();
  return { setBuffer };
})();

// ---------- UI: plugin panel (built from the manifest) ----------
const pluginEl = $('.plugin');

function sendParam(i) { send({ type: 'param', index: i, value: values[i] }); }

// ---------- typing a value: right-click any control (or click a knob's value) ----------
const entry = document.createElement('input');
entry.className = 'value-entry';
entry.type = 'text';
entry.hidden = true;
document.body.append(entry);
let entryFor = null;
function openValueEntry(e, i, after) {
  e.preventDefault();
  const p = params[i];
  entryFor = { i, after };
  entry.value = p.type === 'choice' ? String(p.options[Math.round(values[i])]) : p.type === 'bool' ? (values[i] > 0.5 ? 'On' : 'Off') : format(p, values[i]);
  entry.style.left = `${Math.min(innerWidth - 130, Math.max(4, e.clientX - 10))}px`;
  entry.style.top = `${Math.min(innerHeight - 32, Math.max(4, e.clientY - 14))}px`;
  entry.hidden = false;
  entry.focus();
  entry.select();
}
function closeEntry(apply) {
  if (entry.hidden) return;
  const target = entryFor;
  entry.hidden = true;
  entryFor = null;
  if (!apply || !target) return;
  const p = params[target.i];
  let v = valueFromText(p, entry.value);
  if (!Number.isFinite(v)) return;
  if (p.type === 'choice' || p.type === 'int') v = Math.round(v);
  if (p.min != null) v = Math.min(p.max, Math.max(p.min, v));
  values[target.i] = v;
  sendParam(target.i);
  target.after?.();
}
entry.addEventListener('keydown', (e) => {
  if (e.key === 'Enter') closeEntry(true);
  else if (e.key === 'Escape') closeEntry(false);
  e.stopPropagation(); // Space and B are typed, not play / bypass
});
entry.addEventListener('blur', () => closeEntry(false));

// Shared controls for every parameter-driven element: drag, wheel, keys, double-click reset.
function bindControl(el, i, { dragPx, axis, render, absolute }) {
  const p = params[i];
  const steps = p.type === 'choice' ? 1 / (p.max - p.min) : 0; // a choice moves by whole ones
  const setNorm = (n) => { values[i] = steps ? Math.round(fromNorm(p, n)) : fromNorm(p, n); sendParam(i); render(); };
  let drag = null;
  el.addEventListener('contextmenu', (e) => openValueEntry(e, i, render));
  el.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    el.setPointerCapture(e.pointerId);
    drag = { x: e.clientX, y: e.clientY, n: toNorm(p, values[i]) };
    el.focus();
    if (absolute) setNorm(absolute(e));
  });
  el.addEventListener('pointermove', (e) => {
    if (!drag) return;
    if (absolute) { setNorm(absolute(e)); return; }
    const px = axis === 'x' ? e.clientX - drag.x : (e.clientX - drag.x) - (e.clientY - drag.y);
    setNorm(drag.n + px / (dragPx() * (e.shiftKey ? 5 : 1)));
  });
  el.addEventListener('pointerup', () => { drag = null; });
  el.addEventListener('dblclick', () => { values[i] = p.default; sendParam(i); render(); });
  el.addEventListener('wheel', (e) => {
    e.preventDefault();
    setNorm(toNorm(p, values[i]) - Math.sign(e.deltaY) * (steps || (e.shiftKey ? 0.005 : 0.02)));
  }, { passive: false });
  el.addEventListener('keydown', (e) => {
    const step = steps || (e.shiftKey ? 0.002 : 0.01);
    const k = { ArrowUp: step, ArrowRight: step, ArrowDown: -step, ArrowLeft: -step, PageUp: 0.1, PageDown: -0.1 }[e.key];
    if (k) { e.preventDefault(); setNorm(toNorm(p, values[i]) + k); }
    else if (e.key === 'Home') { e.preventDefault(); setNorm(0); }
    else if (e.key === 'End') { e.preventDefault(); setNorm(1); }
  });
}

const ANGLE = 0.75 * Math.PI; // same sweep as the VST3 knobs
function arcPath(r, a0, a1) {
  const p = (a) => [50 + r * Math.sin(a), 50 - r * Math.cos(a)];
  const [x0, y0] = p(a0), [x1, y1] = p(a1);
  const large = Math.abs(a1 - a0) > Math.PI ? 1 : 0;
  return `M${x0.toFixed(2)} ${y0.toFixed(2)}A${r} ${r} 0 ${large} 1 ${x1.toFixed(2)} ${y1.toFixed(2)}`;
}

function makeKnob(id) {
  const i = indexOf[id], p = params[i];
  const el = document.createElement('div');
  el.className = 'knob';
  el.innerHTML = `<span class="knob-label">${p.name}</span>
    <div class="dial" role="slider" tabindex="0" aria-label="${p.name}">
      <svg viewBox="0 0 100 100" aria-hidden="true">
        <path class="track" d="${arcPath(46, -ANGLE, ANGLE)}"/><path class="fill"/>
        <circle class="body" cx="50" cy="50" r="35"/><line class="pointer"/>
      </svg>
    </div>
    <span class="knob-value"></span>`;
  const dial = el.querySelector('.dial');
  const fill = el.querySelector('.fill'), ptr = el.querySelector('.pointer'), text = el.querySelector('.knob-value');
  function render() {
    const n = toNorm(p, values[i]);
    const a = -ANGLE + 2 * ANGLE * n;
    fill.setAttribute('d', n > 0.001 ? arcPath(46, -ANGLE, a) : '');
    const s = Math.sin(a), c = -Math.cos(a);
    ptr.setAttribute('x1', (50 + 9 * s).toFixed(2)); ptr.setAttribute('y1', (50 + 9 * c).toFixed(2));
    ptr.setAttribute('x2', (50 + 31 * s).toFixed(2)); ptr.setAttribute('y2', (50 + 31 * c).toFixed(2));
    text.textContent = format(p, values[i]);
    dial.setAttribute('aria-valuenow', String(values[i]));
    dial.setAttribute('aria-valuetext', text.textContent);
  }
  bindControl(dial, i, { dragPx: () => 250, axis: 'xy', render });
  text.addEventListener('click', (e) => openValueEntry(e, i, render));
  text.addEventListener('contextmenu', (e) => openValueEntry(e, i, render));
  if (p.tip) el.title = p.tip;
  el.render = render;
  render();
  return el;
}

// A section switch: amber lamp and name, like the VST3.
function makeSection(def, onToggle) {
  const ti = indexOf[def.toggle];
  const sec = document.createElement('section');
  sec.className = 'section';
  sec.innerHTML = `<button class="lamp" type="button" aria-pressed="false">${def.label}</button><div class="knobs"></div>`;
  const btn = sec.querySelector('.lamp');
  if (params[ti].tip) btn.title = params[ti].tip;
  const sync = () => {
    const on = values[ti] > 0.5;
    btn.setAttribute('aria-pressed', String(on));
    sec.classList.toggle('is-off', !on);
    onToggle?.(def.toggle);
  };
  btn.addEventListener('click', () => { values[ti] = values[ti] > 0.5 ? 0 : 1; sendParam(ti); sync(); });
  def.knobs.forEach((id) => sec.querySelector('.knobs').append(makeKnob(id)));
  sec.sync = sync;
  return sec;
}

// Vectorscope: shows the output (L to the left, R to the right, mid up) and is the control for one parameter.
function makeScope(def) {
  const i = indexOf[def.param], p = params[i];
  const el = document.createElement('div');
  el.className = 'scope';
  el.setAttribute('role', 'slider');
  el.tabIndex = 0;
  el.setAttribute('aria-label', `${def.label}（左右にドラッグ）`);
  el.innerHTML = `<canvas></canvas><span class="scope-name">${def.label}</span><span class="scope-value"></span>`;
  const canvas = el.querySelector('canvas'), g = canvas.getContext('2d');
  const valueEl = el.querySelector('.scope-value');
  const css = getComputedStyle(document.documentElement);
  const col = (n) => css.getPropertyValue(n).trim();
  let samples = null, envelope = 0, active = true, hover = false;
  if (p.tip) el.title = p.tip;
  // The side where the drag began decides the direction: past the centre the value stays 0
  let side = 1;
  el.addEventListener('pointerdown', (e) => {
    const r = canvas.getBoundingClientRect();
    side = e.clientX < r.left + r.width / 2 ? -1 : 1;
  });

  function draw() {
    const dpr = devicePixelRatio || 1;
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr);
    }
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    const cx = w / 2, cy = h / 2, half = Math.min(w, h) / 2 - 10, dq = half * Math.SQRT1_2;
    g.strokeStyle = col('--ix-grid'); g.lineWidth = 1;
    g.beginPath();
    g.moveTo(cx, cy - half); g.lineTo(cx, cy + half);
    g.moveTo(cx - half, cy); g.lineTo(cx + half, cy);
    g.moveTo(cx - dq, cy - dq); g.lineTo(cx + dq, cy + dq);
    g.moveTo(cx + dq, cy - dq); g.lineTo(cx - dq, cy + dq);
    g.stroke();
    g.fillStyle = col('--ix-dim'); g.font = '11px system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
    g.fillText('L', cx - dq + 2, cy - dq + 2); g.fillText('R', cx + dq - 2, cy - dq + 2);

    const gx = half * toNorm(p, values[i]);
    g.strokeStyle = active ? col('--ix-text') : col('--ix-dim');
    g.globalAlpha = hover ? 0.7 : 0.35;
    g.setLineDash([3, 4]);
    g.beginPath(); g.moveTo(cx - gx, cy - half); g.lineTo(cx - gx, cy + half); g.moveTo(cx + gx, cy - half); g.lineTo(cx + gx, cy + half); g.stroke();
    g.setLineDash([]);

    if (samples) {
      const scale = 0.9 * half / Math.max(envelope, 0.02);
      g.globalAlpha = active ? 0.45 : 0.3;
      g.fillStyle = col('--ix-trace');
      for (let k = 0; k < samples.length; k += 2) {
        const l = samples[k], r = samples[k + 1];
        const x = Math.max(-half, Math.min(half, (r - l) * Math.SQRT1_2 * scale));
        const y = Math.max(-half, Math.min(half, (l + r) * Math.SQRT1_2 * scale));
        g.fillRect(cx + x - 0.75, cy - y - 0.75, 1.5, 1.5);
      }
    }
    g.globalAlpha = 1;
    valueEl.textContent = format(p, values[i]);
    el.setAttribute('aria-valuenow', String(values[i]));
    el.setAttribute('aria-valuetext', valueEl.textContent);
  }
  // The value is the distance from the centre line: centre = 0, either edge of the plot = maximum.
  const absolute = (e) => {
    const r = canvas.getBoundingClientRect();
    const half = Math.min(r.width, r.height) / 2 - 10;
    return Math.min(1, Math.max(0, (side * (e.clientX - (r.left + r.width / 2))) / half));
  };
  bindControl(el, i, { dragPx: () => canvas.clientWidth, axis: 'x', render: draw, absolute });
  el.addEventListener('pointerenter', () => { hover = true; draw(); });
  el.addEventListener('pointerleave', () => { hover = false; draw(); });
  new ResizeObserver(draw).observe(canvas);
  return {
    el,
    setSamples(s) {
      let peak = 0;
      for (const v of s) peak = Math.max(peak, Math.abs(v));
      envelope = Math.max(peak, envelope * 0.96);
      samples = s; draw();
    },
    setActive(toggleId) { if (toggleId === def.toggle) { active = values[indexOf[def.toggle]] > 0.5; draw(); } },
    draw,
  };
}

// ---------- plugin window: the default layout (manifest.layout), or a plugin's own module (manifest.ui) ----------
let pluginMeters = null;
function onMeters(d) {
  const down = d.wetDb < -0.05 ? [manifest.name, d.wetDb] : d.dryDb < -0.05 ? ['バイパス', d.dryDb] : null;
  matchValue.textContent = match && down ? `${down[0]} ${down[1].toFixed(1)} dB` : '';
  pluginMeters?.(d);
}

function mountDefault() {
  const L = manifest.layout;
  pluginEl.innerHTML = `<div class="ix-head"><span class="ix-name">${manifest.name}</span><span class="ix-brand">infræqnc</span></div>
    <div class="ix-body"><div class="ix-left"><div class="meters"></div></div><div class="ix-right"><div class="sections"></div><div class="out"></div></div></div>`;
  const scopeView = L.scope ? makeScope(L.scope) : null;
  if (scopeView) pluginEl.querySelector('.ix-left').prepend(scopeView.el);
  const sections = L.sections.map((d) => makeSection(d, (id) => scopeView?.setActive(id)));
  sections.forEach((s) => { pluginEl.querySelector('.sections').append(s); s.sync(); });
  pluginEl.querySelector('.out').append(makeKnob(L.output));

  const meterEls = L.meters.map((m) => {
    const el = document.createElement('div');
    el.className = 'meter';
    el.innerHTML = `<div class="meter-head"><span>${m.title}</span><span class="meter-value">–</span></div>
      <div class="meter-bar"><div class="meter-fill"></div><div class="meter-centre"></div><div class="meter-pos"></div></div>
      ${m.kind === 'correlation' ? '<div class="meter-scale"><span>-1</span><span>0</span><span>+1</span></div>' : ''}`;
    pluginEl.querySelector('.meters').append(el);
    return { def: m, el, shown: m.kind === 'correlation' ? 1 : 0 };
  });

  pluginMeters = (d) => {
    if (scopeView && d.scope) scopeView.setSamples(d.scope);
    for (const m of meterEls) {
      const v = d.values[m.def.index];
      m.shown += 0.25 * (v - m.shown);
      let norm, txt, bad = false;
      if (m.def.kind === 'correlation') {
        const c = Math.max(-1, Math.min(1, m.shown));
        norm = (c + 1) / 2; txt = c.toFixed(2); bad = c < 0;
      } else {
        const b = Math.max(-6, Math.min(6, m.shown));
        norm = (6 - b) / 12; // b > 0 means L is louder: the bar points left
        txt = Math.abs(m.shown) < 0.05 ? 'C' : `${Math.abs(m.shown).toFixed(1)} dB ${m.shown > 0 ? 'L' : 'R'}`;
      }
      norm = Math.min(1, Math.max(0, norm));
      const fill = m.el.querySelector('.meter-fill');
      fill.style.left = `${Math.min(norm, 0.5) * 100}%`;
      fill.style.width = `${Math.abs(norm - 0.5) * 100}%`;
      m.el.classList.toggle('is-bad', bad);
      m.el.querySelector('.meter-pos').style.left = `${norm * 100}%`;
      m.el.querySelector('.meter-value').textContent = txt;
    }
  };
}

if (manifest.ui) {
  const mod = await import(new URL(manifest.ui, base));
  const setValue = (i, v) => { values[i] = v; sendParam(i); };
  pluginMeters = mod.mount({
    el: pluginEl, manifest, params, values, indexOf, setValue, format, toNorm, fromNorm, bindControl, makeKnob, makeSection,
    valueEntry: openValueEntry, valueFromText,
    header: () => `<div class="ix-head"><span class="ix-name">${manifest.name}</span><span class="ix-brand">infræqnc</span></div>`,
  }) ?? null;
} else {
  mountDefault();
}

ui.update();
