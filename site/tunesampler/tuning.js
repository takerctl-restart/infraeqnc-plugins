// The Tuning tab, as plugins/TuneSampler/Source/TuningPanel.cpp: the presets at the left, the way of tuning and its
// controls at the right, and under them one octave of the result against equal temperament. The figures come from the
// plugin's own code (engine.ask 'tuning').
import { make, place, choice, menu, button, pluginOnly, bindValue, clamp } from './ui.js';

const NOTES = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'];
const MODES = ['Scale', 'EDO', 'Scala', 'Chord'], SCALE = 0, EDO = 1, SCALA = 2, CHORD = 3;
const MODE_TIPS = ['12 の音それぞれの高さをずらします', '1 オクターブを等しい幅に分けます', 'Scala ファイルの音階で鳴らします', '和音が濁らないよう弾くたびに合わせます'];
const RANGE = 50;     // cents shown up and down
const LIST_W = 220;

// A bar with its value written on it
function bar(parent, name, x, y, w, h, tip, spec) {
  const el = place(make('ts-bar', parent, 'div', { title: tip }), x, y, w, h), fill = make('', el), text = make('', el, 'span');
  el.setAttribute('aria-label', name);
  const at = (e) => { const r = el.getBoundingClientRect(); return (e.clientX - r.left) / r.width; };
  return bindValue(el, spec, (n, t) => { fill.style.width = `${n * 100}%`; text.textContent = t; }, { at });
}

export class TuningPanel {
  constructor(parent, w, h, { engine, factory, changed }) {
    this.el = make('ts-tuning', parent);
    this.engine = engine;
    this.factory = factory;
    this.changed = changed;
    this.now = structuredClone(factory[0]);
    const el = this.el;

    place(make('ts-title', el, 'h3', { textContent: 'Tunings' }), 0, 0, LIST_W, 22);
    const list = place(make('ts-list', el), 0, 22, LIST_W, h - 22 - 32);
    list.setAttribute('role', 'listbox');
    list.setAttribute('aria-label', 'Tunings');
    make('ts-heading', list, 'div', { textContent: 'Factory' });
    this.rows = factory.map((s) => {
      // Root and A4 belong to the playing, not to the preset
      const row = make('ts-row', list, 'button', { type: 'button', textContent: s.name, onclick: () => this.set({ ...structuredClone(s), root: this.now.root, a4: this.now.a4 }) });
      row.setAttribute('role', 'option');
      return row;
    });
    const bw = (LIST_W - 8) / 3;
    [['Save', '今の音律を .scl ファイルとして残します'], ['Delete', '選んでいる自作の音律を消します'], ['Folder', '音律の保存先のフォルダーを開きます']]
      .forEach(([n, t], i) => place(pluginOnly(el, n, t), i * (bw + 4), h - 26, bw, 26));

    const x0 = LIST_W + 24, rw = w - x0, a4X = w - 120, rootX = a4X - 34 - 16 - 68;
    this.modes = place(choice(el, MODES, MODE_TIPS, (i) => this.change({ mode: i })), x0, 0, 288, 28);
    place(make('ts-label', el, 'span', { textContent: 'Root' }), rootX - 44, 0, 38, 28);
    this.root = place(menu(el, NOTES, (i) => this.set({ ...this.now, root: i })), rootX, 0, 68, 28);
    this.root.title = '音階の始まりの音です。この音は普段の高さのままです';
    this.root.setAttribute('aria-label', 'Root');
    place(make('ts-label', el, 'span', { textContent: 'A4' }), a4X - 34, 0, 28, 28);
    this.a4 = bar(el, 'A4', a4X, 0, 120, 28, '全体の基準の高さです',
                  { min: 415, max: 466, step: 0.1, value: 440, reset: 440, text: (v) => `${v.toFixed(1)} Hz`, set: (v) => this.set({ ...this.now, a4: v }) });

    const top = 42;
    this.barsW = rw; this.barsH = h - top - 56 - 12;
    this.bars = place(make('ts-cents', el, 'canvas', { title: 'その音を何セント上げ下げするかです' }), x0, top, rw, this.barsH);
    this.bindBars();
    this.edo = place(make('', el), x0, top, rw, 26);
    place(make('ts-label', this.edo, 'span', { textContent: 'Steps' }), 0, 0, 48, 26);
    this.steps = bar(this.edo, 'Steps', 56, 0, 220, 26, '1 オクターブをいくつに分けるかです',
                     { min: 5, max: 72, whole: true, value: 19, reset: 19, text: String, set: (v) => this.change({ steps: v }) });
    const file = make('vh', el, 'input', { type: 'file', accept: '.scl', tabIndex: -1 });
    file.addEventListener('change', () => { const f = file.files[0]; if (f) this.openScl(f); file.value = ''; });
    this.scala = place(button(el, 'Open .scl...', '使う .scl ファイルです', () => file.click()), x0, top, 140, 26);
    this.seventh = place(make('lamp', el, 'button', { type: 'button', textContent: '7th as 7/4', title: '短 7 度をよりよく溶け合う 7/4 にします',
                                                      onclick: () => this.change({ seventh: !this.now.seventh }) }), x0, top, 200, 26);
    this.words = place(make('ts-tuning-words', el, 'p'), x0, top + 40, rw, 60);
    this.ruler = place(make('ts-ruler', el), x0, h - 56, rw, 56);
    this.refresh();
  }

  // An edit leaves the preset it came from
  change(part) { this.set({ ...this.now, ...part, name: 'Custom' }); }
  set(next) {
    this.now = next;
    this.changed(next);
    this.refresh();
  }
  async openScl(file) {
    const next = { ...this.now, mode: SCALA, scl: await file.text(), name: file.name.replace(/\.scl$/i, '') };
    if ((await this.engine.ask('tuning', { tuning: next })).sclOk) this.set(next);
    else this.words.textContent = `${file.name} は Scala の音階として読めません`;
  }

  async refresh() {
    const s = this.now;
    this.rows.forEach((r, i) => r.setAttribute('aria-selected', String(this.factory[i].name === s.name)));
    this.modes.show(s.mode);
    this.root.selectedIndex = s.root;
    this.root.disabled = s.mode !== EDO && s.mode !== SCALA;   // it matters where a scale starts from it
    this.a4.show(s.a4);
    this.steps.show(s.steps);
    this.seventh.setAttribute('aria-pressed', String(s.seventh));
    this.bars.hidden = s.mode !== SCALE;
    this.edo.hidden = s.mode !== EDO;
    this.scala.hidden = s.mode !== SCALA;
    this.seventh.hidden = s.mode !== CHORD;
    this.drawBars();
    const info = await this.engine.ask('tuning', { tuning: s });
    if (s !== this.now) return;
    this.words.textContent = s.mode === EDO ? `1 step = ${(1200 / s.steps).toFixed(2)} cents`
      : s.mode === SCALA ? (info.sclOk ? `${info.description}\n${info.degrees} 音 · 周期 ${info.period.toFixed(2)} cents` : '.scl ファイルを開くと、その音階で鳴ります')
      : s.mode === CHORD ? '新しく弾いた音を、押さえている一番低い音に対して純正の響きに合わせます。\n鳴っている音の高さは変わりません' : '';
    const first = s.mode === EDO || s.mode === SCALA ? s.root : 0, x = (c) => 16 + (c / 1200) * (this.barsW - 32);
    this.ruler.replaceChildren();
    for (let i = 0; i <= 12; i++) {
      place(make('ts-tick', this.ruler), x(100 * i) - 0.5, 8, 1, 20);
      place(make('ts-tick-name', this.ruler, 'span', { textContent: NOTES[(first + i) % 12] }), x(100 * i) - 20, 34, 40, 16);
    }
    for (const c of info.marks) if (c >= -0.5 && c <= 1200.5) place(make('ts-mark', this.ruler), x(c) - 1, 12, 2, 14);
  }

  bindBars() {
    const at = (e) => {
      const r = this.bars.getBoundingClientRect();
      return { column: clamp(Math.floor((e.clientX - r.left) / r.width * 12), 0, 11), y: (e.clientY - r.top) / r.height * this.barsH };
    };
    const put = (column, v) => { const cents = [...this.now.cents]; cents[column] = v; this.change({ cents }); };
    let column = -1;   // the one the drag started in, wherever it goes
    const move = (e) => {
      const half = (this.barsH - 36) / 2;
      put(column, Math.round(10 * clamp((18 + half - at(e).y) / half * RANGE, -RANGE, RANGE)) / 10);
    };
    this.bars.addEventListener('pointerdown', (e) => {
      if (e.button) return;
      this.bars.setPointerCapture(e.pointerId);
      column = at(e).column;
      move(e);
    });
    this.bars.addEventListener('pointermove', (e) => { if (column >= 0) move(e); });
    for (const t of ['pointerup', 'pointercancel']) this.bars.addEventListener(t, () => { column = -1; });
    this.bars.addEventListener('dblclick', (e) => put(at(e).column, 0));
  }
  drawBars() {
    if (this.bars.hidden) return;
    const dpr = 2, w = this.barsW, h = this.barsH, g = this.bars.getContext('2d'), css = getComputedStyle(document.documentElement);
    const c = (n) => css.getPropertyValue(`--ix-${n}`).trim();
    this.bars.width = w * dpr; this.bars.height = h * dpr;
    g.scale(dpr, dpr);
    const top = 18, ph = h - 36, mid = top + ph / 2, cw = w / 12;
    const box = (colour, ...r) => { g.fillStyle = c(colour); g.fillRect(...r); };
    const word = (colour, font, text, x, y) => { g.fillStyle = c(colour); g.font = `${font} system-ui, sans-serif`; g.fillText(text, x, y); };
    box('display', 0, top, w, ph);
    for (const v of [-25, 25]) box('grid', 0, Math.floor(mid - v / RANGE * ph / 2), w, 1);
    box('face-line', 0, Math.floor(mid), w, 1);
    g.textAlign = 'center'; g.textBaseline = 'middle';
    this.now.cents.forEach((v, i) => {
      const bh = Math.max(1, Math.abs(clamp(v, -RANGE, RANGE)) / RANGE * ph / 2);
      box('lamp-on', (i + 0.25) * cw, v >= 0 ? mid - bh : mid, cw / 2, bh);
      word(v === 0 ? 'dim' : 'text', '11px', `${v > 0 ? '+' : ''}${v.toFixed(Math.abs(v - Math.round(v)) < 0.05 ? 0 : 1)}`, (i + 0.5) * cw, 8);
      word('dim', '700 12px', NOTES[i], (i + 0.5) * cw, h - 8);
    });
  }
}
