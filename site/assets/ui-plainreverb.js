// PlainReverb's window for the demo: the same layout and behaviour as the VST3 editor
// (plugins/PlainReverb/Source/PluginEditor.cpp and ReverbView.cpp). Mounted by demo.js through manifest.json "ui".
//
// The picture: pitch upwards, time to the right.
//   The white curve is how long each pitch takes to die away; its points move Decay, Low and High.
//   What enters the reverb comes in at the left edge, drifts to the right as it ages and fades until it is gone at
//   the curve. Freeze stops it where it is.
//   The bracket at the left edge is the range that gets reverb.
//   The thin line is what comes out now, dry sound included: the louder, the further to the right.
//
// The VST3 also keeps your own presets and can tie the pre-delay to the song's tempo; the demo has neither a folder
// nor a song, so those buttons are shown but do nothing.

// Plain values by parameter id; everything else stays at its default. Mix and Freeze stay as they are
// (plugins/PlainReverb/Source/PluginProcessor.cpp, factoryPresets).
const PRESETS = [
  { name: 'Room', values: { type: 0, decay: 0.7, preDelay: 0, lowDecay: 1.1, highDecay: 0.5, highFreq: 6000, rangeLow: 80, rangeHigh: 20000 } },
  { name: 'Hall', values: {} },
  { name: 'Plate', values: { type: 2, decay: 1.9, preDelay: 0, lowDecay: 0.8, highDecay: 0.7, highFreq: 8000, rangeLow: 180, rangeHigh: 20000 } },
  { name: 'Vast', values: { type: 3, decay: 9, preDelay: 30, lowDecay: 1, highDecay: 0.45, rangeLow: 150, rangeHigh: 12000 } },
  { name: 'Drum Room', values: { type: 0, decay: 0.45, size: 0.35, preDelay: 0, lowDecay: 0.8, highDecay: 0.7, highFreq: 7000, rangeLow: 200, rangeHigh: 14000 } },
  { name: 'Long Pad', values: { type: 3, decay: 16, size: 0.6, preDelay: 0, modulation: 0.45, lowDecay: 0.7, lowFreq: 300, highDecay: 0.4, highFreq: 4000, rangeLow: 200, rangeHigh: 10000, width: 1.2, ducking: 0.35 } },
];
const KEPT = ['mix', 'freeze'];
const PRESET_TIP = '最初から入っているプリセットです';
const PRESET_BUTTONS = [
  ['Save', '今の設定をプリセットとして保存します。プラグインで使えます'],
  ['Delete', '選んでいる自作のプリセットを消します。プラグインで使えます'],
  ['Folder', 'プリセットの保存先のフォルダーを開きます。プラグインで使えます'],
];
const TYPE_TIPS = [
  '壁からのはね返りが先に届き、少し遅れて響きが続きます',
  '広いホールのように、なだらかに膨らむ響きです',
  '鉄板を震わせる機材の響きです。音が出てすぐに濃く響きます',
  '現実にはない広さの響きです。ゆっくりと膨らみます',
];
const SYNC_TIP = 'Pre-Delay を曲のテンポに合わせます。プラグインで使えます';
const VIEW_TIP = '入った音が右へ流れ、白い曲線の所で消えます。細い線は今出ている音です';
const DECAY_TIP = '響きが消えるまでの長さです。図の全体が一緒に動きます';

const MIN_HZ = 20, MAX_HZ = 20000, OCTAVES = Math.log2(MAX_HZ / MIN_HZ);
const HALF = 4, LONGEST = 32; // the flow loses half its speed every HALF seconds; LONGEST is the right edge
const COLUMNS = 3300, FLOW_DEPTH = 58; // ten milliseconds each; dB below the brightest level still seen
const OUT_POINTS = 160, OUT_FLOOR = -72, OUT_SPAN = 66, OUT_WIDTH = 230, OUT_FALL = 60; // dB, px, dB a second
const AXIS_TEXT = '#7f8286', TEXT = '#e6e5e1', DISPLAY = '#151618', AMBER = '#f0a43a';

const clamp = (x, lo, hi) => Math.min(hi, Math.max(lo, x));
const tilt = (hz) => 3 * Math.log2(hz / 1000); // music falls off by about this much
const inSeconds = (s) => `${s.toFixed(s < 1 ? 2 : s < 10 ? 1 : 0)} s`;

// ---------- reverb::Engine::decayAt: how long a pitch lasts with these settings ----------
const TYPE_LINES = [[18, 3.0], [36, 2.7], [14, 4.4], [92, 2.8]]; // shortest line in ms, and the longest relative to it
function shelfDb(gainDb, x) {
  const r2 = 10 ** (gainDb / 20);
  return 10 * Math.log10((x * x + r2) / (x * x + 1 / r2));
}
export function decayAt(p, hz) {
  const [min, spread] = TYPE_LINES[Math.round(p.type)];
  const len = min * 0.001 * Math.sqrt(spread) * 2.5 ** (2 * p.size - 1);
  const highHz = clamp(p.highFreq, 500, 20000), lowHz = clamp(p.lowFreq, 20, 0.5 * highHz);
  const mid = 60 / p.decay, low = 60 / (p.decay * p.lowDecay), high = 60 / (p.decay * p.highDecay);
  const loss = len * mid - shelfDb(len * (mid - low), hz / lowHz) - shelfDb(len * (mid - high), highHz / hz);
  return (60 * len) / Math.max(1e-9, loss);
}

function fft(re, im) {
  const n = re.length;
  for (let i = 1, j = 0; i < n; i++) {
    let bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const ang = (-2 * Math.PI) / len, wr = Math.cos(ang), wi = Math.sin(ang);
    for (let i = 0; i < n; i += len) {
      let cr = 1, ci = 0;
      for (let k = 0; k < len / 2; k++) {
        const a = i + k, b = a + len / 2;
        const vr = re[b] * cr - im[b] * ci, vi = re[b] * ci + im[b] * cr;
        re[b] = re[a] - vr; im[b] = im[a] - vi; re[a] += vr; im[a] += vi;
        const t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
      }
    }
  }
}
// Power per bin of a mono stretch, a full-scale sine reading 1
function power(samples) {
  const n = samples.length, re = new Float32Array(n), im = new Float32Array(n), norm = (4 / n) ** 2;
  for (let i = 0; i < n; i++) re[i] = samples[i] * (0.5 - 0.5 * Math.cos((2 * Math.PI * i) / n));
  fft(re, im);
  const out = new Float32Array(n / 2);
  for (let k = 0; k < n / 2; k++) out[k] = (re[k] * re[k] + im[k] * im[k]) * norm;
  return out;
}

export function mount(api) {
  const { el, params, values, indexOf, setValue, makeKnob, format } = api;
  const v = (id) => values[indexOf[id]];
  const set = (id, x) => { const p = params[indexOf[id]]; setValue(indexOf[id], clamp(x, p.min, p.max)); };
  const text = (id) => format(params[indexOf[id]], v(id));

  el.classList.add('cd', 'pr');
  el.innerHTML = `${api.header()}<div class="cd-body">
      <div class="cd-left">
        <div class="cd-view" role="application" tabindex="0" aria-label="響きの長さと範囲の図" title="${VIEW_TIP}"><canvas></canvas></div>
        <div class="pr-types" role="radiogroup" aria-label="Type"></div>
        <div class="pr-knobs"></div>
      </div>
      <div class="cd-right">
        <h3 class="sec-title">Presets</h3><div class="cd-presets" role="radiogroup" aria-label="プリセット" title="${PRESET_TIP}"></div>
        <div class="cd-preset-buttons">${PRESET_BUTTONS.map(([n, t]) => `<button type="button" aria-disabled="true" title="${t}">${n}</button>`).join('')}</div>
        <section class="section pr-out"></section>
        <button class="pr-freeze" type="button" aria-pressed="false" title="${params[indexOf.freeze].tip}"><span class="lamp-dot"></span>Freeze</button>
      </div></div>`;

  // ---------- knobs and switches ----------
  const knobs = {};
  const place = (id, parent, big) => { const k = makeKnob(id); if (big) k.classList.add('big'); knobs[id] = k; parent.append(k); };
  const row = el.querySelector('.pr-knobs'), out = el.querySelector('.pr-out');
  place('decay', row, true);
  place('size', row);
  place('preDelay', row);
  row.insertAdjacentHTML('beforeend', `<button class="lamp pr-sync" type="button" aria-disabled="true" title="${SYNC_TIP}">Sync</button>`);
  place('diffusion', row);
  place('modulation', row);
  place('width', out);
  place('ducking', out);
  place('mix', out, true);

  const typeButtons = params[indexOf.type].options.map((name, i) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.className = 'lamp';
    b.setAttribute('role', 'radio');
    b.textContent = name;
    b.title = TYPE_TIPS[i];
    b.addEventListener('click', () => { setValue(indexOf.type, i); sync(); });
    el.querySelector('.pr-types').append(b);
    return b;
  });
  const freezeButton = el.querySelector('.pr-freeze');
  freezeButton.addEventListener('click', () => { setValue(indexOf.freeze, v('freeze') > 0.5 ? 0 : 1); sync(); });

  const presetButtons = PRESETS.map((pr) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.setAttribute('role', 'radio');
    b.textContent = pr.name;
    b.addEventListener('click', () => {
      params.forEach((p, i) => { if (!KEPT.includes(p.id)) setValue(i, pr.values[p.id] ?? p.default); });
      sync();
    });
    el.querySelector('.cd-presets').append(b);
    return b;
  });

  // Everything that shows a value, after any change
  function sync() {
    for (const k of Object.values(knobs)) k.render();
    typeButtons.forEach((b, i) => {
      const on = i === Math.round(v('type'));
      b.setAttribute('aria-checked', String(on));
      b.setAttribute('aria-pressed', String(on));
    });
    const frozen = v('freeze') > 0.5;
    freezeButton.setAttribute('aria-pressed', String(frozen));
    knobs.decay.style.opacity = frozen ? 0.45 : 1;
    mark();
  }
  // A preset is lit while every parameter it sets still has its value
  function mark() {
    presetButtons.forEach((b, k) => {
      const pv = PRESETS[k].values;
      b.setAttribute('aria-checked', String(params.every((p, i) => KEPT.includes(p.id) || Math.abs(values[i] - (pv[p.id] ?? p.default)) < 1e-6)));
    });
  }

  // ---------- the picture ----------
  const box = el.querySelector('.cd-view'), canvas = box.querySelector('canvas'), g = canvas.getContext('2d');
  const small = document.createElement('canvas'), sg = small.getContext('2d');
  let hover = null, grab = null, down = null;
  // The editor draws in a 600 x 392 window; the page may show it smaller, so everything is laid out in those units
  const W = 600, H = 392, L = 52, R = 580, TOP = 22, BOTTOM = 346, PW = R - L, PH = BOTTOM - TOP, ROWS = PH / 2;
  const REACH = 1 - 2 ** (-LONGEST / HALF);
  const X = (s) => L + (PW * (1 - 2 ** (-s / HALF))) / REACH;
  const secondsAt = (x) => -HALF * Math.log2(1 - clamp((x - L) / PW, 0, 1) * REACH);
  const Y = (hz) => BOTTOM - (PH * Math.log2(hz / MIN_HZ)) / OCTAVES;
  const rowHz = Float64Array.from({ length: ROWS }, (_, r) => MIN_HZ * 2 ** ((OCTAVES * (ROWS - r - 0.5)) / ROWS));
  const ages = Float64Array.from({ length: PW }, (_, x) => secondsAt(L + x + 0.5));
  small.width = PW;
  small.height = ROWS;
  const image = sg.createImageData(PW, ROWS);
  const life = new Float64Array(ROWS);
  const settings = () => Object.fromEntries(params.map((p, i) => [p.id, values[i]]));

  // What went in: one column of levels in dB every 10 ms, kept as long as it can be seen
  const history = new Float32Array(ROWS * COLUMNS).fill(-200);
  let columns = 0, lastHeard = -1, topDb = -50, newest = 0, flow = 0;
  let ring = new Float32Array(16384), total = 0, next = 0, rate = 48000; // the input, and how far it has been looked at
  const outDb = new Float32Array(OUT_POINTS).fill(OUT_FLOOR);
  let stale = true, shown = ''; // whether the picture is out of date, and what it was drawn for
  let heard = null; // the latest stretch of output, mono

  const windowFor = (fs) => (fs <= 50000 ? 2048 : fs <= 100000 ? 4096 : 8192);
  function takeInput(samples, fs) {
    rate = fs;
    for (let i = 0; i < samples.length; i++) ring[(total + i) & (ring.length - 1)] = samples[i];
    total += samples.length;
    const hop = Math.round(rate / 100), n = windowFor(rate);
    if (v('freeze') > 0.5) { next = total; return; } // nothing gets in
    if (total - next > ring.length - n) next = total - hop;
    const part = new Float32Array(n);
    while (next + hop <= total) {
      next += hop;
      for (let i = 0; i < n; i++) { const at = next - n + i; part[i] = at >= 0 ? ring[at & (ring.length - 1)] : 0; }
      const p = power(part), base = (columns % COLUMNS) * ROWS;
      let loudest = -200;
      for (let r = 0; r < ROWS; r++) {
        // Between two bins, or the loudest of the bins the row covers
        const q = (rowHz[r] * n) / rate, half = q * (2 ** (OCTAVES / ROWS / 2) - 1);
        const k = Math.min(n / 2 - 2, Math.floor(q)), t = Math.min(1, q - k);
        let e = p[k] * (1 - t) + p[k + 1] * t;
        for (let b = Math.ceil(q - half); b <= q + half && b < n / 2; b++) e = Math.max(e, p[b]);
        const db = 10 * Math.log10(e + 1e-20) + tilt(rowHz[r]);
        history[base + r] = db;
        if (db > loudest) loudest = db;
      }
      topDb = Math.max(-50, loudest, topDb - 0.01);
      if (loudest > topDb - FLOW_DEPTH) lastHeard = columns;
      columns++;
    }
    newest = (columns * hop - 0.5 * n) / rate; // a column's sound sits around the middle of its window
  }

  function updateOutput(dt) {
    let p = null;
    if (heard) { p = power(heard); heard = null; }
    const perHz = p ? (2 * p.length) / rate : 0;
    for (let i = 0; i < OUT_POINTS; i++) {
      let db = OUT_FLOOR;
      if (p) {
        const f0 = MIN_HZ * 2 ** ((OCTAVES * i) / OUT_POINTS), f1 = f0 * 2 ** (OCTAVES / OUT_POINTS);
        const k0 = clamp(Math.floor(f0 * perHz), 1, p.length - 1), k1 = clamp(Math.ceil(f1 * perHz), k0, p.length - 1);
        let e = 0;
        for (let k = k0; k <= k1; k++) e = Math.max(e, p[k]);
        db = 10 * Math.log10(e + 1e-20) + tilt(f0);
      }
      const to = Math.max(OUT_FLOOR, db, outDb[i] - OUT_FALL * dt);
      if (Math.abs(to - outDb[i]) > 0.05) stale = true;
      outDb[i] = to;
    }
  }

  function drawFlow(frozen) {
    const d = image.data, hop = Math.round(rate / 100) / rate, middle = (0.5 * windowFor(rate)) / rate;
    const oldest = Math.max(0, columns - COLUMNS), floor = topDb - FLOW_DEPTH;
    const ends = life.map((s) => Math.max(1, X(s) - L));
    for (let x = 0; x < PW; x++) {
      const age = ages[x], q = (flow - age + middle) / hop - 1, c = Math.floor(q), t = q - c;
      const span = (0.5 * (secondsAt(L + x + 1) - secondsAt(L + x))) / hop;
      const some = columns > 0 && c >= oldest;
      const a = some ? (Math.min(c, columns - 1) % COLUMNS) * ROWS : 0, b = some ? (Math.min(c + 1, columns - 1) % COLUMNS) * ROWS : 0;
      const from = Math.max(oldest, Math.ceil(q - span)), to = Math.min(columns - 1, Math.floor(q + span));
      for (let r = 0; r < ROWS; r++) {
        let alpha = frozen ? 16 : Math.max(0, 26 * (1 - x / ends[r])); // the effect itself, faint
        if (some && age < life[r]) {
          let db = history[a + r] * (1 - t) + history[b + r] * t;
          for (let k = from; k <= to; k++) db = Math.max(db, history[(k % COLUMNS) * ROWS + r]); // the loudest, so that nothing flickers
          const level = (db - floor) / FLOW_DEPTH;
          if (level > 0) alpha += 250 * (Math.min(1, level) * (1 - age / life[r])) ** 1.15;
        }
        const o = (r * PW + x) * 4;
        d[o] = 230; d[o + 1] = 229; d[o + 2] = 225; d[o + 3] = alpha;
      }
    }
    sg.putImageData(image, 0, 0);
  }

  const pointHz = (id) => (id === 'low' ? v('lowFreq') / 1.25 : id === 'high' ? Math.min(18000, v('highFreq') * 1.5) : Math.sqrt(v('lowFreq') * v('highFreq')));
  const pointAt = (id) => { const f = pointHz(id); return [X(Math.min(LONGEST, decayAt(settings(), f))), Y(f)]; };
  const font = (px, bold) => `${bold ? '700 ' : ''}${px}px "Segoe UI", "Yu Gothic UI", system-ui, sans-serif`;
  const label = (s, x, y, align, colour = AXIS_TEXT) => { g.fillStyle = colour; g.textAlign = align; g.fillText(s, x, y); };

  function draw() {
    const dpr = devicePixelRatio || 1, w = canvas.clientWidth, h = canvas.clientHeight;
    if (!w) return;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr);
    }
    g.setTransform((w * dpr) / W, 0, 0, (h * dpr) / H, 0, 0);
    g.clearRect(0, 0, W, H);
    const p = settings(), frozen = p.freeze > 0.5, strength = frozen ? 0.45 : 1;
    for (let r = 0; r < ROWS; r++) life[r] = decayAt(p, rowHz[r]);
    const yHigh = Y(p.rangeHigh), yLow = Y(p.rangeLow);

    drawFlow(frozen);
    g.save();
    g.beginPath(); g.rect(L, yHigh, PW, yLow - yHigh); g.clip();
    g.drawImage(small, L, TOP, PW, PH);
    g.restore();

    // Grid: a line every second for as long as they stay apart, a number where it fits
    g.font = font(11); g.textBaseline = 'middle'; g.lineWidth = 1; g.strokeStyle = 'rgba(255, 255, 255, 0.07)';
    const stroke = (x0, y0, x1, y1) => { g.beginPath(); g.moveTo(x0, y0); g.lineTo(x1, y1); g.stroke(); };
    let line = -99, number = -99;
    for (let t = 0; t <= 30; t++) {
      const x = X(t);
      if (x - line < 9) continue;
      line = x;
      stroke(Math.round(x) + 0.5, TOP, Math.round(x) + 0.5, BOTTOM);
      if (x - number < 36) continue;
      number = x;
      label(`${t} s`, x, BOTTOM + 16, 'center');
    }
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
      const y = Math.round(Y(f)) + 0.5;
      stroke(L, y, R, y);
      label(f >= 1000 ? `${f / 1000}k` : String(f), L - 8, y, 'right');
    }
    label('Hz', L - 8, TOP + 2, 'right');

    // What comes out now
    g.strokeStyle = '#d5d6d8'; g.lineWidth = 1.3; g.lineJoin = 'round';
    g.beginPath();
    outDb.forEach((db, i) => g.lineTo(L + clamp((db - OUT_FLOOR) / OUT_SPAN, 0, 1) * OUT_WIDTH, BOTTOM - (PH * (i + 0.5)) / OUT_POINTS));
    g.stroke();

    // How long each pitch lasts
    g.save();
    g.beginPath(); g.rect(L - 2, TOP, PW + 4, PH); g.clip();
    g.globalAlpha = strength; g.strokeStyle = TEXT; g.lineWidth = 2.2;
    g.beginPath(); g.moveTo(X(life[0]), TOP);
    life.forEach((s, r) => g.lineTo(X(s), TOP + (PH * (r + 0.5)) / ROWS));
    g.lineTo(X(life[ROWS - 1]), BOTTOM);
    g.stroke();
    g.restore();

    // The range
    const hot = (id) => hover === id || grab === id || hover === 'range' || grab === 'range';
    g.fillStyle = hot('range') ? '#fff' : TEXT;
    g.fillRect(L - 1, yHigh, 6, yLow - yHigh);
    g.font = font(11.5); g.lineWidth = 1;
    for (const [id, name, y] of [['rangeHigh', 'High Range', yHigh], ['rangeLow', 'Low Range', yLow]]) {
      g.strokeStyle = hot(id) ? TEXT : '#a5a7ab';
      stroke(L, Math.round(y) + 0.5, R, Math.round(y) + 0.5);
      g.fillStyle = hot(id) ? '#fff' : TEXT;
      g.fillRect(L - 1, y - 4, 22, 8);
      label(`${name}  ${text(id)}`, R - 8, y + 20 > BOTTOM ? y - 11 : y + 12, 'right', TEXT);
    }

    if (frozen) {
      g.fillStyle = AMBER;
      g.fillRect(R - 1.5, TOP, 3, PH);
      g.font = font(12);
      label('Freeze', R - 10, BOTTOM - 13, 'right', AMBER);
    }

    for (const [id, name, ratio] of [['low', 'Low', p.lowDecay], ['high', 'High', p.highDecay], ['decay', 'Decay', 1]]) {
      const [x, y] = pointAt(id), main = id === 'decay', on = hover === id || grab === id, r = (main ? 8 : 6) + (on ? 1 : 0);
      g.beginPath(); g.arc(x, y, r, 0, 2 * Math.PI);
      g.fillStyle = on ? TEXT : DISPLAY; g.fill();
      g.globalAlpha = strength; g.strokeStyle = TEXT; g.lineWidth = 2.2; g.stroke();
      g.font = main ? font(15.5, true) : font(12.5);
      const toLeft = x > R - 150;
      const freq = on && !main ? `  ${text(id === 'low' ? 'lowFreq' : 'highFreq')}` : '';
      label(`${name}  ${inSeconds(p.decay * ratio)}${freq}`, x + (toLeft ? -r - 8 : r + 8), y, toLeft ? 'right' : 'left', TEXT);
      g.globalAlpha = 1;
    }
  }

  // ---------- moving things ----------
  const idsFor = (item) => ({ decay: ['decay'], low: ['lowDecay', 'lowFreq'], high: ['highDecay', 'highFreq'], rangeLow: ['rangeLow'],
    rangeHigh: ['rangeHigh'], range: ['rangeLow', 'rangeHigh'] })[item] ?? []; // the first is the one right-click opens
  function hitTest([x, y]) {
    let best = null, nearest = 13;
    for (const id of ['decay', 'low', 'high']) {
      const [px, py] = pointAt(id), d = Math.hypot(px - x, py - y);
      if (d < nearest) { nearest = d; best = id; }
    }
    if (best) return best;
    if (x < L - 6 || x > R) return null;
    const yHigh = Y(v('rangeHigh')), yLow = Y(v('rangeLow')), reach = x < L + 24 ? 8 : 5;
    if (Math.abs(y - yHigh) <= reach) return 'rangeHigh';
    if (Math.abs(y - yLow) <= reach) return 'rangeLow';
    return x <= L + 9 && y > yHigh && y < yLow ? 'range' : null;
  }
  const local = (e) => { const r = canvas.getBoundingClientRect(); return [((e.clientX - r.left) * W) / r.width, ((e.clientY - r.top) * H) / r.height]; };
  function setHover(item) {
    if (item === hover) return;
    hover = item;
    box.style.cursor = !item ? 'default' : item === 'decay' ? 'ew-resize' : item === 'low' || item === 'high' ? 'move' : 'ns-resize';
    box.title = !item ? VIEW_TIP : item === 'decay' ? DECAY_TIP : params[indexOf[idsFor(item)[0]]].tip;
  }
  box.addEventListener('contextmenu', (e) => {
    const ids = idsFor(hitTest(local(e)));
    if (ids.length) api.valueEntry(e, indexOf[ids[0]], sync);
  });
  box.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    const at = local(e);
    grab = hitTest(at);
    if (!grab) return;
    box.setPointerCapture(e.pointerId);
    down = { at, values: idsFor(grab).map(v) };
  });
  box.addEventListener('pointermove', (e) => {
    const [x, y] = local(e);
    if (!grab) { setHover(hitTest([x, y])); return; }
    const octaves = (OCTAVES * (down.at[1] - y)) / PH, [a, b] = down.values;
    // The press keeps its distance to the point; the time changes by the ratio of the two places
    const longer = (s) => { const was = clamp(s, 0.05, LONGEST); return Math.max(0.02, secondsAt(X(was) + x - down.at[0])) / was; };
    if (grab === 'decay') set('decay', a * longer(a));
    else if (grab === 'low' || grab === 'high') {
      const [ratio, freq] = idsFor(grab);
      set(ratio, a * longer(a * v('decay')));
      set(freq, b * 2 ** octaves);
    } else if (grab === 'rangeLow') set('rangeLow', Math.min(a * 2 ** octaves, v('rangeHigh') / 2)); // at least an octave wide
    else if (grab === 'rangeHigh') set('rangeHigh', Math.max(a * 2 ** octaves, v('rangeLow') * 2));
    else {
      const up = clamp(octaves, Math.min(0, Math.log2(MIN_HZ / a)), Math.max(0, Math.log2(MAX_HZ / b))); // both ends together
      set('rangeLow', a * 2 ** up);
      set('rangeHigh', b * 2 ** up);
    }
    sync();
  });
  const release = (e) => { grab = null; setHover(e ? hitTest(local(e)) : null); };
  box.addEventListener('pointerup', release);
  box.addEventListener('pointercancel', () => release(null));
  box.addEventListener('pointerleave', () => { if (!grab) setHover(null); });
  box.addEventListener('dblclick', (e) => {
    for (const id of idsFor(hitTest(local(e)))) setValue(indexOf[id], params[indexOf[id]].default);
    sync();
  });
  // The knobs change values on their own; the presets' lamps follow
  for (const t of ['pointermove', 'pointerup', 'wheel', 'keyup', 'dblclick', 'focusout']) {
    el.querySelector('.cd-body').addEventListener(t, () => requestAnimationFrame(mark), { passive: true });
  }

  let last = 0;
  (function frame(now = 0) {
    const dt = clamp((now - last) / 1000, 0, 0.1);
    last = now;
    // Sound arrives in lumps, 30 a second; the flow runs on the clock between them and is held close to what has arrived
    if (Math.abs(newest - flow) > 0.25) flow = newest;
    else if (v('freeze') < 0.5) flow = Math.max(flow, Math.min(newest, flow + dt + 0.1 * (newest - 0.04 - flow - dt)));
    updateOutput(dt);
    const visible = lastHeard >= 0 && columns - lastHeard < COLUMNS;
    const key = [values, hover, grab, canvas.clientWidth, devicePixelRatio, visible ? flow : 0].join();
    if (stale || key !== shown) draw(); // nothing sounds and nothing moves: no work
    stale = false;
    shown = key;
    requestAnimationFrame(frame);
  })();
  sync();

  return (d) => {
    if (d.input) takeInput(d.input, d.sampleRate);
    if (d.scope) {
      heard = new Float32Array(d.scope.length / 2);
      for (let i = 0; i < heard.length; i++) heard[i] = 0.5 * (d.scope[2 * i] + d.scope[2 * i + 1]);
    }
  };
}
