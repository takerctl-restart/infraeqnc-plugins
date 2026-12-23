// The demo page of TuneSampler: choosing an instrument (one of the page's two, or the visitor's own), a phrase to hear
// it without playing, the computer's keys and MIDI, and the load. The window itself is window.js, the sound engine.js.
import { Engine, TooLarge, Superseded } from './engine.js';
import { fromDrop, fromFiles, fromFolder, fromSite, isAudio, isInstrument, isSoundFont } from './files.js';
import { PluginWindow } from './window.js';

const root = document.querySelector('.ts-demo');
const $ = (sel) => root.querySelector(sel);
const message = $('.ts-message'), playButton = $('.play'), load = $('.ts-load'), chooser = $('.ts-choose-file'), folderChooser = $('.ts-choose-folder');
const say = (text) => { message.textContent = text; };

const engine = new Engine();
const win = new PluginWindow($('.plugin'), {
  engine, factory: await engine.ask('factory'),
  ask: { file: () => chooser.click(), folder: () => folderChooser.click() },
  open,
});

// ---------- opening ----------
async function open(from, path, options = {}) {
  say('');
  win.loading(from, path);
  try {
    const info = await engine.open(from, path, options, (share) => win.loading(from, path, share));
    await win.opened(from, path, info);
    playButton.disabled = false;
    if (playing) startPhrase();
  } catch (err) {
    if (err instanceof Superseded) return;
    win.notOpened();
    console.error(err);
    say(err instanceof TooLarge ? `この音源は録音が ${(err.bytes / 1e9).toFixed(1)} GB あり、ブラウザのメモリに載りきりません。プラグインでは鳴らせます`
      : /^\d+ |fetch/i.test(err.message) ? '見本の音源をダウンロードできませんでした。通信を確かめて、もう一度押してください'
      : `${path.split('/').pop()} を読み込めませんでした。ファイルが壊れているか、対応していない形式です`);
  }
}

// What the visitor gave: into the Library, and the first instrument opens when it is the only one
async function take(given) {
  engine.start().catch(() => {});   // within the click or drop, so the browser lets it sound
  let from, list;
  try {
    from = await given;
    list = await engine.add(from);
  } catch (err) {
    console.error(err);
    say('ファイルを読み取れませんでした。ファイルが移動されていないか確かめて、もう一度選んでください');
    return;
  }
  const audio = [...from.entries.keys()].filter(isAudio);
  if (!list.length && !audio.length) { say('開ける音源がありません。SFZ、SF2、SF3、DecentSampler、WAV、FLAC、OGG、AIFF を開けます'); return; }
  const apart = list.length && !audio.length && list.every((i) => !isSoundFont(i.path));
  if (apart) { say('SFZ と DecentSampler の音源は、録音が別のファイルになっています。録音も入っているフォルダーを選んでください'); return; }
  say('');
  if (list.length) win.addRoot(from, list);
  if (list.length > 1) win.showTab(2);
  else await open(from, list[0]?.path ?? audio.sort()[0]);
}

for (const [input, make] of [[chooser, fromFiles], [folderChooser, fromFolder]]) {
  input.addEventListener('change', () => {
    if (input.files.length) take(make(input.files));
    input.value = '';   // so the same can be chosen again
  });
}
$('.ts-own-folder').addEventListener('click', () => folderChooser.click());
$('.ts-own-file').addEventListener('click', () => chooser.click());

const samples = new Map();
for (const b of root.querySelectorAll('[data-sample]')) {
  b.addEventListener('click', async () => {
    engine.start().catch(() => {});
    const { sample, name } = b.dataset;
    try {
      let s = samples.get(sample);
      if (!s) {
        const from = await fromSite(name, new URL(`instruments/${sample}/`, import.meta.url));
        s = { from, list: await engine.add(from) };
        samples.set(sample, s);
      }
      if (!win.roots.some((r) => r.root === s.from)) win.addRoot(s.from, s.list);
      win.showTab(0);
      // A bank lists the instrument itself; the other SFZ files are its parts
      await open(s.from, (s.list.find((i) => i.inBank) ?? s.list.find((i) => isInstrument(i.path))).path);
    } catch (err) {
      console.error(err);
      say('見本の音源をダウンロードできませんでした。通信を確かめて、もう一度押してください');
    }
  });
}

let over = 0;
root.addEventListener('dragenter', (e) => { e.preventDefault(); over++; root.classList.add('is-over'); });
root.addEventListener('dragover', (e) => e.preventDefault());
root.addEventListener('dragleave', () => { if (--over <= 0) { over = 0; root.classList.remove('is-over'); } });
root.addEventListener('drop', (e) => {
  e.preventDefault();
  over = 0;
  root.classList.remove('is-over');
  take(fromDrop(e.dataTransfer));
});

// ---------- the phrase ----------
let playing = false;
// C, F and G in broken chords, then C held: [beat, length, semitones over the lowest C, velocity]
const PHRASE = [
  ...[0, 4, 7, 12, 7, 4].map((n, i) => [i / 2, 0.5, n, i % 2 ? 78 : 96]), [3, 1, 0, 90], [3, 1, 7, 84],
  ...[5, 9, 12, 17, 12, 9].map((n, i) => [4 + i / 2, 0.5, n, i % 2 ? 78 : 96]), [7, 1, 5, 90], [7, 1, 12, 84],
  ...[7, 11, 14, 19, 14, 11].map((n, i) => [8 + i / 2, 0.5, n, i % 2 ? 80 : 100]), [11, 1, 7, 92], [11, 1, 14, 86],
  ...[0, 4, 7, 12].map((n) => [12, 3, n, 92]),
];
const BEAT = 0.56, BEATS = 16;
function startPhrase() {
  const keys = win.current.info.keys, plays = (k) => keys[k] === 1;
  const events = [];
  for (const [at, long, n, velocity] of PHRASE) {
    // A key the instrument does not play goes to the octave where it does
    const key = [0, -12, 12, -24, 24].map((o) => win.keyboard.base + n + o).find(plays);
    if (key === undefined) continue;
    events.push([at * BEAT, key, velocity], [(at + long) * BEAT - 0.03, key, 0]);
  }
  events.sort((a, b) => a[0] - b[0]);
  engine.send({ type: 'play', events, length: BEATS * BEAT });
}
function togglePhrase() {
  if (playButton.disabled) return;
  playing = !playing;
  playButton.setAttribute('aria-pressed', String(playing));
  playButton.setAttribute('aria-label', playing ? '停止' : '見本のフレーズを再生');
  engine.ctx?.resume();
  if (playing) startPhrase(); else engine.send({ type: 'stop' });
}
playButton.addEventListener('click', togglePhrase);

// ---------- the computer's keys ----------
// After a click the keys go back to playing: Space is the phrase, not the same button again
root.addEventListener('click', (e) => { if (e.detail > 0) e.target.closest('button')?.blur(); });
root.addEventListener('change', (e) => { if (e.target.matches('select')) e.target.blur(); });
const typing = (e) => e.ctrlKey || e.metaKey || e.altKey || e.target.closest?.('input, select, textarea');
document.addEventListener('keydown', (e) => {
  if (typing(e)) return;
  if (e.code === 'Space') {
    if (e.target.closest('button, a')) return;   // a focused button handles its own Space
    e.preventDefault();
    if (!e.repeat) togglePhrase();
  } else if (win.keyboard.down(e)) e.preventDefault();
});
document.addEventListener('keyup', (e) => win.keyboard.up(e));
window.addEventListener('blur', () => win.keyboard.releaseAll());

// ---------- a MIDI keyboard ----------
const midiButton = $('.ts-midi');
if (navigator.requestMIDIAccess) {
  midiButton.hidden = false;
  midiButton.addEventListener('click', async () => {
    let access;
    try { access = await navigator.requestMIDIAccess(); }
    catch { say('ブラウザが MIDI 機器の使用を許可していません。サイトの設定で許可してください'); return; }
    const listen = () => {
      const inputs = [...access.inputs.values()];
      for (const i of inputs) i.onmidimessage = ({ data }) => { if (data[0] < 0xf0) engine.midi(...data); };
      midiButton.textContent = inputs.length ? `MIDI：${inputs.map((i) => i.name).join('、')}` : 'MIDI 鍵盤が見つかりません';
    };
    access.onstatechange = listen;
    listen();
  });
}

// ---------- the load ----------
let shown = null;
engine.on.load = ({ load: now }) => {
  shown = shown === null ? now : shown + 0.5 * (now - shown);
  load.textContent = `${Math.round(shown * 100)} %`;
};
engine.on.asleep = (asleep) => say(asleep ? 'ページのどこかをクリックしてください。ブラウザは、クリックされるまで音を出しません' : '');
engine.on.stopped = () => say('音の処理が止まりました。音源を開き直してください');
root.dataset.ready = '';
