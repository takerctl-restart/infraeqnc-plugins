// The small parts the window is made of. Sizes and colours follow plugins/TuneSampler/Source and
// shared/infraeqnc/InfraeqncLookAndFeel.h. Styles are set through the CSSOM: the site's rules block style attributes.
import { valueFromText } from '../assets/value-text.js';

export const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

export function make(cls, parent, tag = 'div', props = {}) {
  const el = document.createElement(tag);
  if (cls) el.className = cls;
  Object.assign(el, props);
  parent?.append(el);
  return el;
}
export function place(el, x, y, w, h) {
  Object.assign(el.style, { position: 'absolute', left: `${x}px`, top: `${y}px`, width: `${w}px`, height: `${h}px` });
  return el;
}
// The pointer in the element's own pixels, whatever the window is scaled to
export function local(e, el) {
  const r = el.getBoundingClientRect();
  return { x: (e.clientX - r.left) * (el.offsetWidth / r.width), y: (e.clientY - r.top) * (el.offsetHeight / r.height) };
}

// ---------- typing a value: right-click a control, or click a knob's number ----------
const entry = make('value-entry', document.body, 'input', { type: 'text', hidden: true });
let done = null;
export function typeValue(e, text, apply) {
  e.preventDefault();
  done = apply;
  entry.value = text;
  entry.style.left = `${clamp(e.clientX - 10, 4, innerWidth - 130)}px`;
  entry.style.top = `${clamp(e.clientY - 14, 4, innerHeight - 32)}px`;
  entry.hidden = false;
  entry.focus();
  entry.select();
}
function closeEntry(ok) {
  if (entry.hidden) return;
  const apply = done;
  entry.hidden = true;
  done = null;
  if (ok) apply?.(entry.value);
}
entry.addEventListener('keydown', (e) => {
  if (e.key === 'Enter') closeEntry(true);
  else if (e.key === 'Escape') closeEntry(false);
  e.stopPropagation();
});
entry.addEventListener('blur', () => closeEntry(false));

// ---------- a value moved by dragging ----------
// spec: { min, max, value, reset, whole, step, text(v), unit, set(v) }. axis: 'xy' (a knob), 'x', 'y'; at(e): the
// 0..1 under the pointer, for sliders that jump to it. Gives { value, show(v), dragging }.
export function bindValue(el, spec, render, { axis = 'xy', px = 250, at = null, wheel = true } = {}) {
  const range = spec.max - spec.min || 1;
  const fit = (v) => { v = clamp(v, spec.min, spec.max); return spec.whole ? Math.round(v) : spec.step ? Math.round(v / spec.step) * spec.step : v; };
  const text = (v) => (spec.text ? spec.text(v) : v.toFixed(2));
  const control = {
    value: spec.value, dragging: false, text,
    show(v) { control.value = v; draw(); },
    move(v) { v = fit(v); if (v === control.value) return; control.value = v; draw(); spec.set(v); },
  };
  function draw() {
    render((control.value - spec.min) / range, text(control.value));
    el.setAttribute('aria-valuenow', String(control.value));
    el.setAttribute('aria-valuetext', text(control.value));
  }
  el.setAttribute('role', 'slider');
  el.tabIndex = 0;
  let from = null;
  el.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    el.setPointerCapture(e.pointerId);
    from = { x: e.clientX, y: e.clientY, n: (control.value - spec.min) / range };
    control.dragging = true;
    if (at) control.move(spec.min + clamp(at(e), 0, 1) * range);
  });
  el.addEventListener('pointermove', (e) => {
    if (!from) return;
    if (at) { control.move(spec.min + clamp(at(e), 0, 1) * range); return; }
    const d = (axis === 'y' ? 0 : e.clientX - from.x) - (axis === 'x' ? 0 : e.clientY - from.y);
    control.move(spec.min + (from.n + d / (px * (e.shiftKey ? 5 : 1))) * range);
  });
  const end = () => { from = null; control.dragging = false; };
  el.addEventListener('pointerup', end);
  el.addEventListener('pointercancel', end);
  el.addEventListener('dblclick', () => { if (spec.reset != null) control.move(spec.reset); });
  const unit = spec.whole ? 1 : spec.step ?? range / 100;
  if (wheel) {
    el.addEventListener('wheel', (e) => { e.preventDefault(); control.move(control.value - Math.sign(e.deltaY) * unit); }, { passive: false });
  }
  el.addEventListener('keydown', (e) => {
    const by = { ArrowUp: unit, ArrowRight: unit, ArrowDown: -unit, ArrowLeft: -unit, PageUp: range / 10, PageDown: -range / 10 }[e.key];
    if (by) control.move(control.value + by);
    else if (e.key === 'Home') control.move(spec.min);
    else if (e.key === 'End') control.move(spec.max);
    else return;
    e.preventDefault();
    e.stopPropagation();
  });
  control.type = (e) => typeValue(e, text(control.value), (typed) => {
    const v = valueFromText({ unit: spec.unit, default: spec.reset, min: spec.min, max: spec.max }, typed);
    if (Number.isFinite(v)) control.move(v);
  });
  el.addEventListener('contextmenu', control.type);
  draw();
  return control;
}

// ---------- the plugins' knob ----------
const ANGLE = 0.8 * Math.PI;   // the sweep of a JUCE slider, which this window keeps
function arc(r, a0, a1) {
  const p = (a) => `${(50 + r * Math.sin(a)).toFixed(2)} ${(50 - r * Math.cos(a)).toFixed(2)}`;
  return `M${p(a0)}A${r} ${r} 0 ${a1 - a0 > Math.PI ? 1 : 0} 1 ${p(a1)}`;
}
export function dialOn(el, colours = {}) {
  el.innerHTML = `<svg viewBox="0 0 100 100" aria-hidden="true"><path class="track" d="${arc(46, -ANGLE, ANGLE)}"/><path class="fill"/>
    <circle class="body" cx="50" cy="50" r="35"/><line class="pointer"/></svg>`;
  const fill = el.querySelector('.fill'), pointer = el.querySelector('.pointer');
  if (colours.fill) fill.style.stroke = colours.fill;
  if (colours.track) el.querySelector('.track').style.stroke = colours.track;
  return (n) => {
    const a = -ANGLE + 2 * ANGLE * n, s = Math.sin(a), c = -Math.cos(a);
    fill.setAttribute('d', n > 0.001 ? arc(46, -ANGLE, a) : '');
    for (const [k, v] of Object.entries({ x1: 50 + 9 * s, y1: 50 + 9 * c, x2: 50 + 31 * s, y2: 50 + 31 * c })) pointer.setAttribute(k, v.toFixed(2));
  };
}
// A name, the dial and the number under it. dial: its size in px
export function knob(parent, name, spec, { dial = 44, tip = '', wheel = true } = {}) {
  const el = make('ts-knob', parent, 'div', { title: tip });
  make('ts-knob-name', el, 'span', { textContent: name });
  const d = make('dial', el);
  Object.assign(d.style, { width: `${dial}px`, height: `${dial}px` });
  d.setAttribute('aria-label', name);
  const number = make('ts-knob-value', el, 'span');
  const turn = dialOn(d);
  const control = bindValue(d, spec, (n, text) => { turn(n); number.textContent = text; }, { wheel });
  number.addEventListener('click', control.type);
  number.addEventListener('contextmenu', control.type);
  return Object.assign(control, { el });
}

// Buttons of which one is chosen (Screen | List, Scale | EDO | Scala | Chord)
export function choice(parent, names, tips, choose) {
  const el = make('ts-choice', parent);
  el.setAttribute('role', 'radiogroup');
  const buttons = names.map((n, i) => make('', el, 'button', { type: 'button', textContent: n, title: tips[i], onclick: () => choose(i) }));
  buttons.forEach((b) => b.setAttribute('role', 'radio'));
  return Object.assign(el, { show: (i) => buttons.forEach((b, k) => b.setAttribute('aria-checked', String(k === i))) });
}
export function button(parent, name, tip, press) {
  return make('ts-button', parent, 'button', { type: 'button', textContent: name, title: tip, onclick: press });
}
// A button the page has only to show what the plugin has
export function pluginOnly(parent, name, tip) {
  const b = button(parent, name, `${tip}。プラグインで使えます`, null);
  b.classList.add('is-shown-only');
  b.setAttribute('aria-disabled', 'true');
  return b;
}
export function menu(parent, names, choose) {
  const el = make('ts-menu', parent, 'select');
  names.forEach((n, i) => make('', el, 'option', { textContent: n, value: String(i) }));
  el.addEventListener('change', () => choose(el.selectedIndex));
  return el;
}
