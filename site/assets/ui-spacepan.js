// SpacePan's window for the demo: the same layout and behaviour as the VST3 editor
// (plugins/SpacePan/Source/PluginEditor.cpp). Mounted by demo.js through manifest.json "ui".
//
// The room view is a control too: dragging the source sets Azimuth (direction) and Distance.

const ROOM_TIP = '部屋を上から見た図です。音源をドラッグすると向きと距離が変わります。ダブルクリックで初期の位置に戻ります。右クリックで向きを数値で打ち込めます';
const MAX_SPREAD_DEG = 45; // space::kMaxSpreadDeg

// space::Room::fromSize and Room::rt60
function roomFor(size) {
  const r = { width: size, length: size * 1.3, height: Math.min(12, Math.max(2.5, size * 0.35)) };
  r.listenerX = r.width * 0.47;
  r.listenerY = r.length * 0.4;
  return r;
}
function rt60(r, absorption, decay) {
  const volume = r.width * r.length * r.height;
  const surface = 2 * (r.width * r.length + r.width * r.height + r.length * r.height);
  return Math.min(20, Math.max(0.1, (0.161 * volume) / (surface * Math.max(0.01, absorption)) * decay));
}

export function mount(api) {
  const { el, manifest, params, values, indexOf, setValue, makeKnob } = api;
  const v = (id) => values[indexOf[id]];
  const css = getComputedStyle(document.documentElement);
  const col = (n) => css.getPropertyValue(n).trim();

  el.classList.add('sp');
  el.innerHTML = `${api.header()}<div class="ix-body"><div class="sp-room" role="application" tabindex="0" aria-label="部屋の図" title="${ROOM_TIP}"><canvas></canvas></div><div class="sp-sections"></div></div>`;

  const body = el.querySelector('.sp-sections');
  for (const def of manifest.layout.sections) {
    let sec;
    if (def.toggle) {
      // A section with a switch for its title (Doppler), as in the VST3 editor
      sec = api.makeSection(def);
      sec.querySelector('.knobs').classList.add('cols-5');
      sec.sync();
    } else {
      sec = document.createElement('section');
      sec.className = 'section';
      sec.innerHTML = `<h3 class="sec-title">${def.label}</h3><div class="knobs cols-5"></div>`;
      def.knobs.forEach((id) => sec.querySelector('.knobs').append(makeKnob(id)));
    }
    body.append(sec);
  }
  const knobFor = (id) => [...el.querySelectorAll('.knob')].find((k) => k.querySelector('.knob-label').textContent === params[indexOf[id]].name);
  const refreshKnobs = () => ['azimuth', 'distance'].forEach((id) => knobFor(id)?.render());

  // ---------- room view ----------
  const box = el.querySelector('.sp-room'), canvas = box.querySelector('canvas'), g = canvas.getContext('2d');
  let stereo = 0, dragging = false;

  function geometry() {
    const w = canvas.clientWidth, h = canvas.clientHeight;
    const room = roomFor(v('roomSize'));
    const area = { x: 16, y: 16, w: w - 32, h: h - 32 - 20 };
    const scale = Math.min(area.w / room.width, area.h / room.length);
    const rw = room.width * scale, rl = room.length * scale;
    const x0 = area.x + (area.w - rw) / 2, y0 = area.y + (area.h - rl) / 2;
    const toScreen = (x, y) => [x0 + x * scale, y0 + rl - y * scale];
    return { w, h, room, scale, x0, y0, rw, rl, toScreen, head: toScreen(room.listenerX, room.listenerY) };
  }

  function draw() {
    const dpr = devicePixelRatio || 1;
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr); canvas.height = Math.round(h * dpr);
    }
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    const geo = geometry(), { room, toScreen } = geo;

    g.strokeStyle = col('--ix-grid'); g.lineWidth = 1;
    g.beginPath();
    for (let x = 1; x < room.width; x += 1) { const [sx] = toScreen(x, 0); g.moveTo(Math.round(sx) + 0.5, geo.y0); g.lineTo(Math.round(sx) + 0.5, geo.y0 + geo.rl); }
    for (let y = 1; y < room.length; y += 1) { const [, sy] = toScreen(0, y); g.moveTo(geo.x0, Math.round(sy) + 0.5); g.lineTo(geo.x0 + geo.rw, Math.round(sy) + 0.5); }
    g.stroke();
    g.strokeStyle = col('--ix-dim'); g.lineWidth = 1.5;
    g.strokeRect(geo.x0, geo.y0, geo.rw, geo.rl);

    const [hx, hy] = geo.head;
    g.fillStyle = col('--ix-text'); g.strokeStyle = col('--ix-text'); g.lineWidth = 2;
    g.beginPath(); g.arc(hx, hy, 6, 0, 2 * Math.PI); g.fill();
    g.beginPath(); g.moveTo(hx, hy - 6); g.lineTo(hx, hy - 11); g.stroke();

    const spread = v('width') * MAX_SPREAD_DEG * stereo;
    const two = spread > 0.5;
    for (let k = 0; k < (two ? 2 : 1); k++) {
      const deg = Math.min(90, Math.max(-90, two ? v('azimuth') + (k === 0 ? -spread : spread) : v('azimuth')));
      const a = (deg * Math.PI) / 180, d = v('distance');
      const x = Math.min(room.width - 0.1, Math.max(0.1, room.listenerX + d * Math.sin(a)));
      const y = Math.min(room.length - 0.1, Math.max(0.1, room.listenerY + d * Math.cos(a)));
      const [px, py] = toScreen(x, y);
      g.globalAlpha = 0.35; g.strokeStyle = col('--ix-lamp-on'); g.lineWidth = 1;
      g.beginPath(); g.moveTo(hx, hy); g.lineTo(px, py); g.stroke();
      g.globalAlpha = 1; g.fillStyle = col('--ix-lamp-on');
      g.beginPath(); g.arc(px, py, dragging ? 7 : 6, 0, 2 * Math.PI); g.fill();
      if (two) {
        g.fillStyle = col('--ix-display'); g.font = 'bold 9px system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
        g.fillText(k === 0 ? 'L' : 'R', px, py + 0.5);
      }
    }

    g.fillStyle = col('--ix-dim'); g.font = '12px system-ui, sans-serif'; g.textAlign = 'center'; g.textBaseline = 'middle';
    g.fillText(`${room.width.toFixed(1)} x ${room.length.toFixed(1)} x ${room.height.toFixed(1)} m   RT60 ${rt60(room, v('absorption'), v('decay')).toFixed(2)} s`, w / 2, h - 14);
  }

  function moveSource(e) {
    const r = canvas.getBoundingClientRect();
    const geo = geometry();
    const dx = (e.clientX - r.left - geo.head[0]) / geo.scale;
    const dy = (geo.head[1] - (e.clientY - r.top)) / geo.scale;
    // Only the front half exists: anything behind the listener maps to ±90°
    const deg = Math.min(90, Math.max(-90, (Math.atan2(dx, Math.max(0, dy)) * 180) / Math.PI));
    const ia = indexOf.azimuth, id = indexOf.distance;
    setValue(ia, Math.round(deg * 10) / 10);
    setValue(id, Math.min(params[id].max, Math.max(params[id].min, Math.round(Math.hypot(dx, dy) * 100) / 100)));
    refreshKnobs();
    draw();
  }
  box.addEventListener('contextmenu', (e) => api.valueEntry(e, indexOf.azimuth, () => { refreshKnobs(); draw(); }));
  box.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    box.setPointerCapture(e.pointerId);
    dragging = true;
    moveSource(e);
  });
  box.addEventListener('pointermove', (e) => { if (dragging) moveSource(e); });
  box.addEventListener('pointerup', () => { dragging = false; draw(); });
  box.addEventListener('dblclick', () => {
    for (const id of ['azimuth', 'distance']) setValue(indexOf[id], params[indexOf[id]].default);
    refreshKnobs(); draw();
  });
  box.addEventListener('keydown', (e) => {
    const step = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -0.1], ArrowDown: [0, 0.1] }[e.key];
    if (!step) return;
    e.preventDefault();
    const ia = indexOf.azimuth, id = indexOf.distance;
    setValue(ia, Math.min(90, Math.max(-90, v('azimuth') + step[0] * (e.shiftKey ? 0.1 : 1))));
    setValue(id, Math.min(params[id].max, Math.max(params[id].min, v('distance') + step[1])));
    refreshKnobs(); draw();
  });
  new ResizeObserver(draw).observe(canvas);
  // Knobs change the room too (size, absorption, decay, width)
  body.addEventListener('pointermove', draw);
  body.addEventListener('wheel', () => requestAnimationFrame(draw), { passive: true });
  body.addEventListener('keydown', () => requestAnimationFrame(draw));
  body.addEventListener('dblclick', () => requestAnimationFrame(draw));

  return (d) => {
    stereo += 0.25 * ((d.values[0] ?? 0) - stereo);
    draw();
  };
}
