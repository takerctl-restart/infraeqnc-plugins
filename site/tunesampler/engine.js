// Between the page and the sound: finds what an instrument needs, hands it to the audio thread, and passes notes and
// settings on. It knows nothing of the window.
import { extension, isSoundFont } from './files.js';

// The recordings of an instrument, whole and in memory: past this the browser's 4 GB for WebAssembly may not do
const MAX_BYTES = 1e9;
const GROWTH = { wav: 2, aif: 2, aiff: 2, flac: 4, ogg: 24, sf2: 1, sf3: 6 };   // in memory, at most, per byte of file
const MAX_MEMORY = 3.4e9;

export class TooLarge extends Error { constructor(bytes) { super('too large'); this.bytes = bytes; } }
export class Superseded extends Error {}

const here = (name) => new URL(name, import.meta.url);

export class Engine {
  common = { transpose: 0, velocity: 1, pan: 0, width: 1, output: 0 };
  voices = 64;
  tuning = null;
  on = {};          // values, held, load, program: called with what the audio thread reports
  node = null;
  turn = 0;

  constructor() {
    this.waiting = new Map();
    this.jobs = 0;
    this.worker = new Worker(here('worker.js'), { type: 'module' });
    this.workerReady = new Promise((ok, no) => {
      this.worker.onmessage = ({ data }) => {
        if (data.ready) { ok(); return; }
        const w = this.waiting.get(data.id);
        this.waiting.delete(data.id);
        'error' in data ? w.no(new Error(data.error)) : w.ok(data.result);
      };
      this.worker.onerror = (e) => no(new Error(e.message));
    });
  }
  async ask(job, args = {}, transfer = []) {
    await this.workerReady;
    return new Promise((ok, no) => {
      const id = ++this.jobs;
      this.waiting.set(id, { ok, no });
      this.worker.postMessage({ id, job, ...args }, transfer);
    });
  }

  // The instruments in a root: [{ path, name, from, inBank }]
  async add(root) { return this.ask('add', { root: root.path, files: await root.texts() }); }

  start() {
    this.started ??= (async () => {
      this.ctx = new AudioContext({ latencyHint: 'interactive' });
      const [module] = await Promise.all([
        fetch(here('tunesampler.wasm')).then((r) => { if (!r.ok) throw new Error(`${r.status} tunesampler.wasm`); return r.arrayBuffer(); }).then((b) => WebAssembly.compile(b)),
        this.ctx.audioWorklet.addModule(here('worklet.js')),
      ]);
      this.module = module;
    })().catch((err) => { this.started = null; throw err; });
    return this.started;
  }

  // The browser lets a page sound only after a click or a key on it; something dropped does not count. Until then the
  // audio thread does not even read an instrument. on.asleep(true) asks for that click.
  async awake() {
    if (this.ctx.state === 'running') return;
    const wake = () => this.ctx.resume();
    const events = ['pointerdown', 'pointerup', 'keydown'];
    for (const e of events) document.addEventListener(e, wake, true);
    const late = setTimeout(() => this.on.asleep?.(true), 400);
    try { await this.ctx.resume(); }
    finally {
      clearTimeout(late);
      for (const e of events) document.removeEventListener(e, wake, true);
      this.on.asleep?.(false);
    }
  }

  // Opens an instrument; the one before sounds until the new one is read. progress(0..1) while files arrive.
  // Gives what the window shows (ts_describe). Throws Superseded when another was asked for meanwhile.
  async open(root, path, { bank = -1, program = -1, controls = '' } = {}, progress = () => {}) {
    const turn = ++this.turn;
    const current = () => { if (turn !== this.turn) throw new Superseded(); };
    const ready = this.start();   // within the click that asked for it, so the browser lets it sound
    const needed = isSoundFont(path) ? [path] : await this.ask('needs', { path });
    current();
    const entries = needed.map((p) => root.find(p)).filter(Boolean);
    const size = entries.reduce((s, e) => s + e.size, 0);
    const memory = entries.reduce((s, e) => s + e.size * (GROWTH[extension(e.path)] ?? 1), 0);
    if (size > MAX_BYTES || memory > MAX_MEMORY) throw new TooLarge(size);
    // A few at a time
    const files = [];
    let got = 0, next = 0;
    await Promise.all(Array.from({ length: 6 }, async () => {
      while (next < entries.length) {
        const e = entries[next++];
        files.push([e.path, await e.bytes()]);
        current();
        got += e.size;
        progress(size ? got / size : 1);
      }
    }));
    const texts = isSoundFont(path) ? [] : (await root.texts()).map(([p, b]) => [p, b ? b.slice(0) : new ArrayBuffer(0)]);
    const sent = new Set(files.map(([p]) => p));
    for (const t of texts) if (!sent.has(t[0])) files.push(t);
    await this.awake();
    await ready;
    current();

    const node = new AudioWorkletNode(this.ctx, 'tunesampler', { numberOfInputs: 0, outputChannelCount: [2], processorOptions: { module: this.module } });
    let reply;
    try {
      reply = await new Promise((ok, no) => {
        node.onprocessorerror = () => no(new Error('the audio thread stopped'));
        node.port.onmessage = ({ data }) => (data.type === 'opened' ? ok(data) : data.type === 'failed' ? no(new Error(data.reason)) : null);
        node.port.postMessage({ type: 'open', files, path, bank, program, controls, common: this.common, voices: this.voices, tuning: this.tuning },
                              files.map(([, bytes]) => bytes));
      });
      if (!reply.ok) throw new Error('not an instrument that can be played');
      current();
    } catch (err) {
      node.port.postMessage({ type: 'leave', now: true });
      throw err;
    }
    this.node?.port.postMessage({ type: 'leave' });
    this.node = node;
    // Settings moved while it was read
    this.setCommon({}); this.setVoices(this.voices); this.setTuning(this.tuning);
    node.port.onmessage = ({ data }) => { if (node === this.node) this.on[data.type]?.(data); };
    node.onprocessorerror = () => this.on.stopped?.();
    node.connect(this.ctx.destination);
    return reply.info;
  }

  send(message) { this.node?.port.postMessage(message); }
  setCommon(change) { Object.assign(this.common, change); this.send({ type: 'common', ...this.common }); }
  setVoices(voices) { this.voices = voices; this.send({ type: 'voices', voices }); }
  setTuning(tuning) { this.tuning = tuning; this.send({ type: 'tuning', tuning }); }
  midi(...data) { this.ctx?.resume(); this.send({ type: 'midi', data }); }
}
