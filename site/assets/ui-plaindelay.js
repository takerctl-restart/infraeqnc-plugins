// PlainDelay's window for the demo: the same layout and behaviour as the VST3 editor
// (plugins/PlainDelay/Source/PluginEditor.cpp and DelayView.cpp). Mounted by demo.js through manifest.json "ui".
//
// The picture: the repeats on a time axis, the left side above the middle line, the right side below it. Their height
// is their level, their brightness what is sounding in them now. The points move Time L, Time R and Feedback.
//
// A host tells the VST3 the song's tempo; the page has a field for it above the window. The VST3 also keeps your own
// presets; the demo has no folder, so those buttons are shown but do nothing.

// Plain values by parameter id; everything else stays at its default. Mix stays as it is
// (plugins/PlainDelay/Source/PluginProcessor.cpp, factoryPresets), and so does the song's tempo.
const NOTE = (name) => ['1/64', '1/32T', '1/32', '1/16T', '1/32D', '1/16', '1/8T', '1/16D', '1/8', '1/4T', '1/8D', '1/4', '1/2T', '1/4D', '1/2', '1/2D', '1/1'].indexOf(name);
const PRESETS = [
  { name: 'Echo', values: {} },
  { name: 'Ping-Pong', values: { routing: 1, noteL: NOTE('1/8'), feedback: 0.6 } },
  { name: 'Swing', values: { routing: 1, link: 0, noteL: NOTE('1/8D'), noteR: NOTE('1/8'), feedback: 0.65 } },
  { name: 'Slapback', values: { character: 1, sync: 0, timeL: 110, feedback: 0.12, drive: 0.4, wobble: 0.1, rangeLow: 120, rangeHigh: 6000 } },
  { name: 'Worn Tape', values: { character: 1, feedback: 0.7, smear: 0.35, drive: 0.6, wobble: 0.4, rangeLow: 140, rangeHigh: 5200, ducking: 0.4 } },
  { name: 'Cloud', values: { routing: 1, link: 0, noteL: NOTE('1/4'), noteR: NOTE('1/8D'), feedback: 0.8, smear: 1, rangeLow: 200, rangeHigh: 6000, ducking: 0.3 } },
];
const KEPT = ['mix', 'bpm'];
const PRESET_TIP = '最初から入っているプリセットです';
const PRESET_BUTTONS = [
  ['Save', '今の設定をプリセットとして保存します。プラグインで使えます'],
  ['Delete', '選んでいる自作のプリセットを消します。プラグインで使えます'],
  ['Folder', 'プリセットの保存先のフォルダーを開きます。プラグインで使えます'],
];
const CHOICE_TIPS = {
  routing: ['左の音は左、右の音は右で繰り返します', '繰り返すたびに左右が入れ替わります'],
  first: ['最初の繰り返しを左で鳴らします。Ping-Pong のときに効きます', '最初の繰り返しを右で鳴らします。Ping-Pong のときに効きます'],
  character: ['音色を変えずに繰り返します。時間を変えても音程は動きません', 'テープのように、繰り返すたびに音が丸くなり、少し歪んで揺れます'],
};
const VIEW_TIP = '繰り返す音を時間の順に並べた図です。上が左、下が右で、鳴っているものほど明るくなります';
const TIME_TIP = '音が出てから、最初に繰り返すまでの時間です', LEFT_TIP = '左側で繰り返すまでの時間です';
const RIGHT_TIP = '右側で繰り返すまでの時間です。左とずらすと、左右に広がります';
const RANGE_TIP = '繰り返しに残す音の範囲です。狭めるほど、繰り返すたびに音が細くなって奥へ下がります';

const MAX_SECONDS = 5; // delay::kMaxSeconds
const OCTAVES = Math.log2(1000); // 20 Hz to 20 kHz
const BEAT_SPANS = [0.25, 0.5, 1, 2, 4, 8, 16, 32, 64], SECOND_SPANS = [0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 40];
const COLUMNS = 4096, PER_SECOND = 100; // the input's level, one peak per side every 10 ms
const AXIS_TEXT = '#7f8286', TEXT = '#e6e5e1', DISPLAY = '#151618', DIM = '#9b9da1';
const ink = (a) => `rgba(230, 229, 225, ${a})`;

const clamp = (x, lo, hi) => Math.min(hi, Math.max(lo, x));

// delay::noteSeconds and DelayProcessor::params: the two times in seconds. Checked by wasm/equiv/delay-times.mjs
const quarters = (name) => (4 / Number(name.match(/\/(\d+)/)[1])) * (name.endsWith('T') ? 2 / 3 : name.endsWith('D') ? 1.5 : 1);
function noteSeconds(name, bpm) {
  let s = (quarters(name) * 60) / Math.max(1, bpm);
  while (s > MAX_SECONDS) s /= 2;
  return s;
}
export function delayTimes(p, notes) {
  const time = (ms, note) => (p.sync < 0.5 ? ms / 1000 : noteSeconds(notes[Math.round(note)], p.bpm));
  const l = time(p.timeL, p.noteL);
  return [l, p.link > 0.5 ? l : time(p.timeR, p.noteR)];
}

export function mount(api) {
  const { el, params, values, indexOf, setValue, makeKnob, format } = api;
  const v = (id) => values[indexOf[id]], on = (id) => v(id) > 0.5;
  const param = (id) => params[indexOf[id]];
  const set = (id, x) => { const p = param(id); setValue(indexOf[id], clamp(x, p.min, p.max)); };
  const text = (id) => format(param(id), v(id));
  const notes = param('noteL').options;
  const settings = () => Object.fromEntries(params.map((p, i) => [p.id, values[i]]));

  el.classList.add('cd', 'pd');
  el.innerHTML = `${api.header()}<div class="cd-body">
      <div class="cd-left">
        <div class="cd-view" role="application" tabindex="0" aria-label="繰り返しの図" title="${VIEW_TIP}"><canvas></canvas></div>
        <div class="pd-switches"><div role="radiogroup" aria-label="Routing" data-choice="routing"></div><div role="radiogroup" aria-label="First Side" data-choice="first"></div><div role="radiogroup" aria-label="Character" data-choice="character"></div></div>
        <div class="pd-knobs"></div>
        <div class="pd-range" role="application" tabindex="0" aria-label="繰り返しに残す音の範囲" title="${RANGE_TIP}"><canvas></canvas></div>
      </div>
      <div class="cd-right">
        <h3 class="sec-title">Presets</h3><div class="cd-presets" role="radiogroup" aria-label="プリセット" title="${PRESET_TIP}"></div>
        <div class="cd-preset-buttons">${PRESET_BUTTONS.map(([n, t]) => `<button type="button" aria-disabled="true" title="${t}">${n}</button>`).join('')}</div>
        <section class="section pr-out"></section>
      </div></div>`;

  // ---------- the song's tempo ----------
  const tempo = document.querySelector('.tempo input'), bpm = param('bpm');
  tempo.min = bpm.min; tempo.max = bpm.max; tempo.value = bpm.default;
  tempo.addEventListener('input', () => { const x = tempo.valueAsNumber; if (x >= bpm.min && x <= bpm.max) { set('bpm', x); sync(); } });
  tempo.addEventListener('change', () => { if (Number.isFinite(tempo.valueAsNumber)) set('bpm', tempo.valueAsNumber); tempo.value = v('bpm'); sync(); });

  // ---------- knobs and switches ----------
  const knobs = {};
  const row = el.querySelector('.pd-knobs'), out = el.querySelector('.pr-out');
  const place = (id, parent, big, at) => { const k = makeKnob(id); if (big) k.classList.add('big'); if (at) k.classList.add(`at-${at}`); knobs[id] = k; parent.append(k); };
  place('timeL', row, true, 'l');
  place('noteL', row, true, 'l');
  place('timeR', row, true, 'r');
  place('noteR', row, true, 'r');
  const ties = document.createElement('div');
  ties.className = 'pd-ties';
  row.append(ties);
  place('feedback', row, true, 'f');
  for (const id of ['smear', 'drive', 'wobble']) place(id, row, false, id);
  for (const id of ['width', 'ducking']) place(id, out);
  place('mix', out, true);

  const lamp = (name, tip, parent, press) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.className = 'lamp';
    b.textContent = name;
    b.title = tip;
    b.addEventListener('click', () => { press(); sync(); });
    parent.append(b);
    return b;
  };
  const toggles = ['link', 'sync'].map((id) => [id, lamp(param(id).name, param(id).tip, ties, () => set(id, on(id) ? 0 : 1))]);
  const choices = Object.entries(CHOICE_TIPS).flatMap(([id, tips]) => param(id).options.map((name, i) => {
    const b = lamp(id === 'first' ? ['L→R', 'R→L'][i] : name, tips[i], el.querySelector(`[data-choice="${id}"]`), () => set(id, i));
    b.setAttribute('role', 'radio');
    return [id, i, b];
  }));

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
    for (const [id, i, b] of choices) {
      const lit = i === Math.round(v(id));
      b.setAttribute('aria-checked', String(lit));
      b.setAttribute('aria-pressed', String(lit));
      if (id === 'first') b.style.opacity = on('routing') ? 1 : 0.45;
    }
    for (const [id, b] of toggles) b.setAttribute('aria-pressed', String(on(id)));
    for (const side of 'LR') {
      knobs[`time${side}`].hidden = on('sync');
      knobs[`note${side}`].hidden = !on('sync');
    }
    // What plays no part now steps back; it can still be set for afterwards
    for (const [id, active] of [['timeR', !on('link')], ['noteR', !on('link')], ['drive', on('character')], ['wobble', on('character')]]) knobs[id].style.opacity = active ? 1 : 0.45;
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
  // The editor draws in a 600 x 330 window; the page may show it smaller, so everything is laid out in those units
  const W = 600, H = 330, L = 40, R = 566, TOP = 30, BOTTOM = 278, PW = R - L, MID = (TOP + BOTTOM) / 2, HALF = (BOTTOM - TOP) / 2 - 2;
  let hover = null, grab = null, down = null;
  let span = 0, gridSpan = 1; // seconds across; the grid's in beats or seconds
  let shape = null, repeats = [];
  const X = (s) => L + (PW * s) / span;
  const Y = (r) => { const h = HALF * Math.min(1, r.level); return r.side ? MID + 2 + h : MID - 2 - h; };

  function wantedSpan() {
    const { l, r, ping, beats, beat } = shape, least = (ping ? 3 * (l + r) : 5 * Math.max(l, r)) * 0.999;
    return beats ? (BEAT_SPANS.find((b) => b * beat >= least) ?? BEAT_SPANS.at(-1)) * beat : SECOND_SPANS.find((s) => s >= least) ?? SECOND_SPANS.at(-1);
  }
  function updateShape() {
    const p = settings(), [l, r] = delayTimes(p, notes), ping = p.routing > 0.5;
    shape = { p, l, r, ping, lead: p.first > 0.5 ? 1 : 0, beats: p.sync > 0.5, beat: 60 / p.bpm };
    const wanted = wantedSpan();
    if (!span) span = wanted;
    repeats = [];
    for (let side = 0; side < (ping ? 1 : 2); side++) {
      let at = 0, level = 1;
      for (let n = 0; n < 400; n++, level *= p.feedback) {
        const s = ping ? (n + shape.lead) % 2 : side;
        at += s ? r : l;
        if (n > 0 && (at > Math.max(span, wanted) || level < 0.004)) break;
        repeats.push({ at, side: s, count: n, level });
      }
    }
  }

  // What went in
  const levels = [new Float32Array(COLUMNS), new Float32Array(COLUMNS)];
  let columns = 0, peakNow = [0, 0], filled = 0, arrived = 0;
  function takeInput(samples, rate) { // interleaved
    const every = Math.round(rate / PER_SECOND);
    for (let i = 0; i < samples.length; i += 2) {
      for (const c of [0, 1]) peakNow[c] = Math.max(peakNow[c], Math.abs(samples[i + c]));
      if (++filled < every) continue;
      for (const c of [0, 1]) levels[c][columns % COLUMNS] = peakNow[c];
      columns++;
      filled = 0;
      peakNow = [0, 0];
    }
    arrived = performance.now();
  }
  // Sound arrives in lumps, 30 a second; the clock fills in between them
  const since = () => Math.min(5, ((performance.now() - arrived) / 1000) * PER_SECOND);
  function bright(side, from, to) {
    let m = 0;
    for (let age = Math.max(0, from); age <= Math.min(to, COLUMNS - 64) && age < columns; age++) m = Math.max(m, levels[side][(columns - 1 - age) % COLUMNS]);
    return clamp((20 * Math.log10(m + 1e-5) + 46) / 40, 0, 1);
  }
  function glow(r) {
    // What sounds in a repeat now went in that long ago; ping-pong takes both sides in on one
    const age = Math.round(r.at * PER_SECOND - since()), at = bright(r.side, age - 2, age + 2);
    return shape.ping ? Math.max(at, bright(1 - r.side, age - 2, age + 2)) : at;
  }

  const font = (px, bold) => `${bold ? '700 ' : ''}${px}px "Segoe UI", "Yu Gothic UI", system-ui, sans-serif`;
  function fit(c, ctx, width, height) {
    const dpr = devicePixelRatio || 1, w = c.clientWidth, h = c.clientHeight;
    if (!w) return false;
    if (c.width !== Math.round(w * dpr) || c.height !== Math.round(h * dpr)) { c.width = Math.round(w * dpr); c.height = Math.round(h * dpr); }
    ctx.setTransform((w * dpr) / width, 0, 0, (h * dpr) / height, 0, 0);
    ctx.clearRect(0, 0, width, height);
    ctx.textBaseline = 'middle';
    return true;
  }
  const label = (ctx, s, x, y, align, colour) => { ctx.fillStyle = colour; ctx.textAlign = align; ctx.fillText(s, x, y); };

  function drawGrid() {
    const { beats, beat } = shape, unit = beats ? beat : 1;
    const lead = gridSpan / 10 ** Math.floor(Math.log10(gridSpan) + 1e-9), mains = beats || Math.abs(lead - 2) < 0.01 ? 4 : 5, step = gridSpan / mains;
    g.font = font(11.5);
    for (let i = 0; ; i++) {
      const value = (step * i) / 4, x = X(value * unit);
      if (x > R + 0.5) break;
      g.fillStyle = `rgba(255, 255, 255, ${i % 4 ? 0.05 : 0.13})`;
      g.fillRect(x - 0.5, TOP, 1, BOTTOM - TOP);
      if (i % 4) continue;
      const millis = !beats && gridSpan < 0.99, shown = Number((millis ? value * 1000 : value).toFixed(4));
      label(g, i ? `${shown}${beats ? (value > 1 ? ' beats' : ' beat') : millis ? ' ms' : ' s'}` : '0', x, BOTTOM + 26, 'center', AXIS_TEXT);
    }
    g.font = font(14, true);
    label(g, 'L', L - 16, TOP + (BOTTOM - TOP) * 0.25, 'center', DIM);
    label(g, 'R', L - 16, TOP + (BOTTOM - TOP) * 0.75, 'center', DIM);
  }

  function drawRepeats() {
    g.save();
    g.beginPath(); g.rect(L, TOP - 12, PW, BOTTOM - TOP + 24); g.clip();
    const spacing = (PW * Math.min(shape.l, shape.r)) / span, body = clamp(spacing * 0.5, 1.5, 9), fall = [new Path2D(), new Path2D()], begun = [false, false];
    for (const r of repeats) {
      const x = X(r.at), y = Y(r), lit = glow(r);
      if (x > R + 40) continue;
      const inner = r.side ? MID + 2 : MID - 2, top = Math.min(y, inner), height = Math.abs(y - inner);
      const down = g.createLinearGradient(0, y, 0, inner);
      down.addColorStop(0, ink(0.16 + 0.72 * lit)); down.addColorStop(1, ink(0.16 + 0.22 * lit));
      g.fillStyle = down;
      g.fillRect(x - body / 2, top, body, height);
      // Smear blurs a repeat into its neighbours, more with every pass
      const blur = Math.min(spacing * 0.7, shape.p.smear * (6 + 5 * r.count));
      if (blur > 0.5) for (const way of [-1, 1]) {
        const edge = x + (way * body) / 2, side = g.createLinearGradient(edge, 0, edge + way * blur, 0);
        side.addColorStop(0, ink(0.16 + 0.47 * lit)); side.addColorStop(1, ink(0));
        g.fillStyle = side;
        g.fillRect(Math.min(edge, edge + way * blur), top, blur, height);
      }
      if (begun[r.side]) fall[r.side].lineTo(x, y); else fall[r.side].moveTo(x, y);
      begun[r.side] = true;
    }
    g.strokeStyle = ink(0.7); g.lineWidth = 1.5; g.lineCap = 'round'; g.setLineDash([1.5, 4]);
    fall.forEach((path) => g.stroke(path));
    g.restore();
    g.fillStyle = '#a5a7ab';
    g.fillRect(L, MID - 0.5, PW, 1);
    for (const side of [0, 1]) { g.fillStyle = ink(0.45 + 0.55 * bright(side, 0, 3)); g.fillRect(L - 2, side ? MID : MID - HALF, 4, HALF); } // what goes in now
  }

  // Which repeat each point sits on
  function repeatOf(item) {
    const { l, r, ping, lead, p: { feedback: fb } } = shape;
    if (!ping) return item === 'L' ? { at: l, side: 0, level: 1 } : item === 'R' ? { at: r, side: 1, level: 1 } : { at: 2 * l, side: 0, level: fb }; // the left side's second
    if (item === 'feedback') return { at: l + r + (lead ? r : l), side: lead, level: fb * fb }; // the first side's second
    // Linked there is one point for both times, on the first repeat
    const side = on('link') ? lead : item === 'R' ? 1 : 0;
    return side === lead ? { at: lead ? r : l, side, level: 1 } : { at: l + r, side, level: fb };
  }
  const shows = (item) => item !== 'R' || !on('link');
  const pointAt = (item) => { const r = repeatOf(item); return [Math.min(X(r.at), R), Y(r)]; };
  const idOf = (item) => (item === 'feedback' ? 'feedback' : item && (on('sync') ? 'note' : 'time') + item);

  function drawPoints() {
    for (const item of ['feedback', 'R', 'L']) {
      if (!shows(item)) continue;
      const r = repeatOf(item), [x, y] = pointAt(item), main = item !== 'feedback', hot = hover === item || grab === item;
      g.beginPath(); g.arc(x, y, (main ? 8 : 6) + (hot ? 1 : 0), 0, 2 * Math.PI);
      g.fillStyle = hot ? TEXT : DISPLAY; g.fill();
      g.strokeStyle = TEXT; g.lineWidth = 2.2; g.stroke();
      g.font = main ? font(15, true) : font(12.5);
      // Outside the line of falling levels; Feedback moves inside where Time's words are
      const outside = main || r.level < 0.85, away = (r.side === 0) === outside ? -11 : 12, toLeft = x > R - 130;
      const name = item === 'feedback' ? 'Feedback' : item === 'R' ? 'Time R' : on('link') ? 'Time' : 'Time L';
      label(g, `${name}  ${text(idOf(item))}`, x + (toLeft ? -13 : 13), y + away, toLeft ? 'right' : 'left', TEXT);
    }
  }

  // ---------- moving things in the picture ----------
  function hitTest([x, y]) {
    let best = null, nearest = 14;
    for (const item of ['L', 'R', 'feedback']) {
      const [px, py] = pointAt(item), d = Math.hypot(px - x, py - y);
      if (shows(item) && d < nearest) { nearest = d; best = item; }
    }
    return best;
  }
  const local = (e, c, width, height) => { const r = c.getBoundingClientRect(); return [((e.clientX - r.left) * width) / r.width, ((e.clientY - r.top) * height) / r.height]; };
  const at = (e) => local(e, canvas, W, H);
  function setHover(item) {
    if (item === hover) return;
    hover = item;
    box.style.cursor = !item ? 'default' : item === 'feedback' ? 'ns-resize' : 'ew-resize';
    box.title = !item ? VIEW_TIP : item === 'feedback' ? param('feedback').tip : item === 'R' ? RIGHT_TIP : on('link') ? TIME_TIP : LEFT_TIP;
  }
  box.addEventListener('contextmenu', (e) => { const item = hitTest(at(e)); if (item) api.valueEntry(e, indexOf[idOf(item)], sync); });
  box.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    grab = hitTest(at(e));
    if (!grab) return;
    box.setPointerCapture(e.pointerId);
    down = { at: at(e), seconds: grab === 'R' ? shape.r : shape.l, level: repeatOf('feedback').level };
  });
  box.addEventListener('pointermove', (e) => {
    const [x, y] = at(e);
    if (!grab) { setHover(hitTest([x, y])); return; }
    if (grab === 'feedback') {
      const level = Math.max(0, down.level + ((down.at[1] - y) * (repeatOf(grab).side ? -1 : 1)) / HALF);
      set('feedback', Math.round((shape.ping ? Math.sqrt(level) : level) * 100) / 100); // there it is two passes on
    } else {
      const seconds = Math.max(0.001, down.seconds + (span * (x - down.at[0])) / PW);
      if (shape.beats) {
        const off = notes.map((n) => Math.abs(noteSeconds(n, shape.p.bpm) - seconds));
        set(idOf(grab), off.indexOf(Math.min(...off)));
      } else set(idOf(grab), Math.round(seconds * 1000));
    }
    sync();
  });
  const release = (e) => { grab = null; setHover(e ? hitTest(at(e)) : null); };
  box.addEventListener('pointerup', release);
  box.addEventListener('pointercancel', () => release(null));
  box.addEventListener('pointerleave', () => { if (!grab) setHover(null); });
  box.addEventListener('dblclick', (e) => {
    const id = idOf(hitTest(at(e)));
    if (id) { set(id, param(id).default); sync(); }
  });

  // ---------- the range ----------
  const bar = el.querySelector('.pd-range'), barCanvas = bar.querySelector('canvas'), b = barCanvas.getContext('2d');
  const BW = 600, BH = 52, B0 = 74, BLEN = 520, BY = 4, BHEIGHT = 18;
  const BX = (hz) => B0 + (BLEN * Math.log2(clamp(hz, 20, 20000) / 20)) / OCTAVES;
  let barHover = null, barGrab = null, barDown = null;
  function drawRange() {
    if (!fit(barCanvas, b, BW, BH)) return;
    const low = v('rangeLow'), high = v('rangeHigh'), x0 = BX(Math.min(low, high)), x1 = BX(Math.max(low, high)), cy = BY + BHEIGHT / 2;
    b.font = font(12, true);
    label(b, 'Range', 0, cy, 'left', DIM);
    b.fillStyle = DISPLAY; b.beginPath(); b.roundRect(B0, BY, BLEN, BHEIGHT, 2); b.fill();
    const all = barHover === 'both' || barGrab === 'both';
    b.fillStyle = ink(all ? 0.38 : 0.3); b.fillRect(x0, BY, x1 - x0, BHEIGHT);
    for (const id of ['rangeLow', 'rangeHigh']) {
      const hot = all || barHover === id || barGrab === id, w = hot ? 10 : 8;
      b.fillStyle = hot ? '#fff' : TEXT; b.beginPath(); b.roundRect(BX(v(id)) - w / 2, cy - 12, w, 24, 1); b.fill();
    }
    // The values inside the bar; outside where they would not fit
    b.font = font(12);
    const width = x1 - x0, lowIn = width > 130 || x0 < B0 + 66, highIn = width > 130 || x1 > B0 + BLEN - 66, both = lowIn === highIn || width > 66;
    if (both || !lowIn) label(b, text('rangeLow'), lowIn ? x0 + 9 : x0 - 9, cy, lowIn ? 'left' : 'right', TEXT);
    if (both || !highIn) label(b, text('rangeHigh'), highIn ? x1 - 9 : x1 + 9, cy, highIn ? 'right' : 'left', TEXT);
    b.font = font(11);
    for (const hz of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) label(b, hz >= 1000 ? `${hz / 1000}k` : String(hz), BX(hz), BY + BHEIGHT + 14, 'center', AXIS_TEXT);
  }
  const barIds = (item) => (item === 'both' ? ['rangeLow', 'rangeHigh'] : item ? [item] : []);
  function barHit(e) {
    const [x, y] = local(e, barCanvas, BW, BH), xl = BX(v('rangeLow')), xh = BX(v('rangeHigh'));
    if (y > BY + BHEIGHT + 6) return null;
    if (Math.min(Math.abs(x - xl), Math.abs(x - xh)) < 9) return Math.abs(x - xl) < Math.abs(x - xh) ? 'rangeLow' : 'rangeHigh';
    return x > xl && x < xh ? 'both' : null;
  }
  const setBarHover = (item) => { barHover = item; bar.style.cursor = item ? 'ew-resize' : 'default'; };
  bar.addEventListener('contextmenu', (e) => { 
    const ids = barIds(barHit(e)), x = local(e, barCanvas, BW, BH)[0]; // between the ends, the nearer one
    if (ids.length) api.valueEntry(e, indexOf[Math.abs(x - BX(v('rangeLow'))) < Math.abs(x - BX(v('rangeHigh'))) ? ids[0] : ids.at(-1)], sync);
  });
  bar.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    barGrab = barHit(e);
    if (!barGrab) return;
    bar.setPointerCapture(e.pointerId);
    barDown = { x: local(e, barCanvas, BW, BH)[0], low: v('rangeLow'), high: v('rangeHigh') };
  });
  bar.addEventListener('pointermove', (e) => {
    if (!barGrab) { setBarHover(barHit(e)); return; }
    const octaves = (OCTAVES * (local(e, barCanvas, BW, BH)[0] - barDown.x)) / BLEN, { low, high } = barDown;
    if (barGrab === 'rangeLow') set('rangeLow', Math.min(low * 2 ** octaves, v('rangeHigh') / 2)); // at least an octave wide
    else if (barGrab === 'rangeHigh') set('rangeHigh', Math.max(high * 2 ** octaves, v('rangeLow') * 2));
    else {
      const by = clamp(octaves, Math.min(0, Math.log2(20 / low)), Math.max(0, Math.log2(20000 / high))); // both ends together
      set('rangeLow', low * 2 ** by);
      set('rangeHigh', high * 2 ** by);
    }
    sync();
  });
  const barRelease = (e) => { barGrab = null; setBarHover(e ? barHit(e) : null); };
  bar.addEventListener('pointerup', barRelease);
  bar.addEventListener('pointercancel', () => barRelease(null));
  bar.addEventListener('pointerleave', () => { if (!barGrab) setBarHover(null); });
  bar.addEventListener('dblclick', (e) => { for (const id of barIds(barHit(e))) set(id, param(id).default); sync(); });

  // ---------- drawing ----------
  let last = 0, shownValues = '', shownKey = '', shownRange = '', wasLit = true;
  (function frame(now = 0) {
    const dt = clamp((now - last) / 1000, 0, 0.1);
    last = now;
    const current = values.join();
    if (current !== shownValues) { shownValues = current; mark(); } // the knobs change values on their own; the presets' lamps follow
    updateShape();
    if (grab !== 'L' && grab !== 'R') { // the scale rests while a time is held
      const wanted = wantedSpan();
      span = Math.abs(Math.log(wanted / span)) < 0.002 ? wanted : span * (wanted / span) ** (1 - Math.exp(-dt / 0.07));
      gridSpan = shape.beats ? wanted / shape.beat : wanted;
    }
    const lit = repeats.some((r) => glow(r) > 0) || bright(0, 0, 3) > 0 || bright(1, 0, 3) > 0;
    const size = [canvas.clientWidth, devicePixelRatio].join(), key = [current, hover, grab, span, size].join();
    if ((lit || wasLit || key !== shownKey) && fit(canvas, g, W, H)) { drawGrid(); drawRepeats(); drawPoints(); } // nothing sounds and nothing moves: no work
    wasLit = lit;
    shownKey = key;
    const rangeKey = [v('rangeLow'), v('rangeHigh'), barHover, barGrab, size].join();
    if (rangeKey !== shownRange) { shownRange = rangeKey; drawRange(); }
    requestAnimationFrame(frame);
  })();
  sync();

  return (d) => { if (d.input) takeInput(d.input, d.sampleRate); };
}
