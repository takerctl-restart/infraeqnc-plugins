// The 88 keys across the window, the band over them (amber: plays, blue: switches the playing style), and playing them
// with the pointer or the computer's keys.
import { make, place, local, clamp } from './ui.js';

const LOW = 21, HIGH = 108, BLACK = new Set([1, 3, 6, 8, 10]);
const isBlack = (k) => BLACK.has(k % 12);
// Two rows of the computer's keyboard, as in most DAWs: A is C
const KEYS = ['KeyA', 'KeyW', 'KeyS', 'KeyE', 'KeyD', 'KeyF', 'KeyT', 'KeyG', 'KeyY', 'KeyH', 'KeyU', 'KeyJ', 'KeyK', 'KeyO', 'KeyL', 'KeyP', 'Semicolon'];

export class Keyboard {
  constructor(parent, x, y, w, h, send) {
    this.send = send;   // (status, key, velocity)
    this.el = place(make('ts-keys', parent), x, y, w, h);
    this.band = place(make('ts-band', parent), x, y - 5, w, 4);
    this.w = w;
    this.h = h;
    this.keys = new Map();
    const white = w / 52, black = white * 0.7, blackH = h * 0.7;
    let n = 0;
    const later = [];
    for (let k = LOW; k <= HIGH; k++) {
      const b = isBlack(k);
      const el = make(b ? 'ts-black' : 'ts-white');
      const at = b ? n * white - black / 2 + ({ 1: -0.1, 3: 0.1, 6: -0.12, 8: 0, 10: 0.12 }[k % 12]) * black : n++ * white;
      place(el, at, 0, b ? black : white, b ? blackH : h);
      if (!b && k % 12 === 0) el.textContent = `C${k / 12 - 1}`;
      this.keys.set(k, { el, x: at, w: b ? black : white });
      b ? later.push(el) : this.el.append(el);
    }
    this.el.append(...later);
    this.base = 60;
    this.held = new Map();    // the computer's key: the note it started
    this.bindPointer();
  }

  at(e) {
    const p = local(e, this.el);
    if (p.x < 0 || p.y < 0 || p.x >= this.w || p.y >= this.h) return null;
    let found = null;
    for (const [k, { x, w }] of this.keys) if (p.x >= x && p.x < x + w && (!isBlack(k) || p.y < this.h * 0.7)) { found = k; if (isBlack(k)) break; }
    return found === null ? null : { key: found, velocity: clamp(Math.round(127 * p.y / (this.h * (isBlack(found) ? 0.7 : 1))), 20, 127) };
  }
  bindPointer() {
    let now = null;
    const stop = () => { if (now !== null) this.send(0x80, now, 0); now = null; };
    this.el.addEventListener('pointerdown', (e) => {
      if (e.button !== 0) return;
      e.preventDefault();
      this.el.setPointerCapture(e.pointerId);
      const hit = this.at(e);
      if (hit) { now = hit.key; this.send(0x90, hit.key, hit.velocity); }
    });
    this.el.addEventListener('pointermove', (e) => {
      if (now === null) return;
      const hit = this.at(e);
      if (hit && hit.key !== now) { stop(); now = hit.key; this.send(0x90, hit.key, hit.velocity); }
    });
    this.el.addEventListener('pointerup', stop);
    this.el.addEventListener('pointercancel', stop);
  }

  // The computer's keys; true when the event was one of them
  down(e) {
    if (e.code === 'KeyZ' || e.code === 'KeyX') {
      if (!e.repeat) this.base = clamp(this.base + (e.code === 'KeyZ' ? -12 : 12), 12, 96);
      return true;
    }
    const i = KEYS.indexOf(e.code);
    if (i < 0) return false;
    if (e.repeat || this.held.has(e.code)) return true;
    const key = this.base + i;
    if (key <= 127) { this.held.set(e.code, key); this.send(0x90, key, 100); }
    return true;
  }
  up(e) {
    const key = this.held.get(e.code);
    if (key === undefined) return;
    this.held.delete(e.code);
    this.send(0x80, key, 0);
  }
  releaseAll() { for (const key of this.held.values()) this.send(0x80, key, 0); this.held.clear(); }

  showHeld(held) { for (const [k, { el }] of this.keys) el.classList.toggle('is-down', !!held[k]); }
  // kinds: 0 nothing, 1 plays, 2 switches; colours: [[low, high, css]] on the white keys
  showInstrument(kinds, colours) {
    this.band.replaceChildren();
    const white = this.w / 52;
    for (const [k, key] of this.keys) {
      if (kinds[k] && !isBlack(k)) place(make(kinds[k] === 1 ? 'is-plays' : 'is-switch', this.band), key.x, 0, white + 0.5, 4);
      else if (kinds[k]) place(make(kinds[k] === 1 ? 'is-plays' : 'is-switch', this.band), key.x, 0, key.w, 4);
      const tint = isBlack(k) ? null : colours.find(([lo, hi]) => k >= lo && k <= hi);
      key.el.style.setProperty('--tint', tint ? tint[2] : '#d8d7d2');
    }
    // The computer's keys start where the instrument has notes
    const plays = [...kinds.keys()].filter((k) => kinds[k] === 1);
    if (plays.length) {
      const mid = (plays[0] + plays.at(-1)) / 2;
      this.base = clamp(12 * Math.round((mid - 6) / 12), 12, 96);
      while (this.base < plays[0] && this.base + 12 <= plays.at(-1)) this.base += 12;
    }
  }
}
