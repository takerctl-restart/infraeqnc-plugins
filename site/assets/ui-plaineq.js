// PlainEQ's window for the demo: the same layout and behaviour as the VST3 editor
// (plugins/PlainEQ/Source/PluginEditor.cpp and EqView.cpp). Mounted by demo.js through manifest.json "ui".
//
// The picture: the curves, the points on them, the sound as it comes in (filled) and as it goes out (a thin line).
// The curves come from the plugin's own code: a second instance of the .wasm works them out for the picture.
//
// The VST3 also keeps your own presets; the demo has no folder, so those buttons are shown but do nothing.

const POINTS = 8, LOW_CUT = 0, LOW_SHELF = 1, BELL = 2, HIGH_SHELF = 3, HIGH_CUT = 4, ALL = 0, CENTRE = 1, SIDES = 2;
const ORDERS = [1, 2, 3, 4, 6, 8]; // eq::kOrders
const isCut = (type) => type === LOW_CUT || type === HIGH_CUT;

// Plain values by parameter id; everything else goes to its default (plugins/PlainEQ/Source/PluginProcessor.cpp, factoryPresets)
const PRESETS = [
  { name: 'Default', values: {} },
  { name: 'Less Mud', values: { on1: 1, type1: LOW_CUT, freq1: 70, on2: 1, freq2: 280, gain2: -4, q2: 1.1 } },
  { name: 'Soft S', values: { on1: 1, freq1: 7600, gain1: -11, q1: 0.9, place1: CENTRE, dynamic1: 1, threshold1: -36, release1: 60 } },
  { name: 'Air', values: { on1: 1, type1: HIGH_SHELF, freq1: 9000, gain1: 4, q1: 0.6 } },
  { name: 'Wide Air', values: { on1: 1, type1: HIGH_SHELF, freq1: 5000, gain1: 6, q1: 0.7, place1: SIDES } },
  { name: 'Tight Low', values: { on1: 1, type1: LOW_CUT, freq1: 140, slope1: 3, place1: SIDES, on2: 1, type2: LOW_SHELF, freq2: 90, gain2: 2, q2: 0.7 } },
];
const FIRST_PRESET = 1; // the page opens with something to hear
const PRESET_BUTTONS = [
  ['Save', '今の設定をプリセットとして保存します。プラグインで使えます'],
  ['Delete', '選んでいる自作のプリセットを消します。プラグインで使えます'],
  ['Folder', 'プリセットの保存先のフォルダーを開きます。プラグインで使えます'],
];
const PRESET_TIP = '最初から入っているプリセットです';
const TAB_TIP = 'ダブルクリックで点の ON/OFF を切り替えます。OFF にしても位置と設定は残ります';
const HEAR_TIP = '押している間、この点が受け持つ音だけを鳴らします。こもりや耳に刺さる所を探せます';
const DYNAMIC_TIP = 'この高さの音が大きくなったときだけ効かせます。普段の音色を保ったまま、飛び出す音を抑えます';
const THRESHOLD_TIP = '帯は、この高さの音のいまの大きさです。白い印を超えた分だけ効きます';
const TYPES = [
  ['M2 14C5 14 6 4 10 4H22', '低い音を消します。要らない低音の整理に使います'],
  ['M2 12H7C11 12 11 5 15 5H22', '低い側をまとめて上げ下げします'],
  ['M2 12C9 12 9 3 12 3C15 3 15 12 22 12', '狙った高さのまわりを上げ下げします'],
  ['M2 12H9C13 12 13 5 17 5H22', '高い側をまとめて上げ下げします'],
  ['M2 4H14C18 4 19 14 22 14', '高い音を消します。奥へ引っ込めるときにも使います'],
];
const PLACE_TIPS = ['左右の音に同じように効かせます', '歌やベースのように、真ん中から聴こえる音にだけ効かせます', '左右に広がった音にだけ効かせます。真ん中の音は変わりません'];

const TEXT = '#e6e5e1', DISPLAY = '#151618', GRID = '#2a2c30', RIM = '#4b4e53', AXIS_TEXT = '#7f8286', DIM = '#9b9da1';
const COLOURS = [TEXT, '#e59ab0', '#7dbbe0'];
const FFT = 4096, COLUMNS = 280, MAX_GAIN = 18;
const clamp = (x, lo, hi) => Math.min(hi, Math.max(lo, x));

// In place, both sides at once as one complex signal
const TURN = Array.from({ length: FFT / 2 }, (_, i) => [Math.cos((2 * Math.PI * i) / FFT), -Math.sin((2 * Math.PI * i) / FFT)]);
function fft(re, im) {
  for (let i = 1, j = 0; i < FFT; i++) {
    let bit = FFT >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; }
  }
  for (let size = 2; size <= FFT; size *= 2) {
    const half = size / 2, stride = FFT / size;
    for (let from = 0; from < FFT; from += size) for (let k = 0; k < half; k++) {
      const [c, s] = TURN[k * stride], a = from + k, b = a + half;
      const x = re[b] * c - im[b] * s, y = re[b] * s + im[b] * c;
      re[b] = re[a] - x; im[b] = im[a] - y;
      re[a] += x; im[a] += y;
    }
  }
}

// The latest sound and its spectrum, as in EqView::updateSpectrum
const WINDOW = Float64Array.from({ length: FFT }, (_, i) => 0.5 - 0.5 * Math.cos((2 * Math.PI * i) / FFT));
const work = [new Float64Array(FFT), new Float64Array(FFT)];
function makeSpectrum() {
  const ring = [new Float32Array(FFT), new Float32Array(FFT)], columns = new Float32Array(COLUMNS).fill(-160);
  let pos = 0;
  return {
    columns,
    update(samples, rate) { // interleaved
      for (let i = 0; i < samples.length; i += 2) { ring[0][pos] = samples[i]; ring[1][pos] = samples[i + 1]; pos = (pos + 1) % FFT; }
      const [re, im] = work;
      for (let i = 0; i < FFT; i++) { const k = (pos + i) % FFT; re[i] = ring[0][k] * WINDOW[i]; im[i] = ring[1][k] * WINDOW[i]; }
      fft(re, im);
      // Both sides added as powers: a sum of the samples would lose what is only on the sides
      const db = (k) => { const m = (FFT - k) % FFT; return 10 * Math.log10(((re[k] ** 2 + im[k] ** 2 + re[m] ** 2 + im[m] ** 2) * 0.25 * 16) / FFT ** 2 + 1e-16); };
      const bin = rate / FFT;
      for (let c = 0; c < COLUMNS; c++) {
        const lo = (20 * 1000 ** (c / COLUMNS)) / bin, hi = (20 * 1000 ** ((c + 1) / COLUMNS)) / bin;
        let v = -160;
        if (hi < FFT / 2 - 1) {
          if (hi - lo < 1) { const at = (lo + hi) / 2, k = Math.floor(at), x = db(k); v = x + (db(k + 1) - x) * (at - k); }
          else for (let k = Math.ceil(lo); k <= hi; k++) v = Math.max(v, db(k));
          v += 3 * Math.log2((lo * bin) / 1000); // music falls by about 3 dB an octave: tilted level
        }
        columns[c] = Math.max(v, columns[c] - 1.5, -160);
      }
    },
  };
}

export function mount(api) {
  const { el, manifest, params, values, indexOf, setValue, makeKnob, format, fromNorm, toNorm } = api;
  const id = (name, i) => name + (i + 1);
  const v = (key) => values[indexOf[key]], param = (key) => params[indexOf[key]];
  const set = (key, x) => { const p = param(key); setValue(indexOf[key], clamp(x, p.min, p.max)); };
  const text = (key) => format(param(key), v(key));
  const get = (i) => {
    const type = v(id('type', i));
    return { on: v(id('on', i)) > 0.5, type, hz: v(id('freq', i)), gain: v(id('gain', i)), order: ORDERS[v(id('slope', i))], place: v(id('place', i)), cut: isCut(type), follows: v(id('dynamic', i)) > 0.5 && !isCut(type) };
  };
  const PER_POINT = ['on', 'type', 'freq', 'gain', 'q', 'slope', 'place', 'dynamic', 'threshold', 'release'];
  let selected = 0;
  let gains = new Float32Array(POINTS), levels = new Float32Array(POINTS).fill(-160);

  el.classList.add('eq');
  el.innerHTML = `<div class="ix-head"><span class="ix-name">${manifest.name}</span>
      <div class="eq-presets"><button type="button" class="eq-preset" aria-haspopup="true" aria-expanded="false" title="${PRESET_TIP}"></button>
        <div class="eq-sheet" hidden><div class="cd-presets" role="radiogroup" aria-label="プリセット"></div>
          <div class="cd-preset-buttons">${PRESET_BUTTONS.map(([n, t]) => `<button type="button" aria-disabled="true" title="${t}">${n}</button>`).join('')}</div></div></div>
      <span class="ix-brand">infræqnc</span></div>
    <div class="eq-body">
      <div class="eq-view" role="application" tabindex="0" aria-label="効き方の図"><canvas></canvas>
        <p class="eq-none">Double-click to add a point</p>
        <button type="button" class="eq-hear" aria-label="この点が受け持つ音だけを聴く" title="${HEAR_TIP}"><svg viewBox="0 0 16 16" aria-hidden="true"><path d="M2.5 10V8a5.5 5.5 0 0 1 11 0v2"/><rect x="2.5" y="9.5" width="2.5" height="4" rx=".8"/><rect x="11" y="9.5" width="2.5" height="4" rx=".8"/></svg></button></div>
      <div class="eq-zones">
        <div class="eq-point">
          <div class="eq-tabs" role="tablist" aria-label="点" title="${TAB_TIP}"></div>
          <div class="eq-types" role="radiogroup" aria-label="Type"></div>
          <div class="eq-knobs"></div>
          <div class="eq-places" role="radiogroup" aria-label="Place"></div>
        </div>
        <div class="eq-dynamic">
          <button type="button" class="lamp" title="${DYNAMIC_TIP}">Dynamic</button>
          <div class="eq-threshold" title="${THRESHOLD_TIP}"><div class="eq-threshold-head"><span>Threshold</span><button type="button" class="eq-threshold-value"></button></div>
            <div class="eq-bar" role="slider" tabindex="0" aria-label="Threshold" aria-valuemin="-60" aria-valuemax="0"><canvas></canvas></div></div>
          <div class="eq-release"></div>
        </div>
        <div class="eq-output"></div>
      </div>
    </div>`;
  const $ = (q) => el.querySelector(q);

  // ---------- the curves, from the plugin's own code ----------
  let curves = null, sent = [];
  const known = new Map();
  fetch(new URL(manifest.wasm, new URL(document.querySelector('[data-demo]').dataset.demo, location.href))).then((r) => r.arrayBuffer()).then((bytes) => WebAssembly.compile(bytes)).then((module) => {
    const imports = {};
    for (const imp of WebAssembly.Module.imports(module)) (imports[imp.module] ??= {})[imp.name] = () => 0;
    curves = new WebAssembly.Instance(module, imports).exports;
    curves._initialize?.();
    dirty = true;
  }).catch((err) => console.error(err));
  function curveOf(i, gain) {
    const from = i * PER_POINT.length, now = values.slice(from, from + PER_POINT.length), key = `${i}:${now.slice(1, 6)}:${gain.toFixed(3)}`;
    if (known.has(key)) return known.get(key);
    now.forEach((x, k) => { if (sent[from + k] !== x) { sent[from + k] = x; curves.plug_set(from + k, x); } });
    const at = curves.plug_curve(i, gain), curve = new Float32Array(curves.memory.buffer, at, curves.plug_curve_size()).slice();
    if (known.size > 64) known.clear();
    known.set(key, curve);
    return curve;
  }

  // ---------- knobs, one set for each point; the chosen point's are shown ----------
  const row = $('.eq-knobs'), knobs = Array.from({ length: POINTS }, (_, i) => Object.fromEntries(['freq', 'gain', 'q', 'slope', 'release'].map((name) => {
    const k = makeKnob(id(name, i));
    k.dataset.knob = name;
    if (name === 'freq' || name === 'gain') k.classList.add('big');
    (name === 'release' ? $('.eq-release') : row).append(k);
    return [name, k];
  })));
  const output = makeKnob('output');
  output.classList.add('big');
  $('.eq-output').append(output);

  const button = (parent, html, press, role) => {
    const b = document.createElement('button');
    b.type = 'button';
    if (role) b.setAttribute('role', role);
    b.innerHTML = html;
    b.addEventListener('click', press);
    parent.append(b);
    return b;
  };
  const tabs = Array.from({ length: POINTS }, (_, i) => {
    // The second click on the same number; two numbers clicked quickly are only chosen
    const b = button($('.eq-tabs'), String(i + 1), (e) => { if (e.detail > 0 && e.detail % 2 === 0) turn(i); else select(i); }, 'tab');
    b.addEventListener('keydown', (e) => { if (e.key === 'Enter' && selected === i) { e.preventDefault(); turn(i); } });
    return b;
  });
  const types = TYPES.map(([d, tip], t) => {
    const b = button($('.eq-types'), `<svg viewBox="0 0 24 17" aria-hidden="true"><path d="${d}"/></svg>`, () => { set(id('type', selected), t); sync(); }, 'radio');
    b.title = tip;
    b.setAttribute('aria-label', param('type1').options[t]);
    return b;
  });
  const places = PLACE_TIPS.map((tip, t) => {
    const b = button($('.eq-places'), param('place1').options[t], () => { set(id('place', selected), t); sync(); }, 'radio');
    b.title = tip;
    return b;
  });
  const dynamic = $('.eq-dynamic .lamp');
  dynamic.addEventListener('click', () => { set(id('dynamic', selected), v(id('dynamic', selected)) > 0.5 ? 0 : 1); sync(); });

  // ---------- presets ----------
  const presetButton = $('.eq-preset'), sheet = $('.eq-sheet');
  const openSheet = (open) => { sheet.hidden = !open; presetButton.setAttribute('aria-expanded', String(open)); };
  let preset = FIRST_PRESET;
  function load(k) {
    preset = k;
    params.forEach((p, i) => { if (!p.momentary) setValue(i, PRESETS[k].values[p.id] ?? p.default); });
    selected = 0;
    sync();
  }
  const presetItems = PRESETS.map((p, k) => button($('.cd-presets'), p.name, () => { load(k); openSheet(false); }, 'radio'));
  presetButton.addEventListener('click', () => openSheet(sheet.hidden));
  document.addEventListener('pointerdown', (e) => { if (!e.target.closest('.eq-presets')) openSheet(false); });
  $('.eq-presets').addEventListener('keydown', (e) => { if (e.key === 'Escape') { openSheet(false); presetButton.focus(); } });

  function select(i) { selected = i; sync(); }
  function turn(i) { set(id('on', i), get(i).on ? 0 : 1); select(i); }

  // Everything that shows a value, after any change
  const rest = (list, works) => { for (const e of list) { e.classList.toggle('is-resting', !works); e.inert = !works; } };
  function sync() {
    const p = get(selected), mine = knobs[selected];
    knobs.forEach((set, i) => { for (const k of Object.values(set)) k.hidden = i !== selected; });
    mine.q.hidden = p.cut;
    mine.slope.hidden = !p.cut;
    for (const k of [...Object.values(mine), output]) k.render();
    rest([mine.freq, mine.q, mine.slope, $('.eq-types'), $('.eq-places')], p.on);
    rest([mine.gain, dynamic], p.on && !p.cut);
    rest([mine.release, $('.eq-threshold')], p.on && p.follows);
    tabs.forEach((b, i) => { b.setAttribute('aria-selected', String(i === selected)); b.classList.toggle('is-off', !get(i).on); b.setAttribute('aria-label', `${i + 1} ${get(i).on ? 'ON' : 'OFF'}`); });
    types.forEach((b, t) => b.setAttribute('aria-checked', String(t === p.type)));
    places.forEach((b, t) => b.setAttribute('aria-checked', String(t === p.place)));
    dynamic.setAttribute('aria-pressed', String(v(id('dynamic', selected)) > 0.5));
    presetButton.textContent = PRESETS[preset].name;
    presetItems.forEach((b, k) => b.setAttribute('aria-checked', String(k === preset)));
    $('.eq-threshold-value').textContent = text(id('threshold', selected));
    bar.setAttribute('aria-valuenow', String(v(id('threshold', selected))));
    $('.eq-none').hidden = tabs.some((_, i) => get(i).on);
    placeHear();
    dirty = true;
  }

  // ---------- the picture's geometry: the editor's 868 x 392, wider or narrower with the page ----------
  const box = $('.eq-view'), canvas = box.querySelector('canvas'), g = canvas.getContext('2d'), hear = $('.eq-hear');
  const H = 392, X0 = 40, Y0 = 12, Y1 = 366, CY = (Y0 + Y1) / 2, PER_DB = (Y1 - Y0) / 2 / 21, BAR = 40;
  let W = 868, zoom = 1, X1 = 854, dirty = true;
  const X = (hz) => X0 + ((X1 - X0) * Math.log(hz / 20)) / Math.log(1000), HZ = (x) => clamp(20 * 1000 ** ((x - X0) / (X1 - X0)), 20, 20000);
  const Y = (db) => CY - db * PER_DB, DB = (y) => { const d = clamp((CY - y) / PER_DB, -MAX_GAIN, MAX_GAIN); return Math.abs(d) < 0.15 ? 0 : Math.round(d * 10) / 10; };
  const pointAt = (i) => { const p = get(i); return [X(p.hz), Y(p.cut ? 0 : p.gain)]; };
  const valueBox = (i) => { const [x, y] = pointAt(i); return [clamp(x - 71, X0 + 4, X1 - 146), y > Y0 + 40 ? y - 33 : y + 16, 142, 17]; };
  new ResizeObserver(() => {
    const width = box.clientWidth;
    if (!width) return;
    zoom = clamp(width / 868, 0.8, 1.15);
    W = width / zoom;
    X1 = W - 14;
    box.style.height = `${Math.round(H * zoom)}px`;
    placeHear();
    dirty = true;
  }).observe(box);

  // A cut's bar lies along the line the curve falls towards, which goes through the point
  const hasBar = () => { const p = get(selected); return p.on && p.cut; };
  const barAngle = (order) => Math.atan2(6 * order * PER_DB, X(2000) - X(1000));
  const barReach = () => { const p = get(selected), a = barAngle(p.order); return [(p.type === LOW_CUT ? -BAR : BAR) * Math.cos(a), BAR * Math.sin(a)]; };
  const barEnd = () => { const [x, y] = pointAt(selected), [dx, dy] = barReach(); return [clamp(x + dx, 8, W - 8), y + dy]; };

  function placeHear() {
    if (hold) return; // the button stays under the pointer while it is held
    const p = get(selected), [x, y] = pointAt(selected);
    hear.hidden = !p.on;
    const edge = x > X1 - 50, left = edge || p.type === HIGH_CUT; // clear of the bar
    const top = edge && p.type === LOW_CUT ? valueBox(selected)[1] - 27 : y - 12;
    hear.style.left = `${Math.max(1, x + (left ? -42 : 16)) * zoom}px`;
    hear.style.top = `${clamp(top, 4, H - 30) * zoom}px`;
  }

  // ---------- moving things in the picture ----------
  let hover = -1, overBar = false, grab = null, tap = null;
  const local = (e) => { const r = canvas.getBoundingClientRect(); return [(e.clientX - r.left) / zoom, (e.clientY - r.top) / zoom]; };
  const onBar = ([x, y]) => { if (!hasBar()) return false; const [bx, by] = barEnd(); return Math.hypot(bx - x, by - y) < 10; };
  function hit([x, y]) {
    let best = -1, reach = 15;
    for (const i of [selected, 0, 1, 2, 3, 4, 5, 6, 7]) { // the chosen one lies on top
      if (!get(i).on) continue;
      const [px, py] = pointAt(i), d = Math.hypot(px - x, py - y);
      if (d < reach) { reach = d; best = i; }
    }
    return best;
  }
  function freeSlot() { // a number that was never touched first, then one that is off
    let off = -1;
    for (let i = 0; i < POINTS; i++) {
      if (get(i).on) continue;
      if (PER_POINT.every((name) => Math.abs(v(id(name, i)) - param(id(name, i)).default) < 1e-4)) return i;
      if (off < 0) off = i;
    }
    return off;
  }
  function addAt([x, y]) {
    const i = freeSlot(), hz = HZ(x);
    if (i < 0) return;
    const type = hz < 40 ? LOW_CUT : hz < 110 ? LOW_SHELF : hz > 16000 ? HIGH_CUT : hz > 9000 ? HIGH_SHELF : BELL;
    for (const name of PER_POINT) if (name !== 'on') set(id(name, i), param(id(name, i)).default);
    set(id('type', i), type);
    set(id('freq', i), hz);
    if (!isCut(type)) set(id('gain', i), DB(y));
    if (type !== BELL) set(id('q', i), 0.7071);
    set(id('on', i), 1);
    select(i);
  }
  function look(at) {
    const bar = at ? onBar(at) : false, i = at && !bar ? hit(at) : -1;
    if (bar === overBar && i === hover) return;
    overBar = bar;
    hover = i;
    box.style.cursor = bar || i >= 0 ? 'grab' : 'default';
    box.title = bar ? param('slope1').tip : '';
    dirty = true;
  }

  box.addEventListener('contextmenu', (e) => {
    const at = local(e), i = hit(at);
    if (e.target === hear || hear.contains(e.target)) { e.preventDefault(); return; }
    if (onBar(at)) api.valueEntry(e, indexOf[id('slope', selected)], sync);
    else if (i >= 0) { select(i); api.valueEntry(e, indexOf[id('freq', i)], sync); }
  });
  canvas.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    const at = local(e);
    canvas.setPointerCapture(e.pointerId);
    box.focus({ preventScroll: true });
    if (onBar(at)) { grab = { bar: true, at, reach: barReach() }; tap = null; dirty = true; return; }
    let i = hit(at);
    // The time between two presses is measured here: a finger has no double click where touch-action is none
    const twice = tap && e.timeStamp - tap.time < 400 && Math.hypot(tap.at[0] - at[0], tap.at[1] - at[1]) < 8;
    tap = twice ? null : { time: e.timeStamp, at };
    if (twice) {
      if (i >= 0) { turn(i); return; }
      addAt(at);
      i = hit(at);
    } else if (i >= 0) select(i);
    if (i < 0) return;
    const p = get(i);
    grab = { i, at, hz: p.hz, gain: p.gain, moved: false };
  });
  canvas.addEventListener('pointermove', (e) => {
    const at = local(e);
    if (!grab) { look(at); return; }
    const by = [at[0] - grab.at[0], at[1] - grab.at[1]];
    if (grab.bar) {
      const to = [grab.reach[0] + by[0], grab.reach[1] + by[1]], a = Math.atan2(Math.max(0, to[1]), Math.max(1, grab.reach[0] < 0 ? -to[0] : to[0]));
      const off = ORDERS.map((o) => Math.abs(barAngle(o) - a));
      set(id('slope', selected), off.indexOf(Math.min(...off)));
    } else {
      if (!grab.moved && Math.hypot(...by) < 3) return;
      grab.moved = true;
      tap = null;
      const fine = e.shiftKey ? 0.2 : 1;
      set(id('freq', grab.i), HZ(X(grab.hz) + by[0] * fine));
      if (!get(grab.i).cut) set(id('gain', grab.i), DB(Y(grab.gain) + by[1] * fine));
    }
    sync();
  });
  const release = (at) => { grab = null; look(at); dirty = true; };
  canvas.addEventListener('pointerup', (e) => release(local(e)));
  canvas.addEventListener('pointercancel', () => release(null));
  canvas.addEventListener('pointerleave', () => { if (!grab) look(null); });
  box.addEventListener('wheel', (e) => {
    const over = hit(local(e)), i = over >= 0 ? over : selected, p = get(i);
    if (!p.on || grab) return;
    e.preventDefault();
    const up = e.deltaY < 0 ? 1 : -1;
    selected = i;
    if (p.cut) set(id('slope', i), v(id('slope', i)) + up);
    else set(id('q', i), v(id('q', i)) * 2 ** (up * 0.15));
    sync();
  }, { passive: false });
  box.addEventListener('keydown', (e) => {
    const i = selected, p = get(i), fine = e.shiftKey ? 0.2 : 1;
    if (!p.on || e.target !== box) return;
    if (e.key === 'Delete' || e.key === 'Backspace') turn(i);
    else if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') set(id('freq', i), p.hz * 2 ** (((e.key === 'ArrowLeft' ? -1 : 1) * fine) / 12));
    else if ((e.key === 'ArrowUp' || e.key === 'ArrowDown') && !p.cut) set(id('gain', i), p.gain + (e.key === 'ArrowUp' ? 0.5 : -0.5) * fine);
    else return;
    e.preventDefault();
    sync();
  });

  // Hears the chosen point's part of the sound while it is held; dragging it sideways searches
  let hold = null;
  const letGo = () => { if (!hold) return; hold = null; hear.classList.remove('is-held'); set('listen', -1); sync(); };
  const listenNow = () => { hear.classList.add('is-held'); set('listen', selected); dirty = true; };
  hear.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    hear.setPointerCapture(e.pointerId);
    hold = { x: e.clientX, hz: get(selected).hz };
    listenNow();
  });
  hear.addEventListener('pointermove', (e) => {
    if (!hold || hold.x === undefined) return;
    set(id('freq', selected), HZ(X(hold.hz) + ((e.clientX - hold.x) / zoom) * (e.shiftKey ? 0.2 : 1)));
    sync();
  });
  hear.addEventListener('lostpointercapture', letGo);
  hear.addEventListener('keydown', (e) => { if ((e.key === ' ' || e.key === 'Enter') && !hold) { e.preventDefault(); hold = {}; listenNow(); } });
  hear.addEventListener('keyup', letGo);
  hear.addEventListener('blur', letGo);

  // ---------- the threshold ----------
  const bar = $('.eq-bar'), barCanvas = bar.querySelector('canvas'), b = barCanvas.getContext('2d');
  const BW = 212, BH = 40, BX = (db) => 6 + 200 * clamp((db + 60) / 60, 0, 1);
  const thresholdId = () => id('threshold', selected);
  let pulling = false;
  const pull = (e) => { const r = barCanvas.getBoundingClientRect(); set(thresholdId(), Math.round((((((e.clientX - r.left) * BW) / r.width - 6) / 200) * 60 - 60) * 10) / 10); sync(); };
  bar.addEventListener('pointerdown', (e) => { if (e.button !== 0) return; bar.setPointerCapture(e.pointerId); pulling = true; pull(e); });
  bar.addEventListener('pointermove', (e) => { if (pulling) pull(e); });
  bar.addEventListener('lostpointercapture', () => { pulling = false; });
  bar.addEventListener('dblclick', () => { set(thresholdId(), param(thresholdId()).default); sync(); });
  bar.addEventListener('contextmenu', (e) => api.valueEntry(e, indexOf[thresholdId()], sync));
  bar.addEventListener('keydown', (e) => {
    const by = { ArrowUp: 0.5, ArrowRight: 0.5, ArrowDown: -0.5, ArrowLeft: -0.5 }[e.key];
    if (by) { e.preventDefault(); set(thresholdId(), v(thresholdId()) + by); sync(); }
  });
  for (const type of ['click', 'contextmenu']) $('.eq-threshold-value').addEventListener(type, (e) => api.valueEntry(e, indexOf[thresholdId()], sync));

  // ---------- drawing ----------
  const font = (px, bold) => `${bold ? '700 ' : ''}${px}px "Segoe UI", "Yu Gothic UI", system-ui, sans-serif`;
  function fit(c, ctx, width, height) {
    const dpr = devicePixelRatio || 1, w = Math.round(c.clientWidth * dpr), h = Math.round(c.clientHeight * dpr);
    if (!w || !h) return false;
    if (c.width !== w || c.height !== h) { c.width = w; c.height = h; }
    ctx.setTransform(w / width, 0, 0, h / height, 0, 0);
    ctx.clearRect(0, 0, width, height);
    ctx.textBaseline = 'middle';
    return true;
  }
  const label = (ctx, s, x, y, align, colour) => { ctx.fillStyle = colour; ctx.textAlign = align; ctx.fillText(s, x, y); };
  const disc = (x, y, r, fill) => { g.beginPath(); g.arc(x, y, r, 0, 2 * Math.PI); g.fillStyle = fill; g.fill(); };

  const before = makeSpectrum(), after = makeSpectrum();
  let measured = false;
  function traceSpectrum(columns) {
    g.beginPath();
    columns.forEach((db, c) => g.lineTo(X0 + ((X1 - X0) * (c + 0.5)) / COLUMNS, Y1 - clamp((db + 96) / 84, -0.02, 1) * (Y1 - Y0)));
  }
  function traceCurve(curve) {
    g.beginPath();
    curve.forEach((db, c) => g.lineTo(X0 + ((X1 - X0) * c) / (curve.length - 1), Y(clamp(db, -60, 60))));
  }

  function drawPicture() {
    g.font = font(11);
    for (let decade = 10; decade <= 10000; decade *= 10) for (let m = 1; m <= 9; m++) {
      const hz = decade * m, main = m === 1 || m === 2 || m === 5;
      if (hz < 20 || hz > 20000) continue;
      g.fillStyle = main ? GRID : '#1d1e21';
      g.fillRect(Math.round(X(hz)), Y0, 1, Y1 - Y0);
      if (main && hz > 20) label(g, hz < 1000 ? String(hz) : `${hz / 1000}k`, Math.min(X(hz), X1 - 4), Y1 + 14, 'center', AXIS_TEXT);
    }
    for (let db = -18; db <= 18; db += 6) {
      g.fillStyle = db ? GRID : RIM;
      g.fillRect(X0, Math.round(Y(db)), X1 - X0, 1);
      label(g, db > 0 ? `+${db}` : String(db), X0 - 8, Y(db), 'right', AXIS_TEXT);
    }

    g.save();
    g.beginPath(); g.rect(X0, Y0, X1 - X0, Y1 - Y0); g.clip();
    g.lineJoin = 'round';
    if (measured) { // the sound as it comes in, filled, and as it goes out, a thin line
      traceSpectrum(before.columns);
      g.lineTo(X1, Y1 + 10); g.lineTo(X0, Y1 + 10);
      g.fillStyle = 'rgba(255, 255, 255, 0.09)'; g.fill();
      traceSpectrum(after.columns);
      g.strokeStyle = 'rgba(217, 165, 102, 0.6)'; g.lineWidth = 1; g.stroke();
    }

    // One curve for the centre and one for the sides, as they are now, and where they go when the sound is loud
    let split = false;
    if (curves) {
      const size = curves.plug_curve_size(), empty = () => new Float32Array(size), now = [empty(), empty()], full = [empty(), empty()], follows = [false, false];
      let chosen = null;
      for (let i = 0; i < POINTS; i++) {
        const p = get(i);
        if (!p.on) continue;
        split ||= p.place !== ALL;
        const goal = curveOf(i, p.cut ? 0 : p.gain), is = p.follows ? curveOf(i, gains[i]) : goal;
        for (const k of [0, 1]) {
          if (p.place === (k === 0 ? SIDES : CENTRE)) continue;
          for (let c = 0; c < size; c++) { now[k][c] += is[c]; full[k][c] += goal[c]; }
          follows[k] ||= p.follows;
        }
        if (i === selected) chosen = { goal, colour: COLOURS[p.place] };
      }
      if (chosen) {
        traceCurve(chosen.goal);
        g.lineTo(X1, Y(0)); g.lineTo(X0, Y(0));
        g.globalAlpha = 0.12; g.fillStyle = chosen.colour; g.fill(); g.globalAlpha = 1;
      }
      for (const k of [1, 0]) { // the sides first, the centre over them
        if (k === 1 && !split) continue;
        g.strokeStyle = split ? COLOURS[k === 0 ? CENTRE : SIDES] : TEXT;
        if (follows[k]) {
          traceCurve(full[k]);
          g.setLineDash([1.5, 4]); g.lineCap = 'round'; g.lineWidth = 1.5; g.globalAlpha = 0.7;
          g.stroke();
          g.setLineDash([]); g.lineCap = 'butt'; g.globalAlpha = 1;
        }
        traceCurve(now[k]);
        g.lineWidth = 2.2; g.stroke();
      }
      if (split) { // where both are the same, one white line
        g.beginPath();
        let open = false;
        for (let c = 0; c < size; c++) {
          const same = Math.abs(now[0][c] - now[1][c]) < 0.12, x = X0 + ((X1 - X0) * c) / (size - 1), y = Y(clamp(now[0][c], -60, 60));
          if (same) { if (open) g.lineTo(x, y); else g.moveTo(x, y); }
          open = same;
        }
        g.strokeStyle = TEXT; g.lineWidth = 2.4; g.stroke();
      }
    }
    g.restore();
    if (split) {
      g.font = font(12.5, true);
      label(g, 'Center', X0 + 10, Y0 + 14, 'left', COLOURS[CENTRE]);
      label(g, 'Sides', X0 + 66, Y0 + 14, 'left', COLOURS[SIDES]);
    }
    for (let i = 0; i < POINTS; i++) if (i !== selected) drawPoint(i);
    drawPoint(selected);
  }

  function drawPoint(i) {
    const p = get(i), me = i === selected, [x, y] = pointAt(i), colour = COLOURS[p.place];
    if (!p.on) return;
    if (me && p.cut) {
      const [ex, ey] = barEnd(), lit = overBar || grab?.bar;
      g.globalAlpha = lit ? 1 : 0.75;
      g.strokeStyle = colour; g.lineWidth = 2;
      g.beginPath(); g.moveTo(x, y); g.lineTo(ex, ey); g.stroke();
      disc(ex, ey, 5, colour);
      g.globalAlpha = 1;
      disc(ex, ey, 2.25, DISPLAY);
    }
    disc(x, y, i === hover ? 11.5 : 10, me ? colour : DISPLAY);
    g.strokeStyle = colour; g.lineWidth = 2; g.stroke();
    g.font = font(12, true);
    label(g, String(i + 1), x, y + 0.5, 'center', me ? DISPLAY : colour);
    if (!me) return;
    const [bx, by, bw, bh] = valueBox(i);
    g.fillStyle = 'rgba(21, 22, 24, 0.75)'; g.fillRect(bx, by, bw, bh);
    g.font = font(12.5);
    label(g, `${text(id('freq', i))}   ${text(id(p.cut ? 'slope' : 'gain', i))}`, bx + bw / 2, by + bh / 2, 'center', TEXT);
  }

  function drawBar() {
    const p = get(selected), at = BX(v(thresholdId())), level = BX(p.on && p.follows ? levels[selected] : -60);
    b.fillStyle = DISPLAY; b.fillRect(6, 4, 200, 14);
    b.fillStyle = '#8b8d91'; b.fillRect(6, 4, Math.min(level, at) - 6, 14);
    if (level > at) { b.fillStyle = '#f0a43a'; b.fillRect(at, 4, level - at, 14); }
    b.fillStyle = TEXT; b.fillRect(at - 3, 0, 6, 22);
    b.font = font(11);
    for (let db = -60; db <= 0; db += 20) label(b, String(db), clamp(BX(db), 14, BW - 6), 32, 'center', AXIS_TEXT);
  }

  let shown = '', ratio = 0;
  (function frame() {
    const now = values.join(); // the knobs change values on their own
    if (now !== shown) { shown = now; sync(); }
    if (ratio !== devicePixelRatio) { ratio = devicePixelRatio; dirty = true; }
    if (dirty && fit(canvas, g, W, H)) {
      dirty = false;
      drawPicture();
      if (fit(barCanvas, b, BW, BH)) drawBar();
    }
    requestAnimationFrame(frame);
  })();
  load(FIRST_PRESET);

  return (d) => {
    gains = d.values.slice(0, POINTS);
    levels = d.values.slice(POINTS, 2 * POINTS);
    before.update(d.input, d.sampleRate);
    after.update(d.output, d.sampleRate);
    const heard = before.columns.some((db) => db > -98) || after.columns.some((db) => db > -98);
    if (heard || measured) dirty = true; // nothing sounds and nothing moves: no work
    measured = heard;
  };
}
