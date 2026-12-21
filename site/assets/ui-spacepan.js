// SpacePan's window for the demo: the same layout and behaviour as the VST3 editor
// (plugins/SpacePan/Source/PluginEditor.cpp). Mounted by demo.js through manifest.json "ui".
//
// The room view is a control too, as in the editor:
//   Free:   the source is point A and moves anywhere in front.
//   Circle: the arc from A to B; pulling the arc scales both distances, the source moves along it (Position).
//   Line:   the straight line from A to B; pulling the line moves it, the source moves along it (Position).
// A and B move on their own in Circle and Line. The room's corner sets Room Size.

const ROOM_TIP = '耳と音源の位置関係のイメージです';
const EAR_TIP = '部屋の中の、聴く人の位置です';
const EAR_MODE_TIPS = ['音源も耳と一緒に動きます。変わるのは部屋の響きだけです', '音源は部屋に止まり、耳だけが動きます'];
const CORNER_TIP = '部屋の大きさを変えます';
const PATH_TIPS = ['音源を好きな位置に置きます', '耳を中心に、A から B まで回り込みます', 'A から B まで、まっすぐ進みます'];
const PATH_ORDER = [1, 0, 2]; // buttons in the order shown: Circle, Free, Line
const SNAP_TIP = '点を背景の目盛りにそろえます';
const MAX_SPREAD_DEG = 45; // space::kMaxSpreadDeg
const MIN_DIST = 0.3, MAX_DIST = 20; // space::kMinDistance, kMaxDistance
const RAD = Math.PI / 180;

// space::Room::fromSize and Room::rt60
// earX, earY: where the ear sits, as shares of the width (from the left wall) and the length (from the back)
const EAR_X = 0.5, EAR_Y = 0.4, EAR_MIN = 0.05, EAR_MAX = 0.95; // space::Room::kDefaultEar*, kMinEar, kMaxEar
function roomFor(size, earX = EAR_X, earY = EAR_Y) {
  const r = { width: size, length: size * 1.3, height: Math.min(12, Math.max(2.5, size * 0.35)) };
  r.refX = r.width * EAR_X; // the point a path kept in the room is drawn around
  r.refY = r.length * EAR_Y;
  r.listenerX = r.width * Math.min(EAR_MAX, Math.max(EAR_MIN, earX));
  r.listenerY = r.length * Math.min(EAR_MAX, Math.max(EAR_MIN, earY));
  return r;
}
function rt60(r, absorption, decay) {
  const volume = r.width * r.length * r.height;
  const surface = 2 * (r.width * r.length + r.width * r.height + r.length * r.height);
  return Math.min(20, Math.max(0.1, (0.161 * volume) / (surface * Math.max(0.01, absorption)) * decay));
}

const clamp = (x, lo, hi) => Math.min(hi, Math.max(lo, x));
const toXY = (p) => ({ x: p.dist * Math.sin(p.az * RAD), y: p.dist * Math.cos(p.az * RAD) });
// Only the front half exists: a point behind the listener lands on the side
const fromXY = (m) => {
  const y = Math.max(0, m.y);
  return { az: clamp(Math.atan2(m.x, y) / RAD, -90, 90), dist: clamp(Math.hypot(m.x, y), MIN_DIST, MAX_DIST) };
};

// space::pointOnPath
function pointOnPath(mode, a, b, position) {
  const t = clamp(position, 0, 1);
  if (mode === 0) return a;
  if (mode === 1) return { az: a.az + t * (b.az - a.az), dist: a.dist + t * (b.dist - a.dist) };
  const pa = toXY(a), pb = toXY(b);
  const x = pa.x + t * (pb.x - pa.x), y = Math.max(0, pa.y + t * (pb.y - pa.y));
  const d = Math.hypot(x, y);
  if (d < 1e-9) return { az: 0, dist: MIN_DIST };
  return { az: clamp(Math.atan2(x, y) / RAD, -90, 90), dist: clamp(d, MIN_DIST, MAX_DIST) };
}

export function mount(api) {
  const { el, manifest, params, values, indexOf, setValue, makeKnob } = api;
  const v = (id) => values[indexOf[id]];
  const set = (id, x) => { const p = params[indexOf[id]]; setValue(indexOf[id], clamp(x, p.min, p.max)); };
  const css = getComputedStyle(document.documentElement);
  const col = (n) => css.getPropertyValue(n).trim();

  el.classList.add('sp');
  el.innerHTML = `${api.header()}<div class="ix-body"><div class="sp-left">
      <div class="sp-room" role="application" tabindex="0" aria-label="部屋の図" title="${ROOM_TIP}"><canvas></canvas></div>
      <div class="sp-under"><div class="sp-paths" role="radiogroup" aria-label="Path"></div>
        <div class="sp-ears" role="radiogroup" aria-label="Path With Ear"></div>
        <button class="lamp sp-snap" type="button" aria-pressed="true" title="${SNAP_TIP}">Snap</button></div>
    </div><div class="sp-sections"></div></div>`;

  const body = el.querySelector('.sp-sections');
  for (const def of manifest.layout.sections) {
    let sec;
    if (def.toggle) {
      // A section with a switch for its title (Doppler), as in the VST3 editor
      sec = api.makeSection(def);
      sec.sync();
    } else {
      sec = document.createElement('section');
      sec.className = 'section';
      sec.innerHTML = `<h3 class="sec-title">${def.label}</h3><div class="knobs"></div>`;
      def.knobs.forEach((id) => sec.querySelector('.knobs').append(makeKnob(id)));
    }
    body.append(sec);
  }
  const knobFor = (id) => [...el.querySelectorAll('.knob')].find((k) => k.querySelector('.knob-label').textContent === params[indexOf[id]].name);
  const refreshKnobs = () => ['position', 'roomSize'].forEach((id) => knobFor(id)?.render());

  // ---------- room view ----------
  const box = el.querySelector('.sp-room'), canvas = box.querySelector('canvas'), g = canvas.getContext('2d');
  let stereo = 0, grab = null, frozen = null, down = null;
  const mode = () => Math.round(v('path'));
  const pointA = () => ({ az: v('azimuth'), dist: v('distance') });
  const pointB = () => ({ az: v('bAzimuth'), dist: v('bDistance') });
  const roomNow = () => roomFor(v('roomSize'), v('earX'), v('earY'));
  const inRoom = () => v('earMode') > 0.5;
  // Metres from the ear to the point the path is drawn around (0 while the path moves with the ear)
  const offset = () => { if (!inRoom()) return { x: 0, y: 0 }; const r = roomNow(); return { x: r.refX - r.listenerX, y: r.refY - r.listenerY }; };
  const toEar = (p) => { const m = toXY(p), o = offset(); return { x: m.x + o.x, y: m.y + o.y }; };
  const fromEar = (m) => { const o = offset(); return fromXY({ x: m.x - o.x, y: m.y - o.y }); };

  // ---------- path buttons and Snap ----------
  const pathBox = el.querySelector('.sp-paths');
  const pathParam = params[indexOf.path];
  const pathButtons = PATH_ORDER.map((choice) => {
    const b = document.createElement('button');
    b.className = 'lamp';
    b.type = 'button';
    b.setAttribute('role', 'radio');
    b.textContent = pathParam.options[choice];
    b.title = PATH_TIPS[choice];
    b.addEventListener('click', () => { set('path', choice); syncPath(); });
    pathBox.append(b);
    return b;
  });
  function syncPath() {
    pathButtons.forEach((b, i) => {
      const on = PATH_ORDER[i] === mode();
      b.setAttribute('aria-pressed', String(on));
      b.setAttribute('aria-checked', String(on));
    });
    // Free has no path, so Position reads as inactive there
    const k = knobFor('position');
    if (k) k.style.opacity = mode() === 0 ? '0.45' : '';
    draw();
  }
  // With Ear / In Room, just left of Snap
  const earParam = params[indexOf.earMode];
  const earButtons = [0, 1].map((i) => {
    const b = document.createElement('button');
    b.className = 'lamp';
    b.type = 'button';
    b.setAttribute('role', 'radio');
    b.textContent = earParam.options[i];
    b.title = EAR_MODE_TIPS[i];
    b.addEventListener('click', () => { set('earMode', i); syncEar(); });
    el.querySelector('.sp-ears').append(b);
    return b;
  });
  function syncEar() {
    earButtons.forEach((b, i) => {
      const on = Math.round(v('earMode')) === i;
      b.setAttribute('aria-pressed', String(on));
      b.setAttribute('aria-checked', String(on));
    });
    draw();
  }
  let snap = true; // on until turned off, as in the VST3
  const snapBtn = el.querySelector('.sp-snap');
  snapBtn.addEventListener('click', () => { snap = !snap; snapBtn.setAttribute('aria-pressed', String(snap)); });

  // Listener-centred metres: x to the right, y to the front. Fits the room and the path.
  function fitFrame() {
    const w = canvas.clientWidth, h = canvas.clientHeight;
    const room = roomNow();
    let x0 = -room.listenerX, x1 = room.width - room.listenerX, y0 = -room.listenerY, y1 = room.length - room.listenerY;
    const add = (m) => { x0 = Math.min(x0, m.x); x1 = Math.max(x1, m.x); y0 = Math.min(y0, m.y); y1 = Math.max(y1, m.y); };
    for (let i = 0; i <= 16; i++) add(toEar(pointOnPath(mode(), pointA(), pointB(), i / 16)));
    if (mode() !== 0) add(toEar(pointB()));
    x0 -= 0.6; x1 += 0.6; y0 -= 0.6; y1 += 0.6;
    const area = { x: 16, y: 26, w: w - 32, h: h - 26 - 36 };
    const scale = Math.min(area.w / (x1 - x0), area.h / (y1 - y0));
    const cx = area.x + area.w / 2, cy = area.y + area.h / 2;
    return { scale, hx: cx - ((x0 + x1) / 2) * scale, hy: cy + ((y0 + y1) / 2) * scale };
  }
  function frame() {
    if (!grab) return fitFrame();
    if (grab !== 'ear') return frozen;
    // While the ear is dragged the room holds still and the ear follows the pointer
    const r = roomNow();
    return { ...frozen, hx: frozen.hx + (r.listenerX - down.ear.x) * frozen.scale, hy: frozen.hy - (r.listenerY - down.ear.y) * frozen.scale };
  }
  const toScreen = (f, m) => [f.hx + m.x * f.scale, f.hy - m.y * f.scale];
  const toMetres = (f, sx, sy) => ({ x: (sx - f.hx) / f.scale, y: (f.hy - sy) / f.scale });
  const gridStep = (f) => [0.25, 0.5, 1, 2, 5].find((s) => s * f.scale >= 18) ?? 10;
  const cornerXY = () => { const r = roomNow(); return { x: r.width - r.listenerX, y: r.length - r.listenerY }; };

  function snapped(p, f) {
    if (!snap) return p;
    const s = gridStep(f);
    if (mode() === 1) return { az: clamp(15 * Math.round(p.az / 15), -90, 90), dist: clamp(Math.max(s, s * Math.round(p.dist / s)), MIN_DIST, MAX_DIST) };
    const m = toXY(p);
    return fromXY({ x: s * Math.round(m.x / s), y: s * Math.round(m.y / s) });
  }
  function nearestPosition(m) {
    let best = 0, bestD = Infinity;
    for (let i = 0; i <= 400; i++) {
      const q = toEar(pointOnPath(mode(), pointA(), pointB(), i / 400));
      const d = Math.hypot(q.x - m.x, q.y - m.y);
      if (d < bestD) { bestD = d; best = i / 400; }
    }
    return best;
  }
  function hitTest(sx, sy, f) {
    const near = (m, r) => { const [x, y] = toScreen(f, m); return Math.hypot(x - sx, y - sy) < r; };
    if (near(cornerXY(), 9)) return 'corner';
    if (mode() !== 0) {
      if (near(toEar(pointA()), 9)) return 'a';
      if (near(toEar(pointB()), 9)) return 'b';
    }
    if (near(toXY(heard()), 11)) return 'source';
    if (near({ x: 0, y: 0 }, 10)) return 'ear';
    if (mode() !== 0 && near(toEar(pointOnPath(mode(), pointA(), pointB(), nearestPosition(toMetres(f, sx, sy)))), 6))
      return mode() === 1 ? 'arc' : 'line';
    return 'source'; // elsewhere: the source comes to the pointer
  }
  // space::seenFromEar: where the ear hears the source (a point behind the ear lands on its side)
  const heard = () => fromEar(toEar(pointOnPath(mode(), pointA(), pointB(), v('position'))));
  const setPoint = (az, dist, p) => { set(az, Math.round(p.az * 10) / 10); set(dist, Math.round(p.dist * 100) / 100); };

  function dragTo(sx, sy) {
    const f = frozen, m = toMetres(f, sx, sy);
    if (grab === 'source') {
      if (mode() === 0) setPoint('azimuth', 'distance', snapped(fromEar(m), f));
      else set('position', nearestPosition(m));
    } else if (grab === 'a') setPoint('azimuth', 'distance', snapped(fromEar(m), f));
    else if (grab === 'b') setPoint('bAzimuth', 'bDistance', snapped(fromEar(m), f));
    else if (grab === 'arc') {
      // Both distances scale together, so the arc keeps its shape (about the point the path is drawn around)
      const o = offset();
      let ratio = Math.max(Math.hypot(m.x - o.x, m.y - o.y), 0.05) / Math.max(Math.hypot(down.at.x - o.x, down.at.y - o.y), 0.05);
      if (snap) { const s = gridStep(f); ratio = Math.max(s, s * Math.round((down.a.dist * ratio) / s)) / down.a.dist; }
      ratio = clamp(ratio, MIN_DIST / Math.min(down.a.dist, down.b.dist), MAX_DIST / Math.max(down.a.dist, down.b.dist));
      set('distance', down.a.dist * ratio);
      set('bDistance', down.b.dist * ratio);
    } else if (grab === 'line') {
      // The line moves as a whole, never behind the listener
      let dx = m.x - down.at.x, dy = m.y - down.at.y;
      if (snap) { const s = gridStep(f); dx = s * Math.round(dx / s); dy = s * Math.round(dy / s); }
      const pa = toXY(down.a), pb = toXY(down.b);
      dy = Math.max(dy, -Math.min(pa.y, pb.y));
      setPoint('azimuth', 'distance', fromXY({ x: pa.x + dx, y: pa.y + dy }));
      setPoint('bAzimuth', 'bDistance', fromXY({ x: pb.x + dx, y: pb.y + dy }));
    } else if (grab === 'corner') {
      set('roomSize', (down.room * Math.hypot(m.x, m.y)) / down.cornerDist);
    } else if (grab === 'ear') {
      // In the room's metres; Snap puts the ear on the lines through the reference point
      const r = roomNow();
      let x = down.ear.x + m.x - down.at.x, y = down.ear.y + m.y - down.at.y;
      if (snap) { const s = gridStep(f); x = r.refX + s * Math.round((x - r.refX) / s); y = r.refY + s * Math.round((y - r.refY) / s); }
      set('earX', x / r.width);
      set('earY', y / r.length);
    }
    refreshKnobs();
    draw();
  }

  function draw() {
    const dpr = devicePixelRatio || 1;
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (!w || !h) return;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr);
    }
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    const f = frame(), room = roomNow(), md = mode();
    const o = offset();
    const [ox, oy] = toScreen(f, o); // what the path is drawn around: the ear, or the room's reference point
    const lamp = col('--ix-lamp-on'), text = col('--ix-text'), dim = col('--ix-dim'), display = col('--ix-display');

    // Grid, centred on the listener: rings and 15° rays for Circle, squares otherwise
    const step = gridStep(f);
    g.strokeStyle = col('--ix-grid'); g.lineWidth = 1;
    g.beginPath();
    if (md === 1) {
      const far = w + h;
      for (let r = step; r * f.scale < far; r += step) { g.moveTo(ox - r * f.scale, oy); g.arc(ox, oy, r * f.scale, Math.PI, 2 * Math.PI); }
      for (let deg = -90; deg <= 90; deg += 15) { g.moveTo(ox, oy); g.lineTo(ox + Math.sin(deg * RAD) * far, oy - Math.cos(deg * RAD) * far); }
    } else {
      // Lines through the point the path is drawn around, so Snap lands on them
      const lo = toMetres(f, 0, h), hi = toMetres(f, w, 0);
      for (let x = o.x + step * Math.floor((lo.x - o.x) / step); x <= hi.x; x += step) { const sx = Math.round(f.hx + x * f.scale) + 0.5; g.moveTo(sx, 0); g.lineTo(sx, h); }
      for (let y = o.y + step * Math.floor((lo.y - o.y) / step); y <= hi.y; y += step) { const sy = Math.round(f.hy - y * f.scale) + 0.5; g.moveTo(0, sy); g.lineTo(w, sy); }
    }
    g.stroke();
    // Behind the listener: the source cannot go there
    g.globalAlpha = 0.7; g.fillStyle = display; g.fillRect(0, f.hy, w, h - f.hy); g.globalAlpha = 1;

    // Room and its corner handle
    const [rx0, ry1] = toScreen(f, { x: -room.listenerX, y: -room.listenerY });
    const [cx, cy] = toScreen(f, cornerXY());
    g.strokeStyle = dim; g.lineWidth = 1.5;
    g.strokeRect(rx0, cy, cx - rx0, ry1 - cy);
    g.fillStyle = display; g.fillRect(cx - 5.5, cy - 5.5, 11, 11);
    g.strokeStyle = grab === 'corner' ? lamp : text; g.strokeRect(cx - 5.5, cy - 5.5, 11, 11);
    g.fillStyle = dim; g.font = '12px system-ui, sans-serif'; g.textAlign = 'right'; g.textBaseline = 'bottom';
    g.fillText(`${room.width.toFixed(1)} × ${room.length.toFixed(1)} m`, cx + 5.5, cy - 8);

    // The point a path kept in the room is drawn around
    if (inRoom()) {
      g.strokeStyle = dim; g.lineWidth = 1.5;
      g.beginPath(); g.moveTo(ox - 6, oy); g.lineTo(ox + 6, oy); g.moveTo(ox, oy - 6); g.lineTo(ox, oy + 6); g.stroke();
    }

    // Listener, facing up
    g.fillStyle = grab === 'ear' ? lamp : text;
    g.beginPath(); g.arc(f.hx, f.hy, 7, 0, 2 * Math.PI); g.fill();
    g.beginPath(); g.moveTo(f.hx - 3.5, f.hy - 7.5); g.lineTo(f.hx, f.hy - 13); g.lineTo(f.hx + 3.5, f.hy - 7.5); g.fill();

    const a = pointA(), b = pointB();
    if (md !== 0) {
      g.globalAlpha = grab === 'arc' || grab === 'line' ? 0.9 : 0.5;
      g.strokeStyle = lamp; g.lineWidth = 1.5;
      g.beginPath();
      for (let i = 0; i <= 96; i++) { const [x, y] = toScreen(f, toEar(pointOnPath(md, a, b, i / 96))); i ? g.lineTo(x, y) : g.moveTo(x, y); }
      g.stroke(); g.globalAlpha = 1;
      g.font = 'bold 11px system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
      [[a, 'A'], [b, 'B']].forEach(([p, name]) => {
        const [x, y] = toScreen(f, toEar(p));
        g.fillStyle = display; g.fillRect(x - 7, y - 7, 14, 14);
        g.strokeStyle = grab === name.toLowerCase() ? lamp : text; g.strokeRect(x - 7, y - 7, 14, 14);
        g.fillStyle = g.strokeStyle; g.fillText(name, x, y + 0.5);
      });
    }

    // The source: one dot, or two (L and R) for a stereo input spread by Width
    const at = heard();
    const spread = v('width') * MAX_SPREAD_DEG * stereo;
    const two = spread > 0.5;
    const [mx, my] = toScreen(f, toXY(at));
    for (let k = 0; k < (two ? 2 : 1); k++) {
      const az = clamp(two ? at.az + (k === 0 ? -spread : spread) : at.az, -90, 90);
      const [px, py] = toScreen(f, toXY({ az, dist: at.dist }));
      g.globalAlpha = 0.35; g.strokeStyle = lamp; g.lineWidth = 1;
      g.beginPath(); g.moveTo(f.hx, f.hy); g.lineTo(px, py); g.stroke();
      g.globalAlpha = 1; g.fillStyle = lamp;
      g.beginPath(); g.arc(px, py, grab === 'source' ? 8 : 7, 0, 2 * Math.PI); g.fill();
      if (two) {
        g.fillStyle = display; g.font = 'bold 9px system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
        g.fillText(k === 0 ? 'L' : 'R', px, py + 0.5);
      }
    }
    const left = mx < f.hx;
    g.fillStyle = text; g.font = '12px system-ui, sans-serif'; g.textBaseline = 'middle'; g.textAlign = left ? 'right' : 'left';
    g.fillText(`${at.az.toFixed(1)}°  ${at.dist.toFixed(2)} m`, mx + (left ? -12 : 12), my - 14);

    g.fillStyle = dim; g.textAlign = 'center';
    g.fillText(`RT60 ${rt60(room, v('absorption'), v('decay')).toFixed(2)} s`, w / 2, h - 14);
  }

  const local = (e) => { const r = canvas.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
  box.addEventListener('contextmenu', (e) => {
    const [sx, sy] = local(e);
    const hit = hitTest(sx, sy, fitFrame());
    const id = { corner: 'roomSize', a: 'azimuth', b: 'bAzimuth', arc: 'distance', line: 'azimuth', ear: 'earX' }[hit] ?? (mode() === 0 ? 'azimuth' : 'position');
    api.valueEntry(e, indexOf[id], () => { refreshKnobs(); draw(); });
  });
  box.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    box.setPointerCapture(e.pointerId);
    const [sx, sy] = local(e);
    frozen = fitFrame();
    grab = hitTest(sx, sy, frozen);
    const c = cornerXY();
    const r = roomNow();
    down = { at: toMetres(frozen, sx, sy), a: pointA(), b: pointB(), room: v('roomSize'), cornerDist: Math.max(0.1, Math.hypot(c.x, c.y)),
             ear: { x: r.listenerX, y: r.listenerY } };
    // Grabbing the arc or the line holds it where it is; anywhere else the source comes to the pointer
    if (grab === 'source') dragTo(sx, sy); else draw();
  });
  box.addEventListener('pointermove', (e) => {
    if (grab) { dragTo(...local(e)); return; }
    const hit = hitTest(...local(e), fitFrame()); // the corner and the ear have their own tips
    box.title = hit === 'corner' ? CORNER_TIP : hit === 'ear' ? EAR_TIP : ROOM_TIP;
  });
  box.addEventListener('pointerup', () => { grab = null; draw(); });
  box.addEventListener('pointercancel', () => { grab = null; draw(); });
  box.addEventListener('dblclick', (e) => {
    const hit = hitTest(...local(e), fitFrame());
    const ids = { corner: ['roomSize'], ear: ['earX', 'earY'], a: ['azimuth', 'distance'], b: ['bAzimuth', 'bDistance'], source: mode() === 0 ? ['azimuth', 'distance'] : ['position'] }[hit] ?? [];
    for (const id of ids) setValue(indexOf[id], params[indexOf[id]].default);
    refreshKnobs(); draw();
  });
  box.addEventListener('keydown', (e) => {
    const dir = { ArrowLeft: -1, ArrowRight: 1, ArrowUp: 1, ArrowDown: -1 }[e.key];
    if (!dir) return;
    e.preventDefault();
    const fine = e.shiftKey ? 0.1 : 1;
    if (mode() === 0) {
      if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') set('azimuth', v('azimuth') + dir * fine);
      else set('distance', v('distance') + dir * 0.1 * fine);
    } else {
      set('position', v('position') + dir * 0.01 * fine);
    }
    refreshKnobs(); draw();
  });
  new ResizeObserver(draw).observe(canvas);
  // Knobs change the room too (size, absorption, decay, width, position)
  body.addEventListener('pointermove', draw);
  body.addEventListener('wheel', () => requestAnimationFrame(draw), { passive: true });
  body.addEventListener('keydown', () => requestAnimationFrame(draw));
  body.addEventListener('dblclick', () => requestAnimationFrame(draw));
  syncPath();
  syncEar();

  return (d) => {
    stereo += 0.25 * ((d.values[0] ?? 0) - stereo);
    draw();
  };
}
