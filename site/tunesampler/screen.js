// The instrument's own screen on the Instrument tab, as plugins/TuneSampler/Source/InstrumentScreen.cpp draws it:
// the maker's screen of an ARIA bank or a DecentSampler preset, or an SFZ's controls in rows under its picture.
import { make, place, knob, bindValue, dialOn, menu, clamp } from './ui.js';

const PAD = 16, CELL_W = 101, CELL_H = 82, ROW_H = 92, GAP = 8;

function colour(attrs, name, fallback) {
  let t = (attrs[name] ?? '').trim().replaceAll('#', '');
  if (/^0x/i.test(t)) t = t.slice(2);
  if (t.length === 6) t = `FF${t}`;
  return /^[0-9a-f]{8}$/i.test(t) ? `#${t.slice(2)}${t.slice(0, 2)}` : fallback;
}
const number = (attrs, name, fallback) => { const v = parseFloat(attrs[name]); return Number.isFinite(v) ? v : fallback; };
const isTrue = (attrs, name, fallback) => (name in attrs ? /^(true|1|yes)$/i.test(attrs[name].trim()) : fallback);
// A path written in an instrument, from its folder
function inFolder(folder, path) {
  const parts = folder.split('/');
  for (const p of (path ?? '').replaceAll('\\', '/').split('/')) {
    if (p === '..') parts.pop();
    else if (p && p !== '.') parts.push(p);
  }
  return parts.join('/');
}

export class Screen {
  // picture(path): Promise<Image>, or null when it is not there. control(element, axis, value) and
  // controller(element, 0..1) are called when a control is moved.
  constructor(parent, w, h, { picture, control, controller }) {
    this.el = make('ts-screen', parent);
    Object.assign(this.el.style, { width: `${w}px`, height: `${h}px` });
    this.w = w; this.h = h;
    this.picture = picture; this.control = control; this.controller = controller;
    this.follow = [];
    this.turn = 0;
  }

  // Draws the screen of an instrument. own: the maker's screen when there is one, else the list. Gives whether there
  // are both to choose from, or null when another instrument came meanwhile.
  async show(screen, own) {
    const turn = ++this.turn;
    this.follow = [];   // the values that come from now on are the new instrument's
    const pictures = await this.pictures(screen);
    if (turn !== this.turn) return null;
    this.el.replaceChildren();
    this.follow = [];
    if (!screen) return false;
    const there = (p) => !!pictures.get(p);
    const both = !!screen.aria && screen.aria.parts.every((p) => p.kind === 'text' || p.kind === 'menu' || (there(p.picture) && (p.kind !== 'slider' || there(p.slot))));
    if (both && own) this.aria(screen, pictures);
    else if (screen.generic) this.rows(screen, pictures);
    else this.decent(screen, pictures);
    return both;
  }
  // values: four per element (value, second value, visible, enabled), then a controller value per element
  update(values) { for (const f of this.follow) f(values); }

  async pictures(screen) {
    const wanted = new Set();
    if (screen?.image) wanted.add(screen.image);
    for (const p of screen?.aria?.parts ?? []) for (const f of [p.picture, p.slot]) if (f) wanted.add(f);
    if (screen && !screen.generic) {
      for (const e of screen.elements) {
        for (const a of [e.attrs, ...(e.states ?? [])]) {
          for (const n of ['path', 'customSkinImage', 'mainImage', 'hoverImage', 'clickImage']) if (a[n]) wanted.add(inFolder(screen.folder, a[n]));
        }
      }
    }
    return new Map(await Promise.all([...wanted].map(async (f) => [f, await this.picture(f).catch(() => null)])));
  }

  // A surface of the maker's size, scaled down (never up) and centred
  canvas(w, h, background) {
    const c = make('ts-canvas', this.el), aw = this.w - 2 * PAD, ah = this.h - 2 * PAD;
    const scale = Math.min(1, aw / w, ah / h);
    place(c, PAD + (aw - w * scale) / 2, PAD + (ah - h * scale) / 2, w, h);
    c.style.transform = `scale(${scale})`;
    c.style.background = background;
    return c;
  }
  image(parent, img, x, y, w, h, fit = 'fill') {
    const el = place(make('ts-picture', parent, 'img', { src: img.src, alt: '', draggable: false }), x, y, w, h);
    el.style.objectFit = fit;
    return el;
  }
  // A strip of frames inside el; gives a function that turns it to a frame
  strip(el, img, frames, w, h, sideways = false) {
    const fw = sideways ? img.naturalWidth / frames : img.naturalWidth, fh = sideways ? img.naturalHeight : img.naturalHeight / frames;
    const s = Math.min(w / fw, h / fh), box = place(make('ts-strip', el), (w - fw * s) / 2, (h - fh * s) / 2, fw * s, fh * s);
    box.style.backgroundImage = `url("${img.src}")`;
    box.style.backgroundSize = `${img.naturalWidth * s}px ${img.naturalHeight * s}px`;
    return (i) => { box.style.backgroundPosition = sideways ? `${-i * fw * s}px 0` : `0 ${-i * fh * s}px`; };
  }

  // ---------- an ARIA bank's screen ----------
  aria(screen, pictures) {
    const { width, height, parts } = screen.aria, c = this.canvas(width, height, '#000');
    const base = 4 * screen.elements.length;
    for (const p of parts) {
      const [x, y, w, h] = p.box, img = pictures.get(p.picture), i = p.element, size = `${p.small ? 10.5 : 11.5}px`;
      if (p.kind === 'image') { this.image(c, img, x, y, w, h); continue; }
      if (p.kind === 'text') {
        const t = place(make('ts-words', c, 'span', { textContent: p.words }), x, y, w, h);
        Object.assign(t.style, { color: p.ink, fontSize: size, justifyContent: { left: 'flex-start', right: 'flex-end', center: 'center' }[p.align] });
        continue;
      }
      if (i < 0) continue;
      const name = screen.elements[i].attrs.label;
      const follow = (show) => this.follow.push((v) => { if (base + i < v.length) show(v[base + i]); });
      const spec = { min: 0, max: 1, value: 0, reset: screen.elements[i].ccFirst ?? 0, set: (v) => this.controller(i, v) };
      if (p.kind === 'knob') {
        const fh = img.naturalHeight / p.frames, el = place(make('ts-turn', c), x, y, img.naturalWidth, fh);
        el.setAttribute('aria-label', name);
        const turn = this.strip(el, img, p.frames, img.naturalWidth, fh);
        const v = bindValue(el, spec, (n) => turn(Math.round(n * (p.frames - 1))));
        follow((now) => { if (!v.dragging) v.show(now); });
      } else if (p.kind === 'slider') {
        const el = place(make('ts-turn', c), x, y, w, h);
        el.setAttribute('aria-label', name);
        this.image(el, pictures.get(p.slot), 0, 0, w, h);
        const hw = img.naturalWidth, hh = img.naturalHeight, handle = this.image(el, img, 0, 0, hw, hh);
        const at = (e) => {
          const r = el.getBoundingClientRect(), k = h / r.height;
          return p.vertical ? 1 - ((e.clientY - r.top) * k - hh / 2) / Math.max(1, h - hh) : ((e.clientX - r.left) * k - hw / 2) / Math.max(1, w - hw);
        };
        const v = bindValue(el, spec, (n) => {
          handle.style.left = `${p.vertical ? (w - hw) / 2 : n * (w - hw)}px`;
          handle.style.top = `${p.vertical ? (1 - n) * (h - hh) : (h - hh) / 2}px`;
        }, { at });
        follow((now) => { if (!v.dragging) v.show(now); });
      } else if (p.kind === 'button') {
        // Two pictures, one over the other: off, on
        const bw = w || img.naturalWidth, bh = h || img.naturalHeight / 2;
        const el = place(make('ts-picture-button', c, 'button', { type: 'button' }), x, y, bw, bh);
        el.setAttribute('aria-label', name);
        const turn = this.strip(el, img, 2, bw, bh);
        let on = false;
        const show = (v) => { on = v >= 0.5; turn(on ? 1 : 0); el.setAttribute('aria-pressed', String(on)); };
        show(0);
        el.addEventListener('click', () => { show(on ? 0 : 1); this.controller(i, on ? 1 : 0); });
        follow(show);
      } else {
        const el = place(menu(c, p.choices.map(([n]) => n), (k) => this.controller(i, p.choices[k][1])), x, y, w, h);
        el.classList.add('is-plain');
        el.setAttribute('aria-label', name);
        Object.assign(el.style, { color: p.ink, background: p.back, fontSize: size, textAlign: p.align, textAlignLast: p.align });
        follow((v) => {
          let best = 0;
          p.choices.forEach(([, at], k) => { if (Math.abs(at - v) < Math.abs(p.choices[best][1] - v)) best = k; });
          el.selectedIndex = best;
        });
      }
    }
  }

  // ---------- an SFZ's controls in rows ----------
  rows(screen, pictures) {
    const list = screen.elements, w = this.w - 2 * PAD, h = this.h - 2 * PAD, img = pictures.get(screen.image);
    const perRow = Math.max(1, Math.floor(w / CELL_W)), needed = Math.ceil(list.length / perRow) * ROW_H, scrolls = needed > h;
    let imageH = h - needed - GAP;
    if (scrolls) imageH = img ? Math.min(h / 2, img.naturalHeight) : -GAP;
    const view = place(make('ts-rows', this.el), PAD, PAD, w + 12, h);
    view.classList.toggle('is-long', scrolls);
    const inside = place(make('', view), 0, 0, w, Math.max(h, imageH + GAP + needed));
    if (img && imageH > 0) this.image(inside, img, 0, 0, w, imageH, 'scale-down');
    list.forEach((e, i) => {
      const row = Math.floor(i / perRow), inRow = scrolls ? perRow : Math.min(perRow, list.length - row * perRow);
      const cell = place(make('ts-cell', inside), (w - inRow * CELL_W) / 2 + (i % perRow) * CELL_W, imageH + GAP + row * ROW_H, CELL_W, CELL_H);
      const name = e.attrs.label;
      if (e.kind === 'knob') {
        // In a list that scrolls the wheel moves the list, not the knob under it
        const v = knob(cell, name, { min: 0, max: 1, value: e.first, reset: e.ccFirst ?? e.first, set: (x) => this.control(i, 0, x) }, { dial: 48, wheel: !scrolls });
        this.follow.push((now) => { if (!v.dragging) v.show(now[4 * i]); });
      } else {
        make('ts-knob-name', cell, 'span', { textContent: name });
        this.pick(cell, e, i).classList.add('ts-cell-control');
      }
    });
  }
  // A menu, or a button that steps through its choices
  pick(parent, e, i) {
    if (e.kind === 'menu') {
      const el = menu(parent, e.choices, (k) => this.control(i, 0, k + 1));
      this.follow.push((v) => { el.selectedIndex = Math.round(v[4 * i]) - 1; });
      return el;
    }
    let state = Math.round(e.first);
    const el = make('ts-state', parent, 'button', { type: 'button' });
    const show = (s) => { state = s; el.textContent = e.choices[s] ?? ''; };
    show(state);
    el.addEventListener('click', () => { show((state + 1) % Math.max(1, e.choices.length)); this.control(i, 0, state); });
    this.follow.push((v) => show(Math.round(v[4 * i])));
    return el;
  }

  // ---------- a DecentSampler preset's screen ----------
  decent(screen, pictures) {
    const c = this.canvas(screen.width, screen.height, screen.background), at = (path) => (path ? pictures.get(inFolder(screen.folder, path)) : null);
    const back = pictures.get(screen.image);
    if (back) this.image(c, back, 0, 0, screen.width, screen.height);
    screen.elements.forEach((e, i) => {
      const el = this.part(c, e, i, at);
      if (!el) return;
      if (e.attrs.tooltip) el.title = e.attrs.tooltip;
      const faint = number(e.attrs, 'disabledOpacity', 0.5);
      this.follow.push((v) => {
        el.style.visibility = v[4 * i + 2] ? '' : 'hidden';
        if (e.min === undefined) return;   // only drawn
        el.style.opacity = v[4 * i + 3] ? '' : faint;
        el.style.pointerEvents = v[4 * i + 3] ? '' : 'none';
      });
    });
  }
  part(c, e, i, at) {
    const a = e.attrs, [x, y, w, h] = e.box, ink = colour(a, 'textColor', '#fff');
    if (e.kind === 'image') {
      const img = at(a.path);
      if (!img) return null;
      const el = place(make('', c), x, y, w, h);
      el.style.opacity = number(a, 'opacity', 1);
      if ('numFrames' in a) this.strip(el, img, Math.max(1, number(a, 'numFrames', 1)), w, h, /^horizontal/.test(a.sourceFormat ?? ''))(0);
      else this.image(el, img, 0, 0, w, h, /^stretch$/i.test(a.aspectRatioMode ?? '') ? 'fill' : 'contain');
      return el;
    }
    if (e.kind === 'label') {
      const el = place(make('ts-words is-wrapped', c, 'span', { textContent: a.text ?? '' }), x, y, w, h);
      const side = { left: 'flex-start', right: 'flex-end' }, end = { top: 'flex-start', bottom: 'flex-end' };
      const across = (a.hAlign ?? '').toLowerCase();
      Object.assign(el.style, { color: ink, fontSize: this.letters(number(a, 'textSize', 12)), justifyContent: side[across] ?? 'center',
        textAlign: side[across] ? across : 'center', alignItems: end[(a.vAlign ?? '').toLowerCase()] ?? 'center' });
      return el;
    }
    if (e.kind === 'rect') {
      const el = place(make('', c), x, y, w, h), line = number(a, 'borderThickness', 0);
      el.style.background = colour(a, 'fillColor', '#808080');
      if (line > 0) el.style.boxShadow = `inset 0 0 0 ${line}px ${colour(a, 'borderColor', 'transparent')}`;
      return el;
    }
    if (e.kind === 'line') {
      const [x1, y1, x2, y2] = e.line, thick = number(a, 'lineThickness', 1);
      const el = place(make('', c), x1, y1 - thick / 2, Math.hypot(x2 - x1, y2 - y1), thick);
      Object.assign(el.style, { background: colour(a, 'lineColor', '#fff'), transformOrigin: '0 50%', transform: `rotate(${Math.atan2(y2 - y1, x2 - x1)}rad)` });
      return el;
    }
    if (e.kind === 'xypad') return this.pad(c, i, a, x, y, w, h);
    if (e.kind === 'knob') return this.decentKnob(c, e, i, at, ink);
    if (e.kind === 'button' && /^image$/i.test(a.style ?? '')) return this.pictureButton(c, e, i, at);
    const el = place(this.pick(c, e, i), x, y, w, h);
    el.style.color = ink;
    if (e.kind === 'menu') el.style.backgroundColor = colour(a, 'backgroundColor', '#303030');
    else el.style.fontSize = this.letters(Math.min(14, h * 0.6));
    return el;
  }
  // JUCE counts a font's whole height, the page the letters' own size
  letters(height) { return `${(height * 0.84).toFixed(2)}px`; }

  pictureButton(c, e, i, at) {
    const [x, y, w, h] = e.box, el = place(make('ts-picture-button', c, 'button', { type: 'button' }), x, y, w, h);
    const img = place(make('ts-picture', el, 'img', { alt: '', draggable: false }), 0, 0, w, h);
    const own = (name) => at(e.states[state]?.[name]) ?? at(e.attrs[name]);
    let state = Math.round(e.first), over = false, down = false;
    const draw = () => {
      const p = (down && own('clickImage')) || (over && own('hoverImage')) || own('mainImage');
      if (p) img.src = p.src;
      el.setAttribute('aria-label', e.choices[state] ?? '');
    };
    const pointer = { pointerenter: [true, false], pointerleave: [false, false], pointerdown: [true, true], pointerup: [true, false] };
    for (const [type, now] of Object.entries(pointer)) el.addEventListener(type, () => { [over, down] = now; draw(); });
    el.addEventListener('click', () => { state = (state + 1) % Math.max(1, e.choices.length); this.control(i, 0, state); draw(); });
    this.follow.push((v) => { if (Math.round(v[4 * i]) !== state) { state = Math.round(v[4 * i]); draw(); } });
    draw();
    return el;
  }

  decentKnob(c, e, i, at, ink) {
    const a = e.attrs, [x, y, w, h] = e.box, style = (a.style ?? 'rotary_vertical_drag').toLowerCase();
    const labeled = e.tag === 'labeled-knob', size = number(a, 'textSize', 12), named = isTrue(a, 'showLabel', labeled);
    const bar = style.startsWith('linear_bar'), top = named ? Math.round(size + 4) : 0, foot = labeled && !bar ? 16 : 0, bh = h - top - foot;
    const el = place(make('ts-decent-knob', c), x, y, w, h);
    if (named) {
      const t = place(make('ts-words', el, 'span', { textContent: a.label ?? '' }), 0, 0, w, top);
      Object.assign(t.style, { color: ink, fontSize: this.letters(size), justifyContent: 'center' });
    }
    const fore = colour(a, 'trackForegroundColor', '#d0d0d0'), back = colour(a, 'trackBackgroundColor', '#505050');
    const body = place(make('ts-turn', el), 0, top, w, bh);
    body.setAttribute('aria-label', a.label ?? '');
    const value = bar || foot ? place(make('ts-words', el, 'span'), 0, bar ? top : h - foot, w, bar ? bh : foot) : null;
    if (value) Object.assign(value.style, { color: ink, justifyContent: 'center', fontSize: '12.5px', pointerEvents: 'none' });
    const options = {};
    let draw;
    if (style.startsWith('linear')) {
      const tall = style.includes('vertical'), track = make('', body), thumb = make('', body);
      if (bar) place(track, 0, 0, w, bh);
      else if (tall) place(track, w / 2 - 3, 0, 6, bh);
      else place(track, 0, bh / 2 - 3, w, 6);
      track.style.background = back;
      thumb.style.background = fore;
      if (!bar) thumb.style.borderRadius = '50%';
      draw = (n) => {
        if (bar) tall ? place(thumb, 0, bh * (1 - n), w, bh * n) : place(thumb, 0, 0, w * n, bh);
        else tall ? place(thumb, w / 2 - 8, (bh - 16) * (1 - n), 16, 16) : place(thumb, (w - 16) * n, bh / 2 - 8, 16, 16);
      };
      options.at = (ev) => { const r = body.getBoundingClientRect(); return tall ? 1 - (ev.clientY - r.top) / r.height : (ev.clientX - r.left) / r.width; };
    } else {
      const img = style.startsWith('custom_skin') ? at(a.customSkinImage) : null, frames = Math.max(1, number(a, 'customSkinNumFrames', 1));
      if (img) {
        const turn = this.strip(body, img, frames, w, bh, /^horizontal$/i.test(a.customSkinImageOrientation ?? ''));
        draw = (n) => turn(Math.round(n * (frames - 1)));
      } else {
        const d = Math.min(w, bh);
        draw = dialOn(place(make('dial', body), (w - d) / 2, (bh - d) / 2, d, d), { fill: fore, track: back });
      }
      options.axis = style.endsWith('horizontal_vertical_drag') ? 'xy' : style.endsWith('horizontal_drag') ? 'x' : 'y';
    }
    const lo = Math.min(e.min, e.max), span = Math.abs(e.max - e.min) || 1, digits = e.whole || span >= 100 ? 0 : span >= 10 ? 1 : 2;
    const v = bindValue(body, { min: lo, max: lo + span, value: e.first, reset: number(a, 'defaultValue', e.first), whole: e.whole,
                                text: (n) => n.toFixed(digits), set: (n) => this.control(i, 0, n) },
                        (n, text) => { draw(n); if (value) value.textContent = text; }, options);
    this.follow.push((now) => { if (!v.dragging) v.show(now[4 * i]); });
    return el;
  }

  pad(c, i, a, x, y, w, h) {
    const el = place(make('ts-pad', c), x, y, w, h), size = number(a, 'markerDiameter', 10), dot = make('', el);
    el.style.background = colour(a, 'bgColor', '#202020');
    el.style.boxShadow = `inset 0 0 0 1px ${colour(a, 'outlineColor', '#808080')}`;
    Object.assign(dot.style, { borderRadius: '50%', background: colour(a, 'markerFillColor', '#fff'), boxShadow: `inset 0 0 0 1px ${colour(a, 'markerOutlineColor', '#000')}` });
    const show = (px, py) => place(dot, px * w - size / 2, (1 - py) * h - size / 2, size, size);
    let held = false;
    const move = (e) => {
      const r = el.getBoundingClientRect(), px = clamp((e.clientX - r.left) / r.width, 0, 1), py = clamp(1 - (e.clientY - r.top) / r.height, 0, 1);
      show(px, py);
      this.control(i, 0, px);
      this.control(i, 1, py);
    };
    el.addEventListener('pointerdown', (e) => { if (e.button) return; el.setPointerCapture(e.pointerId); held = true; move(e); });
    el.addEventListener('pointermove', (e) => { if (held) move(e); });
    for (const t of ['pointerup', 'pointercancel']) el.addEventListener(t, () => { held = false; });
    this.follow.push((v) => { if (!held) show(v[4 * i], v[4 * i + 1]); });
    return el;
  }
}
