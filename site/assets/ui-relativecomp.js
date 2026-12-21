// RelativeComp's window for the demo: the same layout and behaviour as the VST3 editor
// (plugins/RelativeComp/Source/PluginEditor.cpp), drawn at the plugin's own size (1080 x 724) and
// scaled to the page. Mounted by demo.js through manifest.json "ui".

const W = 1080, H = 724;
const SETS = ['full_', 'low_', 'mid_', 'high_'];
const SET_NAMES = ['Full', 'Low', 'Mid', 'High'];
const COMP = 0, DUCK = 1, RIDE = 2;
const HPF_OFF = 20.5, LPF_OFF = 19500;
const FILTER_ORDERS = [1, 2, 3, 4, 6, 8];
const orderFor = (idx) => { idx = Math.min(6, Math.max(0, Math.round(idx))); return idx === 0 ? 0 : FILTER_ORDERS[idx - 1]; };

const KNOBS = [
  { id: 'ratio', name: 'Ratio', tip: 'Threshold を超えた分をどれだけ縮めるかです。4 : 1 なら超えた 4 dB を 1 dB にします' },
  { id: 'duckRatio', name: 'Duck Ratio', tip: 'Sidechain との差が Duck Thr を超えた分に対して、どれだけの割合で下げるかです' },
  { id: 'knee', name: 'Knee', tip: '効き始めをなめらかにする幅です。0 dB でかっちり効きます' },
  { id: 'amount', name: 'Amount', tip: 'Target とのずれをどれだけ埋めるかです。100 % で合わせきります' },
  { id: 'attack', name: 'Attack', tip: '音量の変化に反応する速さです。短いほど立ち上がりに素早く反応します' },
  { id: 'release', name: 'Release', tip: '元に戻るまでの速さです' },
];
// The band's static curve, as rc::staticGainDb (plugins/RelativeComp/Source/RelativeCompDSP.h):
// b holds one set's values by their parameter names without the prefix; x is what the mode measures
// (Comp the band's own level, Duck key - self, Ride self - key). Checked against the WebAssembly build
// by wasm/equiv/gain-curve.mjs.
function kneeCurve(x, t, ratio, knee) {
  const slope = 1 / Math.max(1, ratio) - 1, over = x - t;
  if (knee > 0 && 2 * Math.abs(over) <= knee) return (slope * (over + knee * 0.5) * (over + knee * 0.5)) / (2 * knee);
  return over > 0 ? slope * over : 0;
}
export function staticGainDb(b, x) {
  if (b.mode === COMP) return Math.max(-b.maxCut, kneeCurve(x, b.thresh, b.ratio, b.knee));
  if (b.mode === DUCK) return Math.max(-b.maxCut, kneeCurve(x, b.duckThresh, b.duckRatio, b.knee));
  return Math.min(b.maxBoost, Math.max(-b.maxCut, b.amount * (b.target - x)));
}

const knobIdsFor = (mode) => mode === DUCK ? ['duckRatio', 'knee', 'attack', 'release']
  : mode === RIDE ? ['amount', 'attack', 'release'] : ['ratio', 'knee', 'attack', 'release'];
// The same wording as the VST3 (plugins/RelativeComp/Source/PluginEditor.cpp)
const TIP = {
  thresh: '自分のトラックの音量がこれを超えると押さえ始めます',
  floor: '指定した音量よりも大きい音を変化させます',
  duckThr: 'Sidechain が自分のトラックよりこの値以上大きくなると下げ始めます',
  target: '保ちたい「自分のトラック − Sidechain」の音量差です',
  gain: 'この帯域の音量を足し引きします',
  maxCut: '下げる量の上限です',
  maxBoost: 'Ride で持ち上げる量の上限です',
  on: 'この帯域の処理をオンにします',
  mode: ['自分のトラックの音量だけで押さえます', 'Sidechain が大きいときに下げます', 'Sidechain との音量差を保ちます'],
  bandMode: ['全体をまとめて処理します', 'Low・Mid・High に分けて、帯域ごとに処理します'],
  level: '白い棒は自分のトラック、桃色の棒は Sidechain の音量です',
  diff: '自分のトラックと Sidechain の音量差です',
  curve: ['入る音量と出る音量の関係です。白い点は今の音の位置です',
    'Sidechain と自分の差に対して、下げる量の形です。白い点は今の位置です',
    '自分と Sidechain の差に対して、上げ下げする量の形です。白い点は今の位置です'],
  output: '出力の音量です',
  divider: '帯域の分け目です',
  hpf: 'ハイパスフィルターの周波数です',
  lpf: 'ローパスフィルターの周波数です',
  slope: 'フィルターの効き具合です',
  spectrum: '灰色は入る音、白い線は出る音、桃色の線は Sidechain です。太い線は音量の変化です',
  link: 'Mid と High の設定を Low と共通にします。On とモードはバンドごとに選べます',
  lookahead: '5 ms 先読みして、立ち上がりも逃さず抑えます。音が 5 ms 遅れますが、DAW が補正します',
  weighting: 'Full の Ride で、耳の感じ方に近い重みで音量を測ります',
  limit: '出力のピークが Ceiling を超えないように抑えます。音が 1 ms 遅れますが、DAW が補正します',
  ceiling: '出力の天井です',
  strip: '白い棒は出力のピーク、色の棒はリミッターが下げた量です',
};

export function mount(api) {
  const { el, params, values, indexOf, setValue, format, toNorm, fromNorm } = api;
  const css = getComputedStyle(document.documentElement);
  const col = (n) => css.getPropertyValue(n).trim();
  const C = {
    face: col('--ix-face'), panel: '#35373b', well: col('--ix-display'), edge: col('--ix-face-line'),
    text: col('--ix-text'), dim: col('--ix-dim'), key: '#e57a96', shared: '#cfcfcf',
    band: ['#d6c7a1', '#e0954f', '#9cc46a', '#69a7de'],
  };
  const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
  const rgba = (hex, a) => { const n = parseInt(hex.slice(1), 16); return `rgba(${n >> 16},${(n >> 8) & 255},${n & 255},${a})`; };
  const P = (id) => indexOf[id];
  const val = (id) => values[P(id)];
  const set = (id, v) => { const p = params[P(id)]; setValue(P(id), p.type === 'choice' || p.type === 'int' ? Math.round(clamp(v, p.min, p.max)) : p.type === 'bool' ? (v ? 1 : 0) : clamp(v, p.min, p.max)); update(); };
  const reset = (id) => set(id, params[P(id)].default);
  const text = (id) => { const p = params[P(id)]; return p.type === 'choice' ? String(p.options[Math.round(values[P(id)])]) : format(p, values[P(id)]); };
  const signedDb = (v) => `${v > 0.05 ? '+' : ''}${(Math.abs(v) < 0.05 ? 0 : v).toFixed(1)} dB`;

  // ---------- window, scaled to the page ----------
  el.classList.add('rc');
  el.innerHTML = '<div class="rc-scale"><div class="rc-win"></div></div>';
  const win = el.querySelector('.rc-win'), scaleBox = el.querySelector('.rc-scale');
  Object.assign(win.style, { width: `${W}px`, height: `${H}px` }); // set through the CSSOM: the CSP blocks style attributes
  const place = (node, x, y, w, h) => { Object.assign(node.style, { left: `${x}px`, top: `${y}px`, width: `${w}px`, height: `${h}px` }); return node; };
  const make = (cls, parent = win, tag = 'div') => { const n = document.createElement(tag); n.className = cls; parent.append(n); return n; };
  new ResizeObserver(() => {
    const z = Math.min(1, el.clientWidth / W);
    win.style.zoom = String(z);
    scaleBox.style.height = `${H * z}px`;
  }).observe(el);
  // Pointer position in the element's own (unscaled) pixels
  const local = (e, node) => {
    const r = node.getBoundingClientRect();
    return { x: (e.clientX - r.left) * (node.offsetWidth / r.width), y: (e.clientY - r.top) * (node.offsetHeight / r.height) };
  };
  function canvasIn(node) {
    const c = make('rc-canvas', node, 'canvas'), g = c.getContext('2d');
    return () => {
      const dpr = (devicePixelRatio || 1), w = node.offsetWidth, h = node.offsetHeight;
      if (c.width !== Math.round(w * dpr) || c.height !== Math.round(h * dpr)) { c.width = Math.round(w * dpr); c.height = Math.round(h * dpr); }
      g.setTransform(dpr, 0, 0, dpr, 0, 0);
      g.clearRect(0, 0, w, h);
      return { g, w, h };
    };
  }
  function drag(node, { down, move, up, dbl, typed }) {
    let on = false;
    node.addEventListener('pointerdown', (e) => { if (e.button !== 0) return; node.setPointerCapture(e.pointerId); on = true; down?.(local(e, node), e); });
    if (typed) node.addEventListener('contextmenu', (e) => {
      const id = typed(local(e, node));
      if (id) api.valueEntry(e, P(id), update); else e.preventDefault();
    });
    node.addEventListener('pointermove', (e) => { if (on) move?.(local(e, node), e); });
    node.addEventListener('pointerup', (e) => { if (on) { on = false; up?.(local(e, node), e); } });
    if (dbl) node.addEventListener('dblclick', (e) => dbl(local(e, node), e));
  }

  // ---------- small parts ----------
  function lampButton(parent, label, id, tip) {
    const b = make('lamp', parent, 'button');
    b.type = 'button'; b.textContent = label; if (tip) b.title = tip;
    b.addEventListener('contextmenu', (e) => api.valueEntry(e, P(id), update));
    b.addEventListener('click', () => { if (!b.disabled) set(id, val(id) > 0.5 ? 0 : 1); });
    return { el: b, sync() { b.setAttribute('aria-pressed', String(val(id) > 0.5)); } };
  }

  // tips: one per button
  function segmented(parent, id, labels, accent, tips) {
    const s = make('rc-seg', parent);
    s.addEventListener('contextmenu', (e) => api.valueEntry(e, P(bound), update));
    const btns = labels.map((t, k) => {
      const b = make('', s, 'button'); b.type = 'button'; b.textContent = t;
      if (tips && tips[k]) b.title = tips[k];
      b.addEventListener('click', () => { if (!s.classList.contains('is-disabled')) set(id, k); });
      return b;
    });
    s.style.setProperty('--seg', accent);
    let bound = id;
    return {
      el: s,
      bind(newId) { bound = newId; },
      sync() { const i = Math.round(val(bound)); btns.forEach((b, k) => b.setAttribute('aria-pressed', String(k === i))); },
      setEnabled(on) { s.classList.toggle('is-disabled', !on); },
    };
  }

  // Name on top, value below; drag sideways (Shift = fine), click to type
  function numberField(parent, accent) {
    const f = make('rc-field', parent);
    f.style.setProperty('--accent', accent);
    f.innerHTML = '<span class="rc-field-name"></span><span class="rc-field-value"></span><input type="text" inputmode="decimal" hidden>';
    const nameEl = f.querySelector('.rc-field-name'), valueEl = f.querySelector('.rc-field-value'), input = f.querySelector('input');
    let id = null, start = null, moved = false;
    drag(f, {
      typed: () => id,
      down: (pt, e) => { if (!id || e.target === input) return; start = { x: pt.x, n: toNorm(params[P(id)], val(id)) }; moved = false; },
      move: (pt, e) => {
        if (!start) return;
        if (Math.abs(pt.x - start.x) > 2) moved = true;
        if (moved) set(id, fromNorm(params[P(id)], clamp(start.n + (pt.x - start.x) / (e.shiftKey ? 1000 : 250), 0, 1)));
      },
      up: () => { start = null; },
    });
    f.addEventListener('click', (e) => {
      if (!id || moved || e.target === input || e.detail !== 1) return;
      input.hidden = false; input.value = ''; input.placeholder = valueEl.textContent; valueEl.hidden = true; input.focus();
    });
    const commit = (ok) => {
      if (input.hidden) return;
      const v = api.valueFromText(params[P(id)], input.value);
      input.hidden = true; valueEl.hidden = false;
      if (ok && Number.isFinite(v)) set(id, v);
    };
    input.addEventListener('keydown', (e) => { if (e.key === 'Enter') commit(true); else if (e.key === 'Escape') commit(false); });
    input.addEventListener('blur', () => commit(true));
    return {
      el: f,
      bind(newId, name, tip) { id = newId; nameEl.textContent = name; f.title = tip; },
      sync() { if (id) valueEl.textContent = text(id); },
    };
  }

  // Horizontal meter with a draggable marker bound to a parameter
  function markerMeter(parent, lo, hi, centred, tip) {
    const m = make('rc-marker', parent);
    m.title = tip;
    const prep = canvasIn(m);
    let id = null, accent = C.text, shade = 'none', caption = '', va = -150, vb = -150, aOk = false, bOk = false, showB = false;
    const xFor = (db, w) => 1 + ((clamp(db, lo, hi) - lo) / (hi - lo)) * (w - 2);
    const dbFor = (x, w) => lo + ((x - 1) / (w - 2)) * (hi - lo);
    drag(m, {
      typed: () => id,
      down: (pt) => { if (id) set(id, dbFor(pt.x, m.offsetWidth)); },
      move: (pt) => { if (id) set(id, dbFor(pt.x, m.offsetWidth)); },
      dbl: () => { if (id) reset(id); },
    });
    function draw() {
      const { g, w, h } = prep();
      g.fillStyle = C.well; g.fillRect(0, 0, w, h);
      const mx = id ? xFor(val(id), w) : 0;
      if (id && shade === 'below') { g.fillStyle = 'rgba(0,0,0,0.35)'; g.fillRect(1, 0, mx - 1, h); }
      else if (id && shade === 'above') { g.fillStyle = rgba(accent, 0.14); g.fillRect(mx, 0, w - 1 - mx, h); }
      const iy = 6, ih = h - 12;
      if (centred) {
        const x0 = xFor(0, w);
        g.fillStyle = 'rgba(255,255,255,0.2)'; g.fillRect(Math.round(x0), 2, 1, h - 4);
        if (aOk) { const x = xFor(va, w); g.fillStyle = rgba(C.text, 0.6); g.fillRect(Math.min(x, x0), iy, Math.abs(x - x0), ih); }
      } else {
        const th = showB ? ih / 2 - 1 : ih;
        if (aOk) { g.fillStyle = rgba(C.text, 0.6); g.fillRect(0, iy, xFor(va, w), th); }
        if (showB && bOk) { g.fillStyle = rgba(C.key, 0.85); g.fillRect(0, iy + ih / 2 + 1, xFor(vb, w), ih / 2 - 1); }
      }
      // The caption sits on a dark plate so it stays readable over the bars
      g.font = '10.5px system-ui, sans-serif'; g.textBaseline = 'middle'; g.textAlign = 'center';
      const pw = g.measureText(caption).width + 8, px = centred ? 2 : w - 2 - pw;
      g.fillStyle = rgba(C.well, 0.85); g.beginPath(); g.roundRect(px, h / 2 - 7, pw, 14, 2); g.fill();
      g.fillStyle = rgba(C.dim, 0.9);
      g.fillText(caption, px + pw / 2, h / 2);
      if (id) {
        g.fillStyle = accent; g.fillRect(mx - 1, 0, 2, h);
        g.beginPath(); g.moveTo(mx - 5, 0); g.lineTo(mx + 5, 0); g.lineTo(mx, 6); g.closePath(); g.fill();
      }
    }
    return {
      el: m, draw,
      bind(newId, a, s) { id = newId; accent = a; shade = s; },
      setCaption(c) { caption = c; },
      setValues(a, aValid, b, bValid, withB) { va = a; aOk = aValid; vb = b; bOk = bValid; showB = withB; },
    };
  }

  // Knob: the demo's shared knob, with the band colour on its arc
  function knob(parent, setIdx, k, colour) {
    const node = api.makeKnob(SETS[setIdx] + k.id);
    node.classList.add('rc-knob');
    node.querySelector('.knob-label').textContent = k.name;
    node.title = k.tip;
    node.style.setProperty('--arc', colour);
    parent.append(node);
    return node;
  }
  function placeRow(nodes, x, y, w, h, maxW, maxH) {
    const n = nodes.length;
    if (!n) return;
    const cw = Math.min(maxW, w / n), ch = Math.min(maxH, h);
    const x0 = x + (w - n * cw) / 2, y0 = y + (h - ch) / 2;
    nodes.forEach((node, i) => { node.hidden = false; place(node, x0 + i * cw, y0, cw, ch); });
  }

  // ---------- spectrum ----------
  const NUM = 320, FFT = 4096;
  const pointFreq = (p) => 20 * Math.pow(1000, p / (NUM - 1));
  const MAIN_W = W - 24 - 84 - 8, SPEC_H = 232;        // spectrum and band area width; the right column is 84
  const spec = place(make('rc-spectrum'), 12, 40, MAIN_W, SPEC_H);
  const specPrep = canvasIn(spec);
  const selfDb = new Float32Array(NUM).fill(-150), keyDb = new Float32Array(NUM).fill(-150), outDb = new Float32Array(NUM).fill(-150);
  let keyConnected = false, sampleRate = 48000;
  let grab = { what: 'none' }, grabStart = 0, grabStartY = 0, tagPos = { x: 0, y: 0 };
  const plot = () => ({ x: 1, y: 1, w: spec.offsetWidth - 2, h: spec.offsetHeight - 2 - 17 });
  const xForFreq = (f) => { const r = plot(); return r.x + (r.w * Math.log(f / 20)) / Math.log(1000); };
  const freqForX = (x) => { const r = plot(); return 20 * Math.pow(1000, (x - r.x) / r.w); };
  const gainY = (db) => { const r = plot(); return r.y + r.h / 2 - clamp(db / 24, -1, 1) * r.h * 0.5; };
  const dbAtY = (y) => { const r = plot(); return ((r.y + r.h / 2 - y) / (r.h * 0.5)) * 24; };
  const threeBand = () => val('bandMode') > 0.5;
  const linked = () => threeBand() && val('link') > 0.5;
  const f1 = () => val('xLow');
  const f2 = () => Math.max(val('xHigh'), f1() * 1.25);
  const paramSet = (s) => (linked() && s >= 2 ? 1 : s);
  const showsBoost = (s) => Math.round(val(SETS[s] + 'mode')) === RIDE;
  const regionX = (s) => {
    const r = plot();
    if (!threeBand()) return [r.x, r.x + r.w];
    const xs = [r.x, xForFreq(f1()), xForFreq(f2()), r.x + r.w];
    return [xs[s - 1], xs[s]];
  };
  const filterOrder = (i) => orderFor(val(i === 0 ? 'hpfSlope' : 'lpfSlope'));
  const filterOn = (i) => { const f = val(i === 0 ? 'hpf' : 'lpf'); return filterOrder(i) > 0 && (i === 0 ? f > HPF_OFF : f < LPF_OFF); };
  const setGain = [1, 1, 1, 1];
  function curveDbAt(f, skipFilter = -1) {
    let mag;
    if (!threeBand()) mag = setGain[0];
    else {
      // LR4 crossover with the allpass on the low band, each band weighted by its gain (complex arithmetic)
      const r2 = Math.SQRT2;
      const mul = (a, b) => [a[0] * b[0] - a[1] * b[1], a[0] * b[1] + a[1] * b[0]];
      const div = (a, b) => { const d = b[0] * b[0] + b[1] * b[1]; return [(a[0] * b[0] + a[1] * b[1]) / d, (a[1] * b[0] - a[0] * b[1]) / d]; };
      const add = (...xs) => xs.reduce((s, x) => [s[0] + x[0], s[1] + x[1]], [0, 0]);
      const sc = (a, k) => [a[0] * k, a[1] * k];
      const den = (s) => add(mul(s, s), sc(s, r2), [1, 0]);
      const lp2 = (s) => div([1, 0], den(s));
      const hp2 = (s) => div(mul(s, s), den(s));
      const ap2 = (s) => div(add(mul(s, s), sc(s, -r2), [1, 0]), den(s));
      const s1 = [0, f / f1()], s2 = [0, f / f2()];
      const l1 = lp2(s1), h1 = hp2(s1), l2 = lp2(s2), h2 = hp2(s2);
      const t = add(sc(mul(mul(l1, l1), ap2(s2)), setGain[1]), sc(mul(mul(h1, h1), mul(l2, l2)), setGain[2]), sc(mul(mul(h1, h1), mul(h2, h2)), setGain[3]));
      mag = Math.hypot(t[0], t[1]);
    }
    if (filterOn(0) && skipFilter !== 0) mag /= Math.sqrt(1 + Math.pow(val('hpf') / f, 2 * filterOrder(0)));
    if (filterOn(1) && skipFilter !== 1) mag /= Math.sqrt(1 + Math.pow(f / val('lpf'), 2 * filterOrder(1)));
    return mag > 0.001 ? 20 * Math.log10(mag) : -60;
  }
  const slopeAngle = (dbPerOct) => { const r = plot(); return Math.atan((dbPerOct * (r.h * 0.5 / 24)) / (r.w / Math.log2(1000))); };
  // Kept a dot's radius inside the plot, so the dot at 20 Hz or 20 kHz is not cut off.
  // Height: the filter's own -3 dB point (a Butterworth is -3.01 dB at its cutoff whatever the order),
  // so the dot sits on the curve while on and stays at the same height when turned off.
  const filterDot = (i) => {
    const f = clamp(val(i === 0 ? 'hpf' : 'lpf'), 20, 20000), r = plot();
    return { x: clamp(xForFreq(f), r.x + 7, r.x + r.w - 7), y: gainY(curveDbAt(f, i) - 3.0103) };
  };
  const filterTip = (i) => {
    const a = slopeAngle(6 * filterOrder(i)), d = filterDot(i);
    return { x: d.x + (i === 0 ? -1 : 1) * Math.cos(a) * 40, y: d.y + Math.sin(a) * 40 };
  };
  const dist = (a, b) => Math.hypot(a.x - b.x, a.y - b.y);
  function grabAt(pt) {
    const r = plot();
    const inside = (m) => pt.x >= r.x - m && pt.x <= r.x + r.w + m && pt.y >= r.y - m && pt.y <= r.y + r.h + m;
    if (!inside(6)) return { what: 'none' };
    for (const i of [0, 1]) if (dist(pt, filterTip(i)) < 9) return { what: 'slope', index: i, set: 0 };
    for (const i of [0, 1]) if (dist(pt, filterDot(i)) < 9) return { what: 'filter', index: i, set: 0 };
    if (!inside(0)) return { what: 'none' };
    if (threeBand()) {
      if (Math.abs(pt.x - xForFreq(f1())) < 7) return { what: 'divider', index: 0, set: 0 };
      if (Math.abs(pt.x - xForFreq(f2())) < 7) return { what: 'divider', index: 1, set: 0 };
    }
    const s = !threeBand() ? 0 : pt.x < xForFreq(f1()) ? 1 : pt.x < xForFreq(f2()) ? 2 : 3;
    const ps = paramSet(s);
    if (Math.abs(pt.y - gainY(-val(SETS[ps] + 'maxCut'))) < 6) return { what: 'cut', set: s };
    if (showsBoost(s) && Math.abs(pt.y - gainY(val(SETS[ps] + 'maxBoost'))) < 6) return { what: 'boost', set: s };
    return { what: 'gain', set: s };
  }
  function paramFor(h) {
    const pre = SETS[paramSet(h.set ?? 0)];
    switch (h.what) {
      case 'divider': return h.index === 0 ? 'xLow' : 'xHigh';
      case 'cut': return pre + 'maxCut';
      case 'boost': return pre + 'maxBoost';
      case 'gain': return pre + 'gain';
      case 'filter': return h.index === 0 ? 'hpf' : 'lpf';
      case 'slope': return h.index === 0 ? 'hpfSlope' : 'lpfSlope';
      default: return null;
    }
  }
  spec.addEventListener('pointermove', (e) => {
    if (grab.what !== 'none') return;
    const h = grabAt(local(e, spec));
    spec.title = ({ divider: TIP.divider, filter: h.index === 0 ? TIP.hpf : TIP.lpf, slope: TIP.slope, cut: TIP.maxCut, boost: TIP.maxBoost }[h.what] ?? TIP.spectrum);
    spec.style.cursor = h.what === 'divider' || h.what === 'filter' ? 'ew-resize' : h.what === 'slope' ? 'grab' : h.what === 'none' ? 'default' : 'ns-resize';
  });
  drag(spec, {
    typed: (pt) => paramFor(grabAt(pt)),
    down: (pt) => { grab = grabAt(pt); const id = paramFor(grab); if (id) { grabStart = val(id); grabStartY = pt.y; tagPos = pt; } },
    move: (pt) => {
      const id = paramFor(grab);
      if (!id) return;
      tagPos = pt;
      switch (grab.what) {
        case 'divider': case 'filter': set(id, freqForX(pt.x)); break;
        case 'cut': set(id, -dbAtY(pt.y)); break;
        case 'boost': set(id, dbAtY(pt.y)); break;
        case 'gain': set(id, grabStart + dbAtY(pt.y) - dbAtY(grabStartY)); break;
        case 'slope': {
          // Angle around the dot on the roll-off side, snapped to the nearest slope step
          const d = filterDot(grab.index);
          const dx = Math.max(1, (grab.index === 0 ? -1 : 1) * (pt.x - d.x));
          const a = Math.atan2(Math.max(0, pt.y - d.y), dx);
          let best = 0;
          for (let k = 1; k <= 6; k++) if (Math.abs(slopeAngle(6 * orderFor(k)) - a) < Math.abs(slopeAngle(6 * orderFor(best)) - a)) best = k;
          set(id, best);
          break;
        }
        default: break;
      }
    },
    up: () => { grab = { what: 'none' }; update(); },
    dbl: (pt) => { const id = paramFor(grabAt(pt)); if (id) reset(id); },
  });

  // FFT (radix 2, in place) for the analyser
  const re = new Float64Array(FFT), im = new Float64Array(FFT), hann = new Float64Array(FFT);
  for (let i = 0; i < FFT; i++) hann[i] = 0.5 - 0.5 * Math.cos((2 * Math.PI * i) / FFT);
  function fftMag(samples) {
    for (let i = 0; i < FFT; i++) { re[i] = samples[i] * hann[i]; im[i] = 0; }
    for (let i = 1, j = 0; i < FFT; i++) {
      let bit = FFT >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; }
    }
    for (let len = 2; len <= FFT; len <<= 1) {
      const ang = (-2 * Math.PI) / len, wr = Math.cos(ang), wi = Math.sin(ang);
      for (let i = 0; i < FFT; i += len) {
        let cr = 1, ci = 0;
        for (let k = 0; k < len / 2; k++) {
          const a = i + k, b = a + len / 2;
          const tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
          re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
          [cr, ci] = [cr * wr - ci * wi, cr * wi + ci * wr];
        }
      }
    }
    const mag = new Float32Array(FFT / 2);
    for (let i = 0; i < FFT / 2; i++) mag[i] = Math.hypot(re[i], im[i]);
    return mag;
  }
  function analyse(samples, out) {
    const mag = fftMag(samples), norm = 4 / FFT, binPerHz = FFT / sampleRate, last = FFT / 2 - 1;
    for (let p = 0; p < NUM; p++) {
      const f = pointFreq(p), lo = pointFreq(p - 0.5) * binPerHz, hi = pointFreq(p + 0.5) * binPerHz;
      let m = 0;
      if (hi - lo < 1) {
        const b = clamp(f * binPerHz, 1, last - 1), i0 = Math.floor(b);
        m = mag[i0] + (b - i0) * (mag[i0 + 1] - mag[i0]);
      } else for (let b = Math.max(1, Math.ceil(lo)); b <= Math.min(last, Math.floor(hi)); b++) m = Math.max(m, mag[b]);
      const db = 20 * Math.log10(m * norm + 1e-9) + 3 * Math.log2(f / 1000); // +3 dB/oct tilt around 1 kHz
      out[p] = db > out[p] ? db : Math.max(db, out[p] - 1.2);
    }
  }

  function drawSpectrum() {
    const { g, w, h } = specPrep();
    const r = plot(), three = threeBand();
    g.fillStyle = C.well; g.fillRect(0, 0, w, h);
    const on = [0, 1, 2, 3].map((s) => val(SETS[s] + 'on') > 0.5);
    if (three) for (let s = 1; s <= 3; s++) {
      const [a, b] = regionX(s);
      g.fillStyle = rgba(C.band[s], on[s] ? 0.13 : 0.04); g.fillRect(a, r.y, b - a, r.h);
    }
    g.font = '11px system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
      const x = Math.round(xForFreq(f));
      g.fillStyle = 'rgba(255,255,255,0.06)'; g.fillRect(x, r.y, 1, r.h);
      g.fillStyle = C.dim; g.fillText(f >= 1000 ? `${f / 1000}k` : String(f), x, r.y + r.h + 8.5);
    }
    g.textAlign = 'right';
    for (const db of [-12, 12]) {
      const y = Math.round(gainY(db));
      g.fillStyle = 'rgba(255,255,255,0.05)'; g.fillRect(r.x, y, r.w, 1);
      g.fillStyle = rgba(C.dim, 0.8); g.fillText(`${db > 0 ? '+' : ''}${db}`, r.x + r.w - 4, y - 7.5);
    }
    g.fillStyle = 'rgba(255,255,255,0.18)'; g.fillRect(r.x, Math.round(gainY(0)), r.w, 1);

    const specY = (db) => r.y + r.h - clamp((db + 90) / 90, 0, 1) * r.h;
    const path = (d, yOf) => { g.beginPath(); for (let i = 0; i < NUM; i++) { const x = r.x + (r.w * i) / (NUM - 1); i ? g.lineTo(x, yOf(d[i])) : g.moveTo(x, yOf(d[0])); } };
    // The input as a grey fill, the output as a white line over it, the key in pink
    path(selfDb, specY); g.lineTo(r.x + r.w, r.y + r.h); g.lineTo(r.x, r.y + r.h); g.closePath();
    g.fillStyle = rgba(C.dim, 0.2); g.fill();
    if (keyConnected) { path(keyDb, specY); g.strokeStyle = rgba(C.key, 0.85); g.lineWidth = 1.3; g.stroke(); }
    path(outDb, specY); g.strokeStyle = rgba(C.text, 0.8); g.lineWidth = 1.2; g.stroke();

    g.setLineDash([6, 4]); g.lineWidth = 1.6;
    for (let s = three ? 1 : 0; s <= (three ? 3 : 0); s++) {
      const [a, b] = regionX(s), ps = paramSet(s);
      g.strokeStyle = rgba(C.band[s], on[s] ? 0.95 : 0.35);
      const yc = gainY(-val(SETS[ps] + 'maxCut'));
      g.beginPath(); g.moveTo(a + 3, yc); g.lineTo(b - 3, yc); g.stroke();
      if (showsBoost(s)) { const yb = gainY(val(SETS[ps] + 'maxBoost')); g.beginPath(); g.moveTo(a + 3, yb); g.lineTo(b - 3, yb); g.stroke(); }
    }
    g.setLineDash([]);

    const curve = new Float32Array(NUM);
    for (let p = 0; p < NUM; p++) curve[p] = curveDbAt(pointFreq(p));
    path(curve, gainY); g.strokeStyle = three ? C.text : C.band[0]; g.lineWidth = 2.2; g.lineJoin = 'round'; g.stroke();

    if (three) for (const i of [0, 1]) {
      const f = i === 0 ? f1() : f2(), x = xForFreq(f), active = grab.what === 'divider' && grab.index === i;
      g.strokeStyle = rgba(C.text, active ? 0.95 : 0.55); g.lineWidth = active ? 2 : 1.4;
      g.beginPath(); g.moveTo(x, r.y); g.lineTo(x, r.y + r.h); g.stroke();
      g.fillStyle = C.panel; g.fillRect(x - 30, r.y + 4, 60, 17);
      g.fillStyle = C.text; g.textAlign = 'center';
      g.fillText(f >= 1000 ? `${(f / 1000).toFixed(2)} k` : `${Math.round(f)} Hz`, x, r.y + 12.5);
    }

    for (const i of [0, 1]) {
      const dot = filterDot(i), tip = filterTip(i), fon = filterOn(i);
      const active = (grab.what === 'filter' || grab.what === 'slope') && grab.index === i;
      g.strokeStyle = g.fillStyle = rgba(C.text, active ? 0.95 : fon ? 0.7 : 0.35); g.lineWidth = 2;
      g.beginPath(); g.moveTo(dot.x, dot.y); g.lineTo(tip.x, tip.y); g.stroke();
      g.beginPath(); g.arc(tip.x, tip.y, 4.5, 0, 2 * Math.PI); g.fill();
      g.fillStyle = C.well; g.beginPath(); g.arc(tip.x, tip.y, 2, 0, 2 * Math.PI); g.fill();
      if (fon) { g.fillStyle = C.text; g.beginPath(); g.arc(dot.x, dot.y, 6.5, 0, 2 * Math.PI); g.fill(); }
      else {
        g.fillStyle = C.well; g.beginPath(); g.arc(dot.x, dot.y, 6, 0, 2 * Math.PI); g.fill();
        g.strokeStyle = rgba(C.text, 0.6); g.lineWidth = 1.5; g.stroke();
      }
    }

    if (['gain', 'cut', 'boost', 'filter', 'slope'].includes(grab.what)) {
      const nm = { gain: 'Gain', cut: 'Max Cut', boost: 'Max Boost' }[grab.what] ?? (grab.index === 0 ? 'HPF' : 'LPF');
      const t = `${nm}  ${text(paramFor(grab))}`;
      const tx = clamp(tagPos.x - 60, r.x, r.x + r.w - 120), ty = clamp(tagPos.y - 32, r.y, r.y + r.h - 20);
      g.fillStyle = C.panel; g.fillRect(tx, ty, 120, 20);
      g.strokeStyle = C.band[grab.set ?? 0]; g.lineWidth = 1; g.strokeRect(tx + 0.5, ty + 0.5, 119, 19);
      g.fillStyle = C.text; g.textAlign = 'center'; g.fillText(t, tx + 60, ty + 10.5);
    }
  }

  // ---------- output strip: peak meter, limiter gain reduction, ceiling ----------
  // Right column: output meter with the limiter, then the Output knob
  const RIGHT_X = 12 + MAIN_W + 8, METER_H = SPEC_H - 2;
  const strip = place(make('rc-strip'), RIGHT_X + 6, 40, 72, SPEC_H + 62);
  const meterBox = place(make('rc-out-meter', strip), 0, 0, 72, METER_H);
  const meterPrep = canvasIn(meterBox);
  const ceilingField = numberField(strip, C.band[0]);
  place(ceilingField.el, 0, METER_H + 6, 72, 32);
  ceilingField.bind('ceiling', 'Ceiling', TIP.ceiling);
  meterBox.title = TIP.strip;
  const limitBtn = lampButton(strip, 'Limit', 'limit', TIP.limit);
  place(limitBtn.el, 0, METER_H + 42, 72, 22);
  const outRule = place(make('rc-line'), RIGHT_X, 40 + SPEC_H + 62 + 12, 84, 1);
  outRule.style.background = C.edge;
  const outKnob = api.makeKnob('output');
  outKnob.classList.add('rc-knob', 'rc-out-knob');
  outKnob.title = TIP.output;
  outKnob.style.setProperty('--arc', css.getPropertyValue('--ix-arc').trim() || '#c9cacc');
  win.append(outKnob);
  place(outKnob, RIGHT_X, 40 + SPEC_H + 62 + 23, 84, 92);
  const TOP = 6, BOTTOM = -36;
  const yFor = (db, h) => h - ((clamp(db, BOTTOM, TOP) - BOTTOM) / (TOP - BOTTOM)) * h;
  let peakDb = -100, grDb = 0;
  drag(meterBox, {
    typed: () => 'ceiling',
    down: (pt) => set('ceiling', BOTTOM + ((METER_H - pt.y) / METER_H) * (TOP - BOTTOM)),
    move: (pt) => set('ceiling', BOTTOM + ((METER_H - pt.y) / METER_H) * (TOP - BOTTOM)),
    dbl: () => reset('ceiling'),
  });
  function drawStrip() {
    const { g, w, h } = meterPrep();
    g.fillStyle = C.well; g.fillRect(0, 0, w, h);
    g.fillStyle = rgba(C.text, 0.6);
    const top = yFor(peakDb, h);
    g.fillRect(4, top, w - 8 - 12, h - 2 - top);
    g.fillStyle = rgba(C.band[0], 0.85);
    g.fillRect(w - 12, 2, 8, clamp(-grDb / 12, 0, 1) * (h - 4));
    g.fillStyle = 'rgba(255,255,255,0.12)';
    for (const db of [0, -12, -24]) g.fillRect(2, Math.round(yFor(db, h)), w - 4, 1);
    const y = yFor(val('ceiling'), h);
    g.fillStyle = rgba(C.band[0], val('limit') > 0.5 ? 1 : 0.35);
    g.fillRect(0, y - 1, w, 2);
    g.beginPath(); g.moveTo(0, y - 5); g.lineTo(0, y + 5); g.lineTo(6, y); g.closePath(); g.fill();
  }

  // ---------- band columns ----------
  const AREA = { x: 12, y: 40 + SPEC_H + 10, w: MAIN_W, h: H - 12 - 40 - 8 - (40 + SPEC_H + 10) };
  const TOP_H = 266, KNOB_GAP = 8;   // Full, and 3 Band while linked: the knobs sit in their own panel below

  // The band's curve (display only)
  function curveGraph(parent, colour) {
    const node = make('rc-curve', parent);
    const prep = canvasIn(node);
    return {
      el: node,
      draw(b, x, xOk, active) {
        const { g, w, h } = prep();
        g.fillStyle = C.well; g.fillRect(0, 0, w, h);
        const comp = b.mode === COMP;
        const xLo = comp ? -60 : -24, xHi = comp ? 0 : 24, yLo = comp ? -60 : -24, yHi = comp ? 0 : 12;
        const ax = 5, ay = 5, aw = w - 10, ah = h - 10 - 14;
        const px = (v) => ax + ((v - xLo) / (xHi - xLo)) * aw;
        const py = (v) => ay + ah - ((clamp(v, yLo, yHi) - yLo) / (yHi - yLo)) * ah;
        const yOf = (v) => { const gdb = staticGainDb(b, v); return comp ? v + gdb : gdb; };
        g.setLineDash([3, 3]); g.lineWidth = 1; g.strokeStyle = 'rgba(255,255,255,0.16)';
        g.beginPath();
        if (comp) { g.moveTo(px(xLo), py(yLo)); g.lineTo(px(xHi), py(yHi)); } else { g.moveTo(ax, py(0)); g.lineTo(ax + aw, py(0)); }
        g.stroke();
        const at = comp ? b.thresh : b.mode === DUCK ? b.duckThresh : b.target;
        g.strokeStyle = rgba(colour, 0.55);
        g.beginPath(); g.moveTo(px(at), ay); g.lineTo(px(at), ay + ah); g.stroke();
        g.setLineDash([]);
        g.font = '10.5px system-ui, sans-serif'; g.textBaseline = 'middle'; g.fillStyle = C.dim;
        const name = b.mode === RIDE ? 'Target' : 'Thr', left = px(at) > ax + aw - 44;
        g.textAlign = left ? 'right' : 'left';
        g.fillText(name, left ? px(at) - 4 : px(at) + 4, ay + 6);
        g.beginPath();
        for (let i = 0; i <= 96; i++) { const v = xLo + ((xHi - xLo) * i) / 96; i ? g.lineTo(px(v), py(yOf(v))) : g.moveTo(px(v), py(yOf(v))); }
        g.strokeStyle = rgba(colour, active ? 1 : 0.35); g.lineWidth = 2; g.lineJoin = 'round'; g.stroke();
        if (xOk && active) {
          const v = clamp(x, xLo, xHi);
          g.fillStyle = C.text; g.beginPath(); g.arc(px(v), py(yOf(v)), 4, 0, 2 * Math.PI); g.fill();
        }
        g.fillStyle = C.dim; g.textAlign = 'left';
        g.fillText(comp ? '入る音量' : b.mode === DUCK ? 'Sidechain − 自分' : '自分 − Sidechain', 5, h - 8.5);
        g.textAlign = 'right';
        g.fillText(comp ? '出る音量' : '音量の変化', w - 5, h - 8.5);
      },
    };
  }

  function panel(g, x, y, w, h, colour, on) {
    g.fillStyle = C.panel; g.fillRect(x, y, w, h);
    g.strokeStyle = C.edge; g.lineWidth = 1; g.strokeRect(x + 0.5, y + 0.5, w - 1, h - 1);
    g.fillStyle = rgba(colour, on ? 1 : 0.3); g.fillRect(x + 6, y + 1, w - 12, 4);
  }

  function bandColumn(s) {
    const colour = C.band[s];
    const node = make('rc-col');
    const prep = canvasIn(node);
    const onBtn = lampButton(node, SET_NAMES[s], SETS[s] + 'on', TIP.on);   // the lamp and the band's name
    const mode = segmented(node, SETS[s] + 'mode', ['Comp', 'Duck', 'Ride'], colour, TIP.mode);
    const graph = curveGraph(node, colour);
    const level = markerMeter(node, -90, 0, false, TIP.level), diff = markerMeter(node, -24, 24, true, TIP.diff);
    const levelF = numberField(node, colour), diffF = numberField(node, colour), gainF = numberField(node, colour),
      cutF = numberField(node, colour), boostF = numberField(node, colour);
    const knobs = Object.fromEntries(KNOBS.map((k) => [k.id, knob(node, s, k, colour)]));
    const history = new Float32Array(150);
    let histPos = 0, total = 0, mainDb = -150, keyLevel = -150, source = s, showKnobs = true;
    const geo = {};
    const c = {
      node, mode,
      get total() { return total; },
      isOn: () => val(SETS[s] + 'on') > 0.5,
      getMode: () => Math.round(val(SETS[s] + 'mode')),
      setParamSource(src) { source = src; },
      setShowKnobs(v) { showKnobs = v; },
      meter(v) { total = v[3 * s] + val(SETS[source] + 'gain'); mainDb = v[3 * s + 1]; keyLevel = v[3 * s + 2]; history[histPos] = total; histPos = (histPos + 1) % history.length; },
      layout(x, y, w, h) {
        place(node, x, y, w, h);
        Object.values(knobs).forEach((k) => { k.hidden = true; });
        const m = c.getMode(), pre = SETS[source];
        // Which parameters the meters and fields edit
        if (m === COMP) { level.bind(pre + 'thresh', colour, 'above'); levelF.bind(pre + 'thresh', 'Threshold', TIP.thresh); }
        else { level.bind(pre + 'floor', colour, 'below'); levelF.bind(pre + 'floor', 'Floor', TIP.floor); }
        level.setCaption('Level');
        if (m === DUCK) { diff.bind(pre + 'duckThresh', colour, 'above'); diff.setCaption('Sidechain − 自分'); diffF.bind(pre + 'duckThresh', 'Duck Thr', TIP.duckThr); }
        else if (m === RIDE) { diff.bind(pre + 'target', colour, 'none'); diff.setCaption('自分 − Sidechain'); diffF.bind(pre + 'target', 'Target', TIP.target); }
        diff.el.hidden = diffF.el.hidden = m === COMP;
        gainF.bind(pre + 'gain', 'Gain', TIP.gain); cutF.bind(pre + 'maxCut', 'Max Cut', TIP.maxCut); boostF.bind(pre + 'maxBoost', 'Max Boost', TIP.maxBoost);
        boostF.el.hidden = m !== RIDE;
        graph.el.title = TIP.curve[m];

        const wide = w > 600;   // Full: one band across the width, its knobs in a panel below
        const topH = wide ? TOP_H : h;
        geo.top = [0, 0, w, topH];
        geo.knobs = wide ? [0, TOP_H + KNOB_GAP, w, h - TOP_H - KNOB_GAP] : null;
        const rx = 10, rw = w - 20;
        let ry = 14;
        place(mode.el, rx + rw - 156, ry, 156, 26);
        place(onBtn.el, rx, ry, 90, 26);
        ry += 32;
        const fieldW = 98, rowH = 30;
        let lx, lw, ly;
        if (wide) {
          // Meters and fields at the left, the curve in the middle, the number and its history at the right
          geo.number = [rx + rw - 200, ry, 200, 44];
          geo.hist = [rx + rw - 200, ry + 50, 200, topH - 10 - ry - 50];
          place(graph.el, rx + rw - 200 - 14 - 260, ry, 260, topH - 10 - ry);
          lx = rx; lw = rw - 200 - 14 - 260 - 14; ly = ry;
        } else {
          geo.number = [rx, ry, 128, 44];
          geo.hist = [rx, ry + 44, 128, 56];
          place(graph.el, rx + 138, ry, rw - 138, 100);
          lx = rx; lw = rw; ly = ry + 108;
        }
        place(levelF.el, lx + lw - fieldW, ly, fieldW, rowH); place(level.el, lx, ly, lw - fieldW - 6, rowH);
        ly += rowH + 6;
        place(diffF.el, lx + lw - fieldW, ly, fieldW, rowH); place(diff.el, lx, ly, lw - fieldW - 6, rowH);
        ly += rowH + 8;
        const fw = (lw - 12) / 3;   // same width in every mode, so the fields line up across bands
        [gainF, cutF, boostF].forEach((f, i) => place(f.el, lx + i * (fw + 6), ly, fw, rowH));
        ly += rowH + 8;
        if (showKnobs) {
          const ks = knobIdsFor(m).map((id) => knobs[id]);
          if (wide) { const [, ky, , kh] = geo.knobs; placeRow(ks, 12, ky + 8, w - 24, kh - 16, 104, 104); }
          else placeRow(ks, lx, ly, lw, h - 10 - ly, 110, 104);
        }
      },
      sync() {
        onBtn.sync(); mode.sync();
        [levelF, diffF, gainF, cutF, boostF].forEach((f) => f.sync());
        const m = c.getMode();
        const keyOk = keyConnected && keyLevel > -89, selfOk = mainDb > -89;
        level.setValues(mainDb, selfOk, keyLevel, keyOk, m !== COMP);
        if (m === DUCK) diff.setValues(keyLevel - mainDb, keyOk && selfOk, 0, false, false);
        else if (m === RIDE) diff.setValues(mainDb - keyLevel, keyOk && selfOk, 0, false, false);
        level.draw(); if (m !== COMP) diff.draw();
        const on = c.isOn();
        // The curve uses the values this column edits (Low's while linked) with the column's own mode
        const pre = SETS[source];
        const b = Object.fromEntries(['thresh', 'ratio', 'knee', 'duckThresh', 'duckRatio', 'target', 'amount', 'maxCut', 'maxBoost'].map((k) => [k, val(pre + k)]));
        b.mode = m;
        const now = m === COMP ? mainDb : m === DUCK ? keyLevel - mainDb : mainDb - keyLevel;
        graph.draw(b, now, m === COMP ? selfOk : keyOk && selfOk, on);

        const { g, w, h } = prep();
        g.clearRect(0, 0, w, h);
        panel(g, ...geo.top, colour, on);
        if (geo.knobs) panel(g, ...geo.knobs, colour, on);
        g.textBaseline = 'middle'; g.textAlign = 'left';
        g.fillStyle = on ? C.text : C.dim; g.font = 'bold 30px system-ui, sans-serif';
        g.fillText(signedDb(total), geo.number[0], geo.number[1] + 23);
        const [hx, hy, hw, hh] = geo.hist, cy = hy + hh / 2;
        g.fillStyle = C.well; g.fillRect(hx, hy, hw, hh);
        g.beginPath(); g.moveTo(hx, cy);
        for (let i = 0; i < history.length; i++) {
          const v = history[(histPos + i) % history.length];
          g.lineTo(hx + (hw * i) / (history.length - 1), cy - clamp(v / 24, -1, 1) * (hh / 2 - 1));
        }
        g.lineTo(hx + hw, cy); g.closePath();
        g.fillStyle = rgba(colour, on ? 0.85 : 0.35); g.fill();
        g.fillStyle = 'rgba(255,255,255,0.2)'; g.fillRect(hx, Math.round(cy), hw, 1);
      },
    };
    return c;
  }
  const columns = [0, 1, 2, 3].map(bandColumn);

  // Knobs of the Low set spanning all three bands while Link is on
  const linkedBox = make('rc-linked');
  const linkedPrep = canvasIn(linkedBox);
  const linkedKnobs = Object.fromEntries(KNOBS.map((k) => [k.id, knob(linkedBox, 1, k, C.shared)]));
  // The bands can use different modes while sharing these knobs, so name the mode a knob belongs to
  linkedKnobs.ratio.querySelector('.knob-label').textContent = 'Comp Ratio';
  linkedKnobs.amount.querySelector('.knob-label').textContent = 'Ride Amount';
  function layoutLinked(x, y, w, h) {
    place(linkedBox, x, y, w, h);
    Object.values(linkedKnobs).forEach((k) => { k.hidden = true; });
    const used = [false, false, false];
    for (let s = 1; s <= 3; s++) used[columns[s].getMode()] = true;
    const ids = KNOBS.map((k) => k.id).filter((id) => used.some((u, m) => u && knobIdsFor(m).includes(id)));
    placeRow(ids.map((id) => linkedKnobs[id]), 12, 8, w - 24, h - 16, 120, 104);
    const { g, w: cw, h: ch } = linkedPrep();
    panel(g, 0, 0, cw, ch, C.shared, true);
  }

  // ---------- footer ----------
  const FOOT_Y = H - 12 - 40 + 7;
  const footLine = place(make('rc-line'), 12, H - 56, W - 24, 1);
  footLine.style.background = C.edge;
  const bandMode = segmented(win, 'bandMode', ['Full', '3 Band'], C.text, TIP.bandMode);
  place(bandMode.el, 12, FOOT_Y, 150, 26);
  const linkBtn = lampButton(win, 'Link', 'link', TIP.link);
  place(linkBtn.el, 178, FOOT_Y, 64, 26);
  const laBtn = lampButton(win, 'Lookahead', 'lookahead', TIP.lookahead);
  place(laBtn.el, 242, FOOT_Y, 100, 26);
  const latencyEl = place(make('rc-latency'), 342, FOOT_Y, 64, 26);
  const wtBtn = lampButton(win, 'Ride Weighting', 'weighting', TIP.weighting);
  place(wtBtn.el, 414, FOOT_Y, 136, 26);
  const scLamp = place(make('rc-sc'), W - 12 - 96, FOOT_Y, 96, 26);
  scLamp.innerHTML = '<span class="rc-sc-dot"></span>Sidechain';
  const head = place(make('rc-head'), 16, 0, W - 32, 40);
  head.innerHTML = '<span class="ix-name">RelativeComp</span><span class="ix-brand">infræqnc</span>';

  // ---------- refresh ----------
  let latency = 0, shown = '';
  function update() {
    const three = threeBand(), link = linked();
    for (let s = 0; s < 4; s++) setGain[s] = Math.pow(10, columns[s].total / 20);
    const modes = columns.map((c) => c.getMode()).join(',');
    const key = `${three}/${link}/${modes}`;
    if (key !== shown) {
      shown = key;
      columns[0].node.hidden = three;
      for (let s = 1; s <= 3; s++) { columns[s].node.hidden = !three; columns[s].setShowKnobs(!link); }
      columns[2].setParamSource(link ? 1 : 2);
      columns[3].setParamSource(link ? 1 : 3);
      linkedBox.hidden = !link;
      if (!three) columns[0].layout(AREA.x, AREA.y, AREA.w, AREA.h);
      else {
        const colH = link ? TOP_H : AREA.h, w = (AREA.w - 20) / 3;
        for (let b = 0; b < 3; b++) columns[b + 1].layout(AREA.x + b * (w + 10), AREA.y, w, colH);
        if (link) layoutLinked(AREA.x, AREA.y + TOP_H + KNOB_GAP, AREA.w, AREA.h - TOP_H - KNOB_GAP);
      }
      // Low's column and the shared box have their own knobs for the same low_* parameters:
      // the ones coming into view may show a value set through the others
      el.querySelectorAll('.rc-knob').forEach((k) => k.render());
    }
    columns.forEach((c) => { if (!c.node.hidden) c.sync(); });
    bandMode.sync(); linkBtn.sync(); laBtn.sync(); wtBtn.sync(); limitBtn.sync();
    linkBtn.el.disabled = !three;
    wtBtn.el.disabled = three || columns[0].getMode() !== RIDE;
    ceilingField.sync();
    latencyEl.textContent = latency > 0 ? `${latency} smp` : '';
    scLamp.classList.toggle('is-on', keyConnected);
    drawSpectrum();
    drawStrip();
  }
  new ResizeObserver(update).observe(win);
  update();

  // ---------- meters from the audio thread (about 30 per second) ----------
  return (d) => {
    sampleRate = d.sampleRate ?? sampleRate;
    latency = d.latency ?? latency;
    const v = d.values;
    for (const c of columns) c.meter(v);
    const pk = v[12], lg = v[13];
    const pkDb = pk > 1e-6 ? 20 * Math.log10(pk) : -100;
    peakDb = pkDb > peakDb ? pkDb : Math.max(pkDb, peakDb - 0.8);
    const gdb = 20 * Math.log10(Math.max(lg, 1e-6));
    grDb = gdb < grDb ? gdb : Math.min(0, grDb + 0.5);
    if (d.analyser) {
      keyConnected = d.analyser.keyConnected;
      analyse(d.analyser.self, selfDb);
      analyse(d.analyser.key, keyDb);
      if (d.analyser.out) analyse(d.analyser.out, outDb);
    }
    update();
  };
}
