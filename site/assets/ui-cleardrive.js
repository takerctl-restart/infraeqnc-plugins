// ClearDrive's window for the demo: the same layout and behaviour as the VST3 editor
// (plugins/ClearDrive/Source/PluginEditor.cpp). Mounted by demo.js through manifest.json "ui".
//
// The graph is a control too, as in the editor:
//   Top: the white curve is what the tone controls do; its points move Tight, Mud, Lead, Presence, Hi-Cut and Air.
//   Bottom: the pink bands are how hard each band is driven (Gain plus its Low, Mid or High Drive);
//   the dashed line is Gain, the level the bands are set against.
//   Behind both: the spectrum of what comes out. With Cab on, an amber line shows the cabinet's part of the curve.
//
// The VST3 also lists, saves and deletes your own presets; the demo lists only the three factory presets
// (plugins/ClearDrive/Source/PresetManager.cpp).

const PRESETS = [
  { name: 'Default', values: {} },
  { name: 'Backing', values: { width: 0.6 } },
  { name: 'Lead', values: { gain: 42, lead: 8, leadFreq: 2000, width: 0.2, output: -6 } },
];
const PRESET_TIP = '最初から入っているプリセットです';
// The plugin's preset buttons, shown so the page tells there is a preset library; they do nothing here
const PRESET_BUTTONS = [
  ['Save', '今の設定をプリセットとして保存します。プラグインで使えます'],
  ['Delete', '選んでいる自作のプリセットを消します。プラグインで使えます'],
  ['Folder', 'プリセットの保存先のフォルダーを開きます。プラグインで使えます'],
];
const VIEW_TIP = '白い線は音色、橙色の線はそのうちキャビネットの分、桃色の帯は歪みの量、灰色は出てくる音です';
const POINT_TIPS = {
  tight: '歪ませる前に低音を削るハイパスです。上げるほど低音が締まります',
  mud: '300 Hz のこもりを削ります',
  lead: '持ち上げる中心の周波数と量です。歪ませる前と後の両方にかかるので、音が前に出て伸びます',
  presence: '4 kHz を上げ下げします',
  hiCut: 'これより高い音を削ります。Cab を切っても効きます',
  air: '12 kHz より上を持ち上げます',
};
const POINT_NAMES = { tight: 'Tight', mud: 'Mud', lead: 'Lead', presence: 'Presence', hiCut: 'Hi-Cut', air: 'Air' };
const POINTS = ['tight', 'mud', 'lead', 'presence', 'hiCut', 'air'];
const BANDS = [['low', 'Low', 20, 120], ['mid', 'Mid', 120, 2500], ['high', 'High', 2500, 20000]]; // drive::kLowSplitHz, kHighSplitHz
const MIN_HZ = 20, MAX_HZ = 20000, TONE_DB = 18, DRIVE_MIN = -24, DRIVE_MAX = 78, CURVE_POINTS = 300;
const LEAD_PRE_SHARE = 0.5; // drive::kLeadPreShare
const PINK = '#d9799f', AXIS_TEXT = '#6f7276';

// ---------- drive::toneResponseDb: the same RBJ filters as plugins/ClearDrive/Source/dsp ----------
const FS = 48000;
function peak(hz, q, db) {
  const a = 10 ** (db / 40), w = (2 * Math.PI * hz) / FS, al = Math.sin(w) / (2 * q), a0 = 1 + al / a;
  return [(1 + al * a) / a0, (-2 * Math.cos(w)) / a0, (1 - al * a) / a0, (-2 * Math.cos(w)) / a0, (1 - al / a) / a0];
}
function pass(hz, high) {
  const w = (2 * Math.PI * hz) / FS, cw = Math.cos(w), al = Math.sin(w) / (2 * Math.SQRT1_2), a0 = 1 + al;
  const side = high ? 1 + cw : 1 - cw;
  return [side / 2 / a0, (high ? -side : side) / a0, side / 2 / a0, (-2 * cw) / a0, (1 - al) / a0];
}
function highShelf(hz, db) {
  const a = 10 ** (db / 40), w = (2 * Math.PI * hz) / FS, cw = Math.cos(w), al = (Math.sin(w) / 2) * Math.SQRT2, sa = 2 * Math.sqrt(a) * al;
  const a0 = a + 1 - (a - 1) * cw + sa;
  return [(a * (a + 1 + (a - 1) * cw + sa)) / a0, (-2 * a * (a - 1 + (a + 1) * cw)) / a0, (a * (a + 1 + (a - 1) * cw - sa)) / a0,
    (2 * (a - 1 - (a + 1) * cw)) / a0, (a + 1 - (a - 1) * cw - sa) / a0];
}
function onePoleHighPass(hz) { // drive::OnePole::setHighPass, as a biquad with no second-order terms
  const k = Math.tan((Math.PI * hz) / FS), b0 = 1 / (1 + k);
  return [b0, -b0, 0, (k - 1) / (1 + k), 0];
}
function magnitudeDb([b0, b1, b2, a1, a2], hz) {
  const w = (2 * Math.PI * hz) / FS, c1 = Math.cos(w), s1 = Math.sin(w), c2 = Math.cos(2 * w), s2 = Math.sin(2 * w);
  const nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2), dr = 1 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
  return 10 * Math.log10((nr * nr + ni * ni) / Math.max(1e-300, dr * dr + di * di));
}
// p: { tight, lead, leadFreq, mud, presence, hiCut, air, cab } in plain units
export function toneFilters(p) {
  const cab = p.cab > 0.5 ? 1 : 0, top = 0.45 * FS;
  return [onePoleHighPass(20), pass(p.tight, true), peak(p.leadFreq, 0.8, p.lead * LEAD_PRE_SHARE), peak(300, 1, p.mud), peak(4000, 0.8, p.presence),
    peak(p.leadFreq, 0.8, p.lead), peak(100, 1.2, 3 * cab), peak(400, 1, -3 * cab), peak(2500, 1, 2 * cab),
    peak(Math.min(5000, top), 1.2, 2.5 * cab), pass(Math.min(p.hiCut, top), false), highShelf(Math.min(12000, 0.4 * FS), p.air)];
}
export const toneResponseDb = (filters, hz) => filters.reduce((s, f) => s + magnitudeDb(f, hz), 0);
// drive::cabResponseDb: the cabinet's part alone
const CAB_FILTERS = [peak(100, 1.2, 3), peak(400, 1, -3), peak(2500, 1, 2), peak(Math.min(5000, 0.45 * FS), 1.2, 2.5)];
export const cabResponseDb = (hz) => toneResponseDb(CAB_FILTERS, hz);

// Spectrum: an FFT of the output, the loudest bin in each column, falling slowly when the sound stops
const SPECTRUM_COLUMNS = 200, SPECTRUM_FLOOR = -90, SPECTRUM_TOP = -6, SPECTRUM_FALL = 1.5; // dB per frame at 30 a second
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

const clamp = (x, lo, hi) => Math.min(hi, Math.max(lo, x));

export function mount(api) {
  const { el, params, values, indexOf, setValue, makeKnob, format } = api;
  const v = (id) => values[indexOf[id]];
  const set = (id, x) => { const p = params[indexOf[id]]; setValue(indexOf[id], clamp(x, p.min, p.max)); };

  el.classList.add('cd');
  el.innerHTML = `${api.header()}<div class="cd-body">
      <div class="cd-left">
        <div class="cd-view" role="application" tabindex="0" aria-label="音色と歪みのグラフ" title="${VIEW_TIP}"><canvas></canvas></div>
        <div class="cd-drive"></div>
      </div>
      <div class="cd-right">
        <h3 class="sec-title">Presets</h3><div class="cd-presets" role="radiogroup" aria-label="プリセット" title="${PRESET_TIP}"></div>
        <div class="cd-preset-buttons">${PRESET_BUTTONS.map(([n, t]) => `<button type="button" aria-disabled="true" title="${t}">${n}</button>`).join('')}</div>
        <section class="section"><h3 class="sec-title">Output</h3><div class="knobs"></div></section>
        <div class="cd-cab"><button class="lamp" type="button" aria-pressed="false">Cab</button></div>
      </div></div>`;

  // ---------- knobs ----------
  const driveRow = el.querySelector('.cd-drive');
  const driveKnobs = ['gain', 'low', 'mid', 'high', 'harmonics'].map((id) => { const k = makeKnob(id); driveRow.append(k); return k; });
  const outKnobs = ['gate', 'width', 'output'].map((id) => { const k = makeKnob(id); el.querySelector('.cd-right .knobs').append(k); return k; });
  const allKnobs = [...driveKnobs, ...outKnobs];
  const refreshKnobs = () => allKnobs.forEach((k) => k.render());

  const cabBtn = el.querySelector('.cd-cab .lamp');
  cabBtn.title = params[indexOf.cab].tip;
  const syncCab = () => cabBtn.setAttribute('aria-pressed', String(v('cab') > 0.5));
  // A switch has no min and max, so it is set directly (clamping it would give NaN)
  cabBtn.addEventListener('click', () => { setValue(indexOf.cab, v('cab') > 0.5 ? 0 : 1); syncCab(); draw(); mark(); });
  syncCab();

  // ---------- presets: one click loads one ----------
  const bar = el.querySelector('.cd-presets');
  const buttons = PRESETS.map((pr) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.setAttribute('role', 'radio');
    b.textContent = pr.name;
    b.addEventListener('click', () => {
      params.forEach((p, i) => setValue(i, pr.values[p.id] ?? p.default));
      refreshKnobs(); syncCab(); draw(); mark();
    });
    bar.append(b);
    return b;
  });
  // A preset is lit while every parameter still has its value
  function mark() {
    buttons.forEach((b, k) => {
      const pv = PRESETS[k].values;
      const same = params.every((p, i) => Math.abs(values[i] - (pv[p.id] ?? p.default)) < 1e-6);
      b.setAttribute('aria-checked', String(same));
    });
  }

  // ---------- graph ----------
  const box = el.querySelector('.cd-view'), canvas = box.querySelector('canvas'), g = canvas.getContext('2d');
  let hover = null, grab = null, down = null, curve = [], filters = null, shownKey = '';
  const cabCurve = Array.from({ length: CURVE_POINTS + 1 }, (_, i) => cabResponseDb(MIN_HZ * (MAX_HZ / MIN_HZ) ** (i / CURVE_POINTS)));
  const spectrum = new Float32Array(SPECTRUM_COLUMNS).fill(SPECTRUM_FLOOR);
  // samples: interleaved L R, oldest first
  function updateSpectrum(samples, fs) {
    const n = samples.length / 2, re = new Float64Array(n), im = new Float64Array(n);
    for (let i = 0; i < n; i++) re[i] = 0.5 * (samples[2 * i] + samples[2 * i + 1]) * (0.5 - 0.5 * Math.cos((2 * Math.PI * i) / n));
    fft(re, im);
    const df = fs / n, norm = 4 / n; // a full-scale sine reads 0 dB
    for (let c = 0; c < SPECTRUM_COLUMNS; c++) {
      const f0 = MIN_HZ * (MAX_HZ / MIN_HZ) ** (c / SPECTRUM_COLUMNS), f1 = MIN_HZ * (MAX_HZ / MIN_HZ) ** ((c + 1) / SPECTRUM_COLUMNS);
      const k0 = clamp(Math.floor(f0 / df), 1, n / 2 - 1), k1 = clamp(Math.ceil(f1 / df), k0, n / 2 - 1);
      let peakMag = 0;
      for (let k = k0; k <= k1; k++) peakMag = Math.max(peakMag, Math.hypot(re[k], im[k]) * norm);
      const db = clamp(20 * Math.log10(Math.max(peakMag, 1e-9)), SPECTRUM_FLOOR, 0);
      spectrum[c] = Math.max(db, spectrum[c] - SPECTRUM_FALL);
    }
  }

  const geo = () => {
    const w = canvas.clientWidth, h = canvas.clientHeight;
    const toneBottom = 16 + (h - 44) * 0.628;
    return { left: 44, right: w - 12, toneTop: 16, toneBottom, driveTop: toneBottom + 26, driveBottom: h - 28 };
  };
  const X = (G, hz) => G.left + ((G.right - G.left) * Math.log(hz / MIN_HZ)) / Math.log(MAX_HZ / MIN_HZ);
  const yTone = (G, db) => G.toneTop + ((G.toneBottom - G.toneTop) * (TONE_DB - db)) / (2 * TONE_DB);
  const yDrive = (G, db) => G.driveBottom - ((G.driveBottom - G.driveTop) * (clamp(db, DRIVE_MIN, DRIVE_MAX) - DRIVE_MIN)) / (DRIVE_MAX - DRIVE_MIN);
  const pxPerToneDb = (G) => (G.toneBottom - G.toneTop) / (2 * TONE_DB);
  const pxPerDriveDb = (G) => (G.driveBottom - G.driveTop) / (DRIVE_MAX - DRIVE_MIN);

  function update() {
    const p = { tight: v('tight'), lead: v('lead'), leadFreq: v('leadFreq'), mud: v('mud'), presence: v('presence'), hiCut: v('hiCut'), air: v('air'), cab: v('cab') };
    const key = JSON.stringify(p);
    if (key === shownKey) return;
    shownKey = key;
    filters = toneFilters(p);
    curve = [];
    for (let i = 0; i <= CURVE_POINTS; i++) curve.push(toneResponseDb(filters, MIN_HZ * (MAX_HZ / MIN_HZ) ** (i / CURVE_POINTS)));
  }
  const pointHz = (id) => ({ tight: v('tight'), mud: 300, lead: v('leadFreq'), presence: 4000, hiCut: v('hiCut'), air: 12000 })[id];
  const pointAt = (G, id) => { const f = pointHz(id); return [X(G, f), yTone(G, clamp(toneResponseDb(filters, f), -TONE_DB, TONE_DB))]; };
  const bandRect = (G, k) => {
    const [id, , lo, hi] = BANDS[k];
    const x0 = X(G, lo) + 1.5, x1 = X(G, hi) - 1.5, top = yDrive(G, v('gain') + v(id));
    return { x: x0, y: top, w: x1 - x0, h: G.driveBottom - top };
  };

  function hitTest(sx, sy, G) {
    let best = null, bestD = 10;
    for (const id of POINTS) {
      const [px, py] = pointAt(G, id), d = Math.hypot(px - sx, py - sy);
      if (d < bestD) { bestD = d; best = id; }
    }
    if (best) return best;
    if (Math.abs(sy - yDrive(G, v('gain'))) <= 5 && sx >= G.left - 36 && sx <= G.right) return 'gain';
    for (let k = 0; k < 3; k++) {
      const r = bandRect(G, k);
      if (sx >= r.x && sx <= r.x + r.w && sy >= r.y - 6 && sy <= G.driveBottom) return BANDS[k][0];
    }
    return null;
  }
  // The first is the one right-click opens
  const idsFor = (item) => (item === 'lead' ? ['lead', 'leadFreq'] : item ? [item] : []);
  const tipFor = (item) => POINT_TIPS[item] ?? (item ? params[indexOf[item]].tip : VIEW_TIP);
  const text = (id) => format(params[indexOf[id]], v(id));

  // Gain at the left, Low, Mid and High under their bands, Harmonics at the right (as in the editor)
  const KNOB_W = 72;
  function placeKnobs(G, w) {
    const under = (lo, hi) => X(G, Math.sqrt(lo * hi)) - KNOB_W / 2;
    const xs = [0, Math.max(KNOB_W + 4, under(20, 120)), under(120, 2500), 0, w - KNOB_W];
    xs[3] = Math.min(xs[4] - KNOB_W - 4, under(2500, 20000));
    driveKnobs.forEach((k, i) => { k.style.left = `${Math.round(xs[i])}px`; });
  }

  function draw() {
    update();
    const dpr = devicePixelRatio || 1;
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr);
    }
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    const G = geo();
    placeKnobs(G, w);
    const font = (px, bold) => `${bold ? '700 ' : ''}${px}px "Segoe UI", "Yu Gothic UI", system-ui, sans-serif`;

    // Spectrum of the output, behind everything
    g.fillStyle = 'rgba(155, 157, 161, 0.13)';
    g.beginPath(); g.moveTo(G.left, G.driveBottom);
    spectrum.forEach((db, c) => {
      const t = clamp((db - SPECTRUM_FLOOR) / (SPECTRUM_TOP - SPECTRUM_FLOOR), 0, 1);
      g.lineTo(G.left + ((G.right - G.left) * (c + 0.5)) / SPECTRUM_COLUMNS, G.driveBottom - (G.driveBottom - G.toneTop) * t);
    });
    g.lineTo(G.right, G.driveBottom); g.closePath(); g.fill();

    // Grid: frequencies through both halves, dB on the tone half
    g.font = font(11); g.textBaseline = 'middle';
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) {
      const x = Math.round(X(G, f)) + 0.5;
      g.strokeStyle = '#2a2c30'; g.lineWidth = 1;
      g.beginPath(); g.moveTo(x, G.toneTop); g.lineTo(x, G.driveBottom); g.stroke();
      g.fillStyle = AXIS_TEXT; g.textAlign = 'center';
      g.fillText(f >= 1000 ? `${f / 1000}k` : String(f), x, G.driveBottom + 13);
    }
    for (const db of [-12, -6, 0, 6, 12]) {
      const y = Math.round(yTone(G, db)) + 0.5;
      g.strokeStyle = db === 0 ? '#3a3c41' : '#2a2c30';
      g.beginPath(); g.moveTo(G.left, y); g.lineTo(G.right, y); g.stroke();
      g.fillStyle = AXIS_TEXT; g.textAlign = 'right';
      g.fillText(db > 0 ? `+${db}` : String(db), G.left - 6, y);
    }
    g.textAlign = 'left';
    g.fillText('Tone (dB)', G.left + 4, G.toneTop + 5);
    g.fillText('Drive (dB)', G.left + 4, G.driveTop - 13);

    // Drive bands
    for (let k = 0; k < 3; k++) {
      const [id, name] = BANDS[k], r = bandRect(G, k), hot = hover === id || grab === id, off = v(id);
      g.fillStyle = PINK; g.globalAlpha = hot ? 0.42 : 0.28; g.fillRect(r.x, r.y, r.w, r.h);
      g.globalAlpha = 1; g.fillRect(r.x, r.y - 1.25, r.w, 2.5);
      g.fillStyle = '#e6e5e1'; g.font = font(12); g.textAlign = 'center';
      g.fillText(`${name}  ${off > 0 ? '+' : ''}${off.toFixed(1)}`, r.x + r.w / 2, G.driveBottom - 12); // clear of the Gain line
    }

    // Gain: the level the bands are set against
    {
      const y = yDrive(G, v('gain')), hot = hover === 'gain' || grab === 'gain';
      g.strokeStyle = '#e6e5e1'; g.lineWidth = hot ? 2 : 1.5; g.setLineDash([5, 4]);
      g.beginPath(); g.moveTo(G.left, y); g.lineTo(G.right, y); g.stroke(); g.setLineDash([]);
      g.fillStyle = '#e6e5e1'; g.beginPath(); g.roundRect(G.left - 36, y - 8, 32, 16, 2); g.fill();
      g.fillStyle = '#151618'; g.font = font(11, true); g.textAlign = 'center'; g.fillText(String(Math.round(v('gain'))), G.left - 20, y + 0.5);
      g.fillStyle = '#e6e5e1'; g.font = font(11.5); g.textAlign = 'left';
      g.fillText(hot ? `Gain  ${text('gain')}` : 'Gain', G.left + 4, y - 11);
    }

    // Tone curve, clipped to its half
    g.save();
    g.beginPath(); g.rect(G.left, G.toneTop, G.right - G.left, G.toneBottom - G.toneTop); g.clip();
    // The cabinet's part, under the white curve
    if (v('cab') > 0.5) {
      g.strokeStyle = 'rgba(240, 164, 58, 0.85)'; g.lineWidth = 1.5;
      g.beginPath();
      cabCurve.forEach((db, i) => {
        const x = G.left + ((G.right - G.left) * i) / CURVE_POINTS, y = yTone(G, db);
        if (i === 0) g.moveTo(x, y); else g.lineTo(x, y);
      });
      g.stroke();
      g.fillStyle = '#f0a43a'; g.font = font(11); g.textAlign = 'right';
      g.fillText('Cab', G.right - 4, yTone(G, cabCurve[CURVE_POINTS]) - 9);
    }
    g.strokeStyle = '#e6e5e1'; g.lineWidth = 2; g.lineJoin = 'round';
    g.beginPath();
    curve.forEach((db, i) => {
      const x = G.left + ((G.right - G.left) * i) / CURVE_POINTS, y = yTone(G, clamp(db, -30, TONE_DB));
      if (i === 0) g.moveTo(x, y); else g.lineTo(x, y);
    });
    g.stroke();
    g.restore();

    // Points on the curve, with their names
    for (const id of POINTS) {
      const [px, py] = pointAt(G, id), hot = hover === id || grab === id, r = hot ? 7 : 5.5;
      g.beginPath(); g.arc(px, py, r, 0, 2 * Math.PI);
      g.fillStyle = hot ? '#e6e5e1' : '#151618'; g.fill();
      g.strokeStyle = '#e6e5e1'; g.lineWidth = 1.8; g.stroke();
      const label = hot ? [POINT_NAMES[id], ...idsFor(id).reverse().map(text)].join('  ') : POINT_NAMES[id];
      g.fillStyle = hot ? '#e6e5e1' : '#9b9da1'; g.font = font(hot ? 12 : 11.5);
      if (id === 'hiCut') { g.textAlign = 'right'; g.fillText(label, px - 9, py); }
      else if (id === 'air') { g.textAlign = 'left'; g.fillText(label, px + 9, py + 4); }
      else { g.textAlign = 'center'; g.fillText(label, px, id === 'mud' ? py + 16 : py - 16); }
    }
  }

  const local = (e) => { const r = canvas.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
  const cursorFor = (item) => (!item ? 'default' : item === 'tight' || item === 'hiCut' ? 'ew-resize' : item === 'lead' ? 'move' : 'ns-resize');
  function setHover(item) {
    if (item === hover) return;
    hover = item;
    box.style.cursor = cursorFor(item);
    box.title = tipFor(item);
    draw();
  }
  box.addEventListener('contextmenu', (e) => {
    const ids = idsFor(hitTest(...local(e), geo()));
    if (!ids.length) return;
    api.valueEntry(e, indexOf[ids[0]], () => { refreshKnobs(); draw(); mark(); });
  });
  box.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    const [sx, sy] = local(e);
    grab = hitTest(sx, sy, geo());
    if (!grab) return;
    box.setPointerCapture(e.pointerId);
    down = { sx, sy, values: idsFor(grab).map(v) };
    draw();
  });
  box.addEventListener('pointermove', (e) => {
    const [sx, sy] = local(e), G = geo();
    if (!grab) { setHover(hitTest(sx, sy, G)); return; }
    const dx = sx - down.sx, dy = down.sy - sy;
    const octaves = (dx / (G.right - G.left)) * Math.log2(MAX_HZ / MIN_HZ);
    const ids = idsFor(grab);
    if (grab === 'tight' || grab === 'hiCut') set(grab, down.values[0] * 2 ** octaves);
    else if (grab === 'lead') {
      // The curve shows the boost before and after the clipping together
      set('lead', down.values[0] + dy / pxPerToneDb(G) / (1 + LEAD_PRE_SHARE));
      set('leadFreq', down.values[1] * 2 ** octaves);
    } else if (POINTS.includes(grab)) set(ids[0], down.values[0] + dy / pxPerToneDb(G));
    else set(ids[0], down.values[0] + dy / pxPerDriveDb(G));
    refreshKnobs(); draw();
  });
  const release = (e) => { grab = null; setHover(e ? hitTest(...local(e), geo()) : null); draw(); mark(); };
  box.addEventListener('pointerup', release);
  box.addEventListener('pointercancel', () => release(null));
  box.addEventListener('pointerleave', () => { if (!grab) setHover(null); });
  box.addEventListener('dblclick', (e) => {
    for (const id of idsFor(hitTest(...local(e), geo()))) setValue(indexOf[id], params[indexOf[id]].default);
    refreshKnobs(); draw(); mark();
  });
  new ResizeObserver(draw).observe(canvas);

  // Knobs move the bands and the presets' lamps too
  const body = el.querySelector('.cd-body');
  const later = () => requestAnimationFrame(() => { draw(); mark(); });
  body.addEventListener('pointermove', (e) => { if (e.buttons) later(); });
  body.addEventListener('pointerup', later);
  body.addEventListener('wheel', later, { passive: true });
  body.addEventListener('keyup', later);
  body.addEventListener('dblclick', later);
  body.addEventListener('focusout', later);
  draw(); mark();
  return (d) => {
    if (!d.scope) return;
    updateSpectrum(d.scope, d.sampleRate ?? 48000);
    draw();
  };
}
