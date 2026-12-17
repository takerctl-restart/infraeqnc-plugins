// FineTune's window for the demo: the same layout and behaviour as the VST3 editor
// (plugins/FineTune/Source/PluginEditor.cpp). Mounted by demo.js through manifest.json "ui".

const DIVISIONS = [12, 17, 19, 22, 24, 31, 41, 53, 72]; // quick picks; the Division field takes any of 1..96
const TIPS = {
  ref: '曲の基準にしたい A4 の高さです。440 Hz から離れたぶんだけ、音全体をずらします',
  steps: '選んだ分割数で、何段ずらすかです（12 なら半音の数）',
  fine: 'セント単位の微調整です',
  division: 'よく使う分割数です。1 オクターブを何等分するかを選びます。24 は四分音。切り替えると、今に近い高さの段に置き直します',
  divisionField: '1 オクターブを何等分するかです。1〜96 の好きな数にできます。ドラッグで変え、クリックで打ち込めます。切り替えると、今に近い高さの段に置き直します',
  octave: '音程の目盛りです。白い線が半音、色の線が選んだ分割の段。ドラッグで段を選びます。下のバーかホイールで上下 2 オクターブまで動かせます。ダブルクリックで 0 に戻ります',
  fineBar: 'いちばん近い半音からのずれ（セント）です。ドラッグで微調整、Shift で細かく動きます。ダブルクリックで 0 に戻ります',
};

export function mount(api) {
  const { el, params, values, indexOf, setValue, format, withTypeHint } = api;
  const I = { ref: indexOf.ref, division: indexOf.division, steps: indexOf.steps, fine: indexOf.fine };
  const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
  const css = getComputedStyle(document.documentElement);
  const col = (n) => css.getPropertyValue(n).trim();

  const current = () => ({
    ref: values[I.ref], division: Math.round(values[I.division]), steps: Math.round(values[I.steps]), fine: values[I.fine],
  });
  const refCents = (hz) => 1200 * Math.log2(hz / 440);
  const totalCents = (p) => clamp(refCents(p.ref) + (p.steps * 1200) / p.division + p.fine, -2400, 2400);
  const signed = (v, d) => { if (Math.abs(v) < 0.5 * 10 ** -d) v = 0; return (v > 0 ? '+' : v < 0 ? '−' : '') + Math.abs(v).toFixed(d); };

  el.classList.add('ft');
  el.innerHTML = `${api.header()}
    <div class="ft-top">
      <div class="ft-readout"><div class="ft-cents"></div><div class="ft-hz"></div></div>
      <div class="ft-fields"></div>
    </div>
    <div class="ft-divrow"><div class="ft-seg" role="radiogroup" aria-label="Division" title="${TIPS.division}"></div></div>
    <div class="ft-ruler ft-octave" title="${TIPS.octave}" role="slider" tabindex="0" aria-label="Steps"><canvas></canvas></div>
    <div class="ft-ruler ft-fine" title="${TIPS.fineBar}" role="slider" tabindex="0" aria-label="Fine"><canvas></canvas></div>
    <div class="ft-latency"></div>`;

  // ---------- division: changing it keeps the pitch ----------
  // Steps moves to the nearest step of the new division, counted from where the change began (anchor),
  // so dragging through divisions does not pile up rounding. Same rule as FineTuneEditor::setDivision.
  const anchorNow = () => { const p = current(); return { division: p.division, steps: p.steps }; };
  function setDivision(to, anchor) {
    to = clamp(Math.round(to), params[I.division].min, params[I.division].max);
    setValue(I.division, to);
    setValue(I.steps, clamp(Math.round((anchor.steps * to) / anchor.division), -2 * to, 2 * to));
  }

  // ---------- number fields: drag sideways, click to type, double-click resets ----------
  const fields = [['ref', 'A4', 800], ['steps', 'Steps', 1200], ['fine', 'Fine', 400], ['division', 'Division', 1200]].map(([id, name, px]) => {
    const i = I[id], p = params[i];
    const isDivision = id === 'division';
    const f = document.createElement('div');
    f.className = `ft-field ft-field-${id}`;
    f.title = isDivision ? TIPS.divisionField : withTypeHint(TIPS[id]);
    const startTyping = () => { input.hidden = false; input.value = ''; input.placeholder = valueEl.textContent; valueEl.hidden = true; input.focus(); };
    // The Division field types in place, so its rule (keep the pitch) applies to typed values too
    f.addEventListener('contextmenu', (e) => { if (isDivision) { e.preventDefault(); startTyping(); } else api.valueEntry(e, i, refresh); });
    f.startTyping = () => startTyping();
    f.tabIndex = 0;
    f.setAttribute('role', 'slider');
    f.setAttribute('aria-label', name);
    f.innerHTML = `<span class="ft-field-name">${name}</span><span class="ft-field-value"></span><input class="ft-field-input" type="text" inputmode="decimal" hidden>`;
    const valueEl = f.querySelector('.ft-field-value'), input = f.querySelector('input');
    const norm = () => (values[i] - p.min) / (p.max - p.min);
    const set = (v) => {
      if (isDivision) setDivision(v, drag ? drag.anchor : anchorNow());
      else setValue(i, p.type === 'int' ? Math.round(clamp(v, p.min, p.max)) : clamp(v, p.min, p.max));
      refresh();
    };
    let drag = null;
    f.addEventListener('pointerdown', (e) => {
      if (e.target === input || e.button !== 0) return;
      f.setPointerCapture(e.pointerId);
      drag = { x: e.clientX, n: norm(), moved: false, anchor: anchorNow() };
    });
    f.addEventListener('pointermove', (e) => {
      if (!drag) return;
      const dx = e.clientX - drag.x;
      if (Math.abs(dx) > 2) drag.moved = true;
      if (drag.moved) set(p.min + clamp(drag.n + dx / (px * (e.shiftKey ? 4 : 1)), 0, 1) * (p.max - p.min));
    });
    let moved = false;
    f.addEventListener('pointerup', () => { if (drag) { moved = drag.moved; drag = null; } });
    f.addEventListener('click', (e) => { // a click without a drag opens the field for typing
      if (e.target === input || moved || e.detail !== 1) return;
      startTyping();
    });
    f.addEventListener('dblclick', () => { input.hidden = true; valueEl.hidden = false; set(p.default); });
    const commit = (ok) => {
      if (input.hidden) return;
      const v = api.valueFromText(p, input.value);
      input.hidden = true; valueEl.hidden = false;
      if (ok && Number.isFinite(v)) set(v);
    };
    input.addEventListener('keydown', (e) => { if (e.key === 'Enter') commit(true); else if (e.key === 'Escape') commit(false); });
    input.addEventListener('blur', () => commit(true));
    f.addEventListener('keydown', (e) => {
      if (e.target === input) return;
      const step = p.type === 'int' ? 1 : (p.max - p.min) / (e.shiftKey ? 2000 : 200);
      const k = { ArrowUp: step, ArrowRight: step, ArrowDown: -step, ArrowLeft: -step }[e.key];
      if (k) { e.preventDefault(); set(values[i] + k); }
    });
    el.querySelector(isDivision ? '.ft-divrow' : '.ft-fields').append(f);
    return () => {
      valueEl.textContent = format(p, values[i]);
      f.setAttribute('aria-valuenow', String(values[i]));
      f.setAttribute('aria-valuetext', valueEl.textContent);
    };
  });

  // ---------- division quick picks: the one equal to the division is lit ----------
  const seg = el.querySelector('.ft-seg');
  seg.addEventListener('contextmenu', (e) => { e.preventDefault(); el.querySelector('.ft-field-division').startTyping(); });
  const segButtons = DIVISIONS.map((d) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.textContent = d;
    b.setAttribute('role', 'radio');
    b.addEventListener('click', () => {
      if (current().division === d) return;
      setDivision(d, anchorNow());
      refresh();
    });
    seg.append(b);
    return b;
  });

  // ---------- rulers ----------
  function canvasOf(box) {
    const c = box.querySelector('canvas'), g = c.getContext('2d');
    return () => {
      const dpr = devicePixelRatio || 1, w = c.clientWidth, h = c.clientHeight;
      if (c.width !== Math.round(w * dpr) || c.height !== Math.round(h * dpr)) { c.width = Math.round(w * dpr); c.height = Math.round(h * dpr); }
      g.setTransform(dpr, 0, 0, dpr, 0, 0);
      g.clearRect(0, 0, w, h);
      return { g, w, h };
    };
  }
  function marker(g, x, top, bottom) {
    g.fillStyle = col('--ix-lamp-on');
    g.fillRect(x - 1, top, 2, bottom - top);
    g.beginPath(); g.moveTo(x - 6, top - 1); g.lineTo(x + 6, top - 1); g.lineTo(x, top + 8); g.closePath(); g.fill();
  }

  // One octave in view on ±2 octaves, scrolled with the bar underneath or the wheel. Starts centred on 0 and
  // follows the marker when the shift moves out of view (only when it moves, so a look elsewhere is left alone).
  const octBox = el.querySelector('.ft-octave'), octCanvas = octBox.querySelector('canvas'), octPrep = canvasOf(octBox);
  const SPAN = 1200, LO = -2400, HI = 2400, BAR = 14;
  let viewStart = -600, lastTotal = null;
  const octScale = (w, h) => ({ x: 18, y: 14, w: w - 36, h: h - 14 - 24 - BAR });
  const barRect = (w, h) => ({ x: 18, y: h - BAR, w: w - 36, h: BAR - 6 });
  const thumbRect = (w, h) => {
    const t = barRect(w, h), tw = t.w * (SPAN / (HI - LO));
    return { x: t.x + (t.w - tw) * ((viewStart - LO) / (HI - LO - SPAN)), y: t.y, w: tw, h: t.h };
  };
  const scrollTo = (start) => { viewStart = clamp(start, LO, HI - SPAN); drawOctave(); };
  const signedInt = (v) => (v === 0 ? '0' : `${v > 0 ? '+' : '−'}${Math.abs(v)}`);
  function follow() {
    const total = totalCents(current());
    if (total === lastTotal) return;
    lastTotal = total;
    if (total < viewStart + 25 || total > viewStart + SPAN - 25) viewStart = clamp(total - SPAN / 2, LO, HI - SPAN);
  }
  function drawOctave() {
    const { g, w, h } = octPrep();
    const s = octScale(w, h), p = current(), total = totalCents(p);
    const xOf = (c) => s.x + ((c - viewStart) / SPAN) * s.w;
    if (p.division !== 12) {
      g.fillStyle = col('--ix-lamp-on'); g.globalAlpha = 0.55;
      const stepC = 1200 / p.division;
      for (let j = Math.ceil(viewStart / stepC); j * stepC <= viewStart + SPAN + 1e-6; j++) g.fillRect(xOf(j * stepC) - 0.75, s.y + s.h * 0.58, 1.5, s.h * 0.42);
      g.globalAlpha = 1;
    }
    g.textBaseline = 'middle';
    for (let k = Math.ceil(viewStart / 100); k * 100 <= viewStart + SPAN + 1e-6; k++) {
      const x = xOf(100 * k), oct = k % 12 === 0;
      g.fillStyle = oct ? 'rgba(230,229,225,0.7)' : '#5b5f66';
      g.fillRect(x - (oct ? 1 : 0.5), s.y, oct ? 2 : 1, s.h);
      g.fillStyle = col('--ix-dim'); g.font = '11.5px system-ui, sans-serif'; g.textAlign = 'center';
      g.fillText(signedInt(k), x, s.y + s.h + 12);
      if (oct && k !== 0) {
        g.fillStyle = 'rgba(230,229,225,0.8)'; g.font = 'bold 11.5px system-ui, sans-serif'; g.textAlign = 'left';
        g.fillText(`${signedInt(k / 12)} oct`, x + 4, s.y + 7);
      }
    }
    if (total >= viewStart && total <= viewStart + SPAN) marker(g, xOf(total), s.y - 6, s.y + s.h);
    else { // an arrow at the edge points to where the shift is
      const right = total > viewStart + SPAN, x = right ? s.x + s.w - 2 : s.x + 2, y = s.y + s.h / 2, d = right ? -10 : 10;
      g.fillStyle = col('--ix-lamp-on');
      g.beginPath(); g.moveTo(x, y); g.lineTo(x + d, y - 7); g.lineTo(x + d, y + 7); g.closePath(); g.fill();
    }
    const t = barRect(w, h), th = thumbRect(w, h);
    g.fillStyle = col('--ix-face-line'); g.fillRect(t.x, t.y, t.w, t.h);
    g.fillStyle = barDrag ? 'rgba(155,157,161,0.9)' : 'rgba(155,157,161,0.6)'; g.fillRect(th.x, th.y, th.w, th.h);
    g.fillStyle = col('--ix-lamp-on'); g.fillRect(t.x + t.w * ((total - LO) / (HI - LO)) - 1, t.y - 2, 2, t.h + 4);
    octBox.setAttribute('aria-valuenow', String(p.steps));
  }
  const octLocal = (e) => { const r = octCanvas.getBoundingClientRect(); return { x: e.clientX - r.left, y: e.clientY - r.top, w: r.width, h: r.height }; };
  function octFromX(pt) {
    const s = octScale(pt.w, pt.h), p = current();
    const stepC = 1200 / p.division, refFine = refCents(p.ref) + p.fine;
    const cents = viewStart + clamp((pt.x - s.x) / s.w, 0, 1) * SPAN;
    setValue(I.steps, clamp(Math.round((cents - refFine) / stepC), -2 * p.division, 2 * p.division));
    lastTotal = totalCents(current()); // moved by hand: no following
    refresh();
  }
  let octDrag = false, barDrag = null;
  octBox.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    octBox.setPointerCapture(e.pointerId);
    const pt = octLocal(e), t = barRect(pt.w, pt.h);
    if (pt.y >= t.y - 6) { // the scroll bar: drag the thumb, or click the track to centre the view there
      const th = thumbRect(pt.w, pt.h);
      if (pt.x < th.x || pt.x > th.x + th.w) scrollTo(LO + ((pt.x - t.x) / t.w) * (HI - LO) - SPAN / 2);
      barDrag = { x: pt.x, start: viewStart };
      drawOctave();
      return;
    }
    octDrag = true;
    octFromX(pt);
  });
  octBox.addEventListener('pointermove', (e) => {
    const pt = octLocal(e);
    if (barDrag) scrollTo(barDrag.start + ((pt.x - barDrag.x) / barRect(pt.w, pt.h).w) * (HI - LO));
    else if (octDrag) octFromX(pt);
  });
  octBox.addEventListener('pointerup', () => { octDrag = false; if (barDrag) { barDrag = null; drawOctave(); } });
  octBox.addEventListener('dblclick', (e) => {
    const pt = octLocal(e);
    if (pt.y >= barRect(pt.w, pt.h).y - 6) { scrollTo(-SPAN / 2); return; }
    setValue(I.steps, 0); refresh();
  });
  octBox.addEventListener('wheel', (e) => {
    e.preventDefault();
    const d = Math.abs(e.deltaX) > Math.abs(e.deltaY) ? e.deltaX : e.deltaY;
    scrollTo(viewStart + Math.sign(d) * 100);
  }, { passive: false });
  octBox.addEventListener('contextmenu', (e) => api.valueEntry(e, I.steps, refresh));
  octBox.addEventListener('keydown', (e) => {
    const k = { ArrowRight: 1, ArrowUp: 1, ArrowLeft: -1, ArrowDown: -1 }[e.key];
    if (k) { e.preventDefault(); const p = current(); setValue(I.steps, clamp(p.steps + k, -2 * p.division, 2 * p.division)); refresh(); }
  });

  const fineBox = el.querySelector('.ft-fine'), fineCanvas = fineBox.querySelector('canvas'), finePrep = canvasOf(fineBox);
  const fineScale = (w, h) => ({ x: 18, y: 12, w: w - 36, h: h - 12 - 22 });
  function drawFine() {
    const { g, w, h } = finePrep();
    const s = fineScale(w, h), cx = s.x + s.w / 2;
    const xOf = (c) => cx + (c / 100) * s.w;
    g.font = '11.5px system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
    for (let c = -50; c <= 50; c += 5) {
      const zero = c === 0, major = c % 25 === 0;
      const th = zero ? s.h : major ? s.h * 0.6 : c % 10 === 0 ? s.h * 0.35 : s.h * 0.2;
      g.fillStyle = zero ? col('--ix-dim') : '#5b5f66';
      g.fillRect(xOf(c) - (zero ? 1 : 0.5), s.y + s.h - th, zero ? 2 : 1, th);
      if (major) { g.fillStyle = col('--ix-dim'); g.fillText(c === 0 ? '0' : `${c > 0 ? '+' : '−'}${Math.abs(c)}`, xOf(c), s.y + s.h + 11); }
    }
    const total = totalCents(current());
    marker(g, xOf(total - Math.round(total / 100) * 100), s.y - 6, s.y + s.h);
    fineBox.setAttribute('aria-valuenow', String(values[I.fine]));
  }
  let fineDrag = null;
  fineBox.addEventListener('contextmenu', (e) => api.valueEntry(e, I.fine, refresh));
  fineBox.addEventListener('pointerdown', (e) => { if (e.button !== 0) return; fineBox.setPointerCapture(e.pointerId); fineDrag = { x: e.clientX, v: values[I.fine] }; });
  fineBox.addEventListener('pointermove', (e) => {
    if (!fineDrag) return;
    const r = fineCanvas.getBoundingClientRect(), perPx = (100 / fineScale(r.width, r.height).w) * (e.shiftKey ? 0.2 : 1);
    setValue(I.fine, clamp(fineDrag.v + (e.clientX - fineDrag.x) * perPx, -100, 100));
    refresh();
  });
  fineBox.addEventListener('pointerup', () => { fineDrag = null; });
  fineBox.addEventListener('dblclick', () => { setValue(I.fine, 0); refresh(); });
  fineBox.addEventListener('keydown', (e) => {
    const k = { ArrowRight: 1, ArrowUp: 1, ArrowLeft: -1, ArrowDown: -1 }[e.key];
    if (k) { e.preventDefault(); setValue(I.fine, clamp(values[I.fine] + k * (e.shiftKey ? 0.1 : 1), -100, 100)); refresh(); }
  });

  // ---------- readout ----------
  function refresh() {
    const p = current(), total = totalCents(p);
    el.querySelector('.ft-cents').textContent = `${signed(total, 2)} ¢`;
    el.querySelector('.ft-hz').textContent = `A4 440 Hz → ${(440 * 2 ** (total / 1200)).toFixed(2)} Hz`;
    fields.forEach((r) => r());
    segButtons.forEach((b, k) => b.setAttribute('aria-checked', String(DIVISIONS[k] === current().division)));
    follow();
    drawOctave();
    drawFine();
  }
  new ResizeObserver(refresh).observe(el);
  refresh();

  const latencyEl = el.querySelector('.ft-latency');
  return (d) => {
    if (d.latency != null) latencyEl.textContent = `Latency ${Math.round((d.latency * 1000) / d.sampleRate)} ms`;
  };
}
