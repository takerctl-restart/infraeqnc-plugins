// TuneSampler's window for the demo page: the layout and behaviour of plugins/TuneSampler/Source/PluginEditor.cpp,
// drawn at its own 1070 x 680 and scaled down when the page is narrower. The library lives as long as the page.
import { make, place, knob, choice, button } from './ui.js';
import { baseName, extension } from './files.js';
import { Keyboard } from './keyboard.js';
import { Screen } from './screen.js';
import { TuningPanel } from './tuning.js';

const W = 1070, H = 680, PAD = 16, INNER = W - 2 * PAD, RIGHT_W = 170, TOP = 124, BODY_H = 414;
const TABS = ['Instrument', 'Tuning', 'Library'];
const TAB_TIPS = ['音源の画面と、どの音源にも共通のつまみです', '音階ごとの音の高さです', 'お気に入りと最近使った音源です'];
const STAR = (() => {   // JUCE's Path::addStar with five points
  const p = [];
  for (let i = 0; i < 10; i++) { const r = i % 2 ? 3.6 : 8, a = Math.PI * i / 5; p.push(`${(8 + r * Math.sin(a)).toFixed(2)},${(8 - r * Math.cos(a)).toFixed(2)}`); }
  return `<svg viewBox="-1 -1 18 18" aria-hidden="true"><polygon points="${p.join(' ')}"/></svg>`;
})();
const percent = (v) => `${Math.round(v * 100)} %`;
const signed = (v) => `${v > 0 ? '+' : ''}${v}`;
const MAX_RECENT = 30;

export class PluginWindow {
  // ask: { file(), folder() } open the page's choosers; open(root, path, options) opens an instrument
  constructor(parent, { engine, factory, ask, open }) {
    this.engine = engine;
    this.ask = ask;
    this.openInstrument = open;
    this.roots = [];          // [{ root, list }]: the folders of the Library
    this.favorites = [];      // [{ root, path }]
    this.recent = [];
    this.current = null;      // { root, path, info }
    this.own = true;
    this.source = 1;

    parent.classList.add('ts');
    this.fit = make('ts-fit', parent);
    const win = this.win = make('ts-window', this.fit);
    new ResizeObserver(() => {
      const z = Math.min(1, parent.clientWidth / W);
      win.style.zoom = String(z);
      this.fit.style.height = `${H * z}px`;
    }).observe(parent);

    const head = place(make('ix-head', win), PAD, 0, INNER, 40);
    make('ix-name', head, 'span', { textContent: 'TuneSampler' });
    make('ix-brand', head, 'span', { textContent: 'infræqnc' });
    this.buildBar();
    this.buildTabs();

    this.pages = TABS.map(() => place(make('', win), PAD, TOP, INNER, BODY_H));
    this.buildInstrument(this.pages[0]);
    this.tuning = new TuningPanel(this.pages[1], INNER, BODY_H, { engine, factory, changed: (t) => engine.setTuning(t) });
    engine.setTuning(this.tuning.now);
    this.buildLibrary(this.pages[2]);
    this.keyboard = new Keyboard(win, PAD, 548, INNER, 118, (status, key, velocity) => engine.midi(status, key, velocity));

    engine.on.values = ({ values }) => this.screen.update(values);
    engine.on.held = ({ held }) => this.keyboard.showHeld(held);
    engine.on.program = ({ bank, program }) => {
      const now = this.current;
      if (now?.info.presets.some((p) => p.bank === bank && p.program === program)) this.openInstrument(now.root, now.path, { bank, program });
    };
    this.showTab(0);
    this.showBar();
  }

  // ---------- the instrument bar ----------
  buildBar() {
    const bar = place(make('ts-instrument', this.win), PAD, 40, INNER, 38);
    this.name = make('ts-name', bar);
    this.about = make('ts-about', bar);
    this.presets = make('ts-menu ts-presets', bar, 'select', { hidden: true, title: 'SoundFont の中のどの音色を鳴らすかです' });
    this.presets.addEventListener('change', () => {
      const p = this.current.info.presets[this.presets.value];
      this.openInstrument(this.current.root, this.current.path, { bank: p.bank, program: p.program });
    });
    this.star = make('ts-star', bar, 'button', { type: 'button', innerHTML: STAR, title: 'お気に入りに入れると Library からすぐ開けます', onclick: () => this.toggleFavorite(this.current) });
    this.star.setAttribute('aria-label', 'お気に入り');
    const arrow = (cls, points, tip, step) => {
      const b = make(`ts-arrow ${cls}`, bar, 'button', { type: 'button', title: tip, innerHTML: `<svg viewBox="0 0 12 12" aria-hidden="true"><polygon points="${points}"/></svg>`, onclick: () => this.step(step) });
      b.setAttribute('aria-label', tip.replace(/です$/, ''));
      return b;
    };
    this.previous = arrow('', '1,6 11,1 11,11', '同じフォルダーの前の音源です', -1);
    this.next = arrow('', '11,6 1,1 1,11', '同じフォルダーの次の音源です', 1);
    button(bar, 'Open...', '鳴らす音源のファイルです', () => this.ask.file()).classList.add('ts-open');
  }
  // loading: null, or 0..1 of the files that have arrived
  showBar(loading = null) {
    const now = this.opening ?? this.current;
    this.name.textContent = now ? this.title(now).name : 'No instrument';
    let about = '';
    if (now) {
      const { from, inBank, name } = this.title(now);
      about = loading !== null || !now.info ? `読み込み中${loading > 0 && loading < 1 ? ` ${percent(loading)}` : ''}`
        : `${extension(now.path) === 'dspreset' ? 'DecentSampler' : extension(now.path).toUpperCase()} · ${now.info.regions} 個の音`;
      if (inBank && from !== name) about = `${from} · ${about}`;
    }
    this.about.textContent = about;
    const presets = this.current?.info.presets ?? [];
    this.presets.hidden = !presets.length || !!this.opening && this.opening.path !== this.current?.path;
    this.star.disabled = !this.current;
    this.star.setAttribute('aria-pressed', String(!!this.current && this.isFavorite(this.current)));
    this.previous.disabled = this.next.disabled = !this.canStep;
  }
  fillPresets() {
    const { presets, bank, program } = this.current.info;
    this.presets.replaceChildren();
    const banks = new Map();
    presets.forEach((p, i) => {
      if (!banks.has(p.bank)) banks.set(p.bank, make('', null, 'optgroup', { label: `Bank ${p.bank}` }));
      make('', banks.get(p.bank), 'option', { value: String(i), textContent: `${String(p.program).padStart(3, '0')}  ${p.name}`, selected: p.bank === bank && p.program === program });
    });
    this.presets.append(...(banks.size === 1 ? [...banks.values()][0].children : banks.values()));
  }

  title({ root, path }) {
    const known = this.roots.find((r) => r.root === root)?.list.find((i) => i.path === path);
    if (known) return known;
    const folder = path.slice(0, path.lastIndexOf('/'));
    return { name: baseName(path).replace(/\.[^.]+$/, ''), from: folder === root.path ? root.name : baseName(folder), inBank: false };
  }
  async step(by) {
    const { root, path } = this.current, to = await this.engine.ask('neighbour', { path, step: by });
    if (to && to !== path) this.openInstrument(root, to);
  }

  // The page says what became of an instrument it was asked to open
  loading(root, path, share = 0) { this.opening = { root, path }; this.showBar(share); }
  notOpened() { this.opening = null; this.showBar(); }
  async opened(root, path, info) {
    this.opening = null;
    const other = this.current?.path !== path;
    this.current = { root, path, info };
    this.fillPresets();
    this.recent = [{ root, path }, ...this.recent.filter((r) => r.path !== path)].slice(0, MAX_RECENT);
    this.canStep = !other && this.canStep;
    this.showBar();
    this.showLibrary();
    this.keyboard.showInstrument(info.keys, info.screen?.keyColours ?? []);
    await this.showScreen();
    if (other) {
      const beside = await this.engine.ask('neighbour', { path, step: 1 });
      if (this.current.path !== path) return;
      this.canStep = !!beside && beside !== path;
      this.showBar();
    }
  }

  // ---------- the tabs ----------
  buildTabs() {
    const row = place(make('ts-tabs', this.win), PAD, 84, INNER, 31);
    row.setAttribute('role', 'tablist');
    this.tabs = TABS.map((n, i) => {
      const t = make('', row, 'button', { type: 'button', textContent: n, title: TAB_TIPS[i], onclick: () => this.showTab(i) });
      t.setAttribute('role', 'tab');
      return t;
    });
    this.screenChoice = choice(row, ['Screen', 'List'], ['音源の作者が作った画面です', '音源のつまみをすべて並べます。\n作者の画面にないつまみもあります'],
                               (i) => { this.own = i === 0; this.showScreen(); });
    this.screenChoice.classList.add('ts-screen-choice');
  }
  showTab(i) {
    this.tab = i;
    this.tabs.forEach((t, k) => t.setAttribute('aria-selected', String(k === i)));
    this.pages.forEach((p, k) => { p.hidden = k !== i; });
    this.showScreenChoice();
  }
  showScreenChoice() {
    this.screenChoice.hidden = this.tab !== 0 || !this.both;
    this.screenChoice.show(this.own ? 0 : 1);
  }

  // ---------- Instrument ----------
  buildInstrument(page) {
    const w = INNER - RIGHT_W - 24;
    this.screen = new Screen(page, w, BODY_H, {
      picture: async (path) => {
        const e = this.current.root.find(path);
        if (!e) return null;
        const img = new Image();
        img.src = await e.url();
        await img.decode();
        return img;
      },
      control: (element, axis, value) => this.engine.send({ type: 'control', element, axis, value }),
      controller: (element, value) => this.engine.send({ type: 'controller', element, value }),
    });
    this.card = place(make('ts-card', page), 0, 0, w, BODY_H);
    make('', this.card, 'strong', { textContent: 'No instrument' });

    const { engine } = this, common = (key) => (v) => engine.setCommon({ [key]: v });
    const columns = [
      ['Voice', [
        ['Voices', { min: 1, max: 256, whole: true, value: 64, reset: 64, text: String, set: (v) => engine.setVoices(v) }, '同時に鳴らせる音の数です。足りないと古い音から消えます'],
        ['Transpose', { min: -24, max: 24, whole: true, value: 0, reset: 0, text: signed, set: common('transpose') }, '弾いた鍵から何半音ずらして鳴らすかです'],
        ['Velocity', { min: 0, max: 1, step: 0.01, value: 1, reset: 1, unit: 'pct', text: percent, set: common('velocity') }, '弾く強さをどれだけ音に反映するかです。0 % ではいつも一番強く鳴ります'],
      ]],
      ['Output', [
        ['Pan', { min: -1, max: 1, step: 0.01, value: 0, reset: 0, unit: 'pct', text: (v) => { const p = Math.round(v * 100); return p === 0 ? 'C' : p < 0 ? `L${-p}` : `R${p}`; }, set: common('pan') }, '左右の釣り合いです'],
        ['Width', { min: 0, max: 1, step: 0.01, value: 1, reset: 1, unit: 'pct', text: percent, set: common('width') }, '左右の広がりです。0 % で左右は同じ音になります'],
        ['Output', { min: -48, max: 12, step: 0.1, value: 0, reset: 0, text: (v) => `${(Math.abs(v) < 0.05 ? 0 : v).toFixed(1)} dB`, set: common('output') }, '出力の音量です'],
      ]],
    ];
    const step = (BODY_H - 22) / 3;
    columns.forEach(([name, knobs], c) => {
      const x = INNER - RIGHT_W + c * RIGHT_W / 2;
      place(make('ts-title is-centred', page, 'h3', { textContent: name }), x, 0, RIGHT_W / 2, 22);
      knobs.forEach(([n, spec, tip], i) => place(knob(page, n, spec, { tip }).el, x, 22 + i * step + (step - 78) / 2, RIGHT_W / 2, 78));
    });
    place(make('ts-rule', page), INNER - RIGHT_W / 2, 4, 1, BODY_H - 4);
  }
  async showScreen() {
    const now = this.current, screen = now.info.screen;
    const both = await this.screen.show(screen, this.own);
    if (both === null || now !== this.current) return;
    this.both = both;
    this.card.hidden = !!screen;
    // Without a screen of its own, a card with what was loaded
    this.card.replaceChildren();
    make('', this.card, 'strong', { textContent: this.title(now).name });
    make('', this.card, 'span', { textContent: this.about.textContent });
    this.showScreenChoice();
    this.engine.send({ type: 'again' });   // the controls' values, for what was just drawn
  }

  // ---------- Library ----------
  buildLibrary(page) {
    place(make('ts-title', page, 'h3', { textContent: 'Library' }), 0, 0, 220, 22);
    this.sources = place(make('ts-list', page), 0, 22, 220, BODY_H - 22 - 32);
    place(button(page, 'Add Folder', '音源を探す場所として左の一覧に加えます', () => this.ask.folder()), 0, BODY_H - 26, 108, 26);
    this.remove = place(button(page, 'Remove', '選んでいるフォルダーを一覧から外します。ファイルは消えません', () => { this.roots.splice(this.source - 2, 1); this.source = 0; this.showLibrary(); }), 112, BODY_H - 26, 108, 26);
    this.sourceName = place(make('ts-title', page, 'h3'), 236, 0, INNER - 236, 22);
    this.files = place(make('ts-list ts-files', page), 236, 22, INNER - 236, BODY_H - 22);
    this.showLibrary();
  }
  // A folder the visitor gave (or one of the page's): list comes from the plugin's own code
  addRoot(root, list) {
    this.roots.push({ root, list });
    this.source = this.roots.length + 1;
    this.showLibrary();
  }
  isFavorite({ path }) { return this.favorites.some((f) => f.path === path); }
  toggleFavorite(item) {
    this.favorites = this.isFavorite(item) ? this.favorites.filter((f) => f.path !== item.path) : [...this.favorites, { root: item.root, path: item.path }];
    this.showBar();
    this.showLibrary();
  }
  showLibrary() {
    const names = ['Favorites', 'Recent', ...this.roots.map((r) => r.root.name)];
    this.sources.replaceChildren(...names.map((n, i) => {
      const row = make(`ts-row${i === 1 ? ' is-last' : ''}`, null, 'button', { type: 'button', textContent: n, onclick: () => { this.source = i; this.showLibrary(); } });
      row.setAttribute('aria-selected', String(i === this.source));
      return row;
    }));
    this.remove.disabled = this.source < 2;
    this.sourceName.textContent = names[this.source];
    const items = this.source === 0 ? this.favorites : this.source === 1 ? this.recent
      : this.roots[this.source - 2].list.map((i) => ({ root: this.roots[this.source - 2].root, path: i.path }));
    this.files.replaceChildren(...items.map((item) => {
      const row = make('ts-row', null, 'div'), { name, from } = this.title(item);
      row.setAttribute('aria-selected', String(item.path === this.current?.path));
      const star = make('ts-star', row, 'button', { type: 'button', innerHTML: STAR, onclick: () => this.toggleFavorite(item) });
      star.setAttribute('aria-label', 'お気に入り');
      star.setAttribute('aria-pressed', String(this.isFavorite(item)));
      const open = make('ts-file', row, 'button', { type: 'button', onclick: () => this.openInstrument(item.root, item.path) });
      make('', open, 'span', { textContent: name });
      make('ts-from', open, 'span', { textContent: from });
      return row;
    }));
    if (!items.length) make('ts-empty', this.files, 'p', { textContent: ['音源の星を押すとここに並びます', '開いた音源がここに並びます', 'このフォルダーに開ける音源はありません'][Math.min(this.source, 2)] });
  }
}
