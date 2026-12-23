// Plays one instrument in the audio thread. The page makes a new processor for each instrument it opens (engine.js),
// so the memory of the one before is given back.
import './shim.js';
import createTuneSampler from './tunesampler.js';

const STATE_EVERY = 20;   // blocks of 128 frames between two reports of the controls and keys: about 19 a second
const FADE = 0.01;        // seconds, when this instrument makes way for another

function clear(FS, folder) {
  if (!FS.analyzePath(folder).exists) return;
  for (const name of FS.readdir(folder)) {
    if (name === '.' || name === '..') continue;
    const path = `${folder}/${name}`;
    if (FS.isDir(FS.stat(path).mode)) clear(FS, path); else FS.unlink(path);
  }
}

class TuneSamplerProcessor extends AudioWorkletProcessor {
  constructor({ processorOptions }) {
    super();
    this.wasm = processorOptions.module;
    this.alive = true;
    this.gain = 1;
    this.fading = false;
    this.held = new Uint8Array(128);
    this.heldChanged = false;
    this.phrase = null;       // { events: [[frame, key, velocity]], length, at, next }; velocity 0 ends a note
    this.phraseKeys = new Set();
    this.blocks = 0;
    this.last = null;         // the control values last reported
    this.busy = 0; this.since = 0;
    this.port.onmessage = ({ data }) => {
      this[data.type](data)?.catch?.((err) => this.port.postMessage({ type: 'failed', reason: String(err?.message ?? err) }));
    };
  }

  // ---------- from the page ----------
  async open({ files, path, bank, program, controls, common, voices, tuning }) {
    const m = await createTuneSampler({
      print: () => {}, printErr: () => {},
      instantiateWasm: (imports, done) => {
        const instance = new WebAssembly.Instance(this.wasm, imports);
        done(instance, this.wasm);
        return instance.exports;
      },
    });
    for (const [name, bytes] of files) {
      const cut = name.lastIndexOf('/');
      m.FS.mkdirTree(name.slice(0, cut));
      m.FS.createDataFile(name.slice(0, cut), name.slice(cut + 1), new Uint8Array(bytes), true, true, true);
    }
    this.m = m;
    this.common(common);
    this.tuning({ tuning });
    const ok = m.ccall('ts_open', 'number', ['string', 'number', 'number', 'string', 'number', 'number'],
                       [path, bank, program, controls, sampleRate, voices]);
    for (const [name] of files) m.FS.unlink(name);   // the sounds are in memory now
    clear(m.FS, '/cache');                            // and so are those taken out of a SoundFont
    const info = JSON.parse(m.ccall('ts_describe', 'string', [], []));
    this.ready = ok === 1;
    this.port.postMessage({ type: 'opened', ok: this.ready, info });
  }
  common({ transpose, velocity, pan, width, output }) {
    this.m._ts_common(transpose, velocity, pan, width, output);
  }
  again() { this.last = null; }   // report every value: the window was drawn anew
  voices({ voices }) { this.m._ts_voices(voices); }
  tuning({ tuning }) { this.m.ccall('ts_tuning', null, ['string'], [JSON.stringify(tuning)]); }
  control({ element, axis, value }) { this.m._ts_control(element, axis, value); }
  // A control moved on the maker's screen, by its controller's value
  controller({ element, value }) { this.m._ts_control(element, 0, this.m._ts_element_value(element, value)); }
  midi({ data }) {
    const [status, a = 0, b = 0] = data;
    if (this.ready && status >= 0x80 && status < 0xf0) this.note(status, a & 0x7f, b & 0x7f, 0);
  }
  play({ events, length }) {
    this.stop();
    this.phrase = { events: events.map(([t, key, vel]) => [Math.round(t * sampleRate), key, vel]), length: Math.round(length * sampleRate), at: 0, next: 0 };
  }
  stop() {
    this.phrase = null;
    for (const key of this.phraseKeys) this.note(0x80, key, 0, 0);
    this.phraseKeys.clear();
  }
  leave({ now }) { if (now || !this.ready) { this.ready = false; this.alive = false; } else this.fading = true; }

  // ---------- playing ----------
  note(status, a, b, frame) {
    const kind = status & 0xf0;
    if (kind === 0x90 || kind === 0x80) { this.held[a] = kind === 0x90 && b > 0 ? 1 : 0; this.heldChanged = true; }
    if (kind === 0xb0 && (a === 120 || a === 123)) { this.held.fill(0); this.heldChanged = true; }
    this.m._ts_midi(status, a, b, frame);
  }

  step(frames) {
    const p = this.phrase;
    let done = 0;
    while (done < frames) {
      const len = Math.min(frames - done, p.length - p.at);
      for (; p.next < p.events.length && p.events[p.next][0] < p.at + len; p.next++) {
        const [at, key, vel] = p.events[p.next];
        this.note(vel ? 0x90 : 0x80, key, vel, done + at - p.at);
        vel ? this.phraseKeys.add(key) : this.phraseKeys.delete(key);
      }
      p.at += len;
      done += len;
      if (p.at >= p.length) { p.at = 0; p.next = 0; }
    }
  }

  process(_, [out]) {
    if (!this.ready || !out.length) return this.alive;
    const n = out[0].length, m = this.m;
    const start = Date.now();   // whole milliseconds, but right on average over many blocks
    if (this.phrase) this.step(n);
    m._ts_render(n);
    out.forEach((channel, c) => { const at = m._ts_output(Math.min(c, 1)) >> 2; channel.set(m.HEAPF32.subarray(at, at + n)); });
    this.busy += Date.now() - start;
    this.since += n;
    if (this.fading) {
      const step = 1 / (FADE * sampleRate);
      for (let i = 0; i < n; i++) { this.gain = Math.max(0, this.gain - step); for (const channel of out) channel[i] *= this.gain; }
      if (this.gain === 0) { this.ready = false; this.alive = false; this.port.close(); return false; }
    }
    const program = m._ts_program();
    if (program >= 0) this.port.postMessage({ type: 'program', bank: program >> 7, program: program & 127 });
    if (++this.blocks % STATE_EVERY === 0) this.report();
    return this.alive;
  }

  report() {
    const at = this.m._ts_values() >> 2, count = this.m._ts_values_count();
    const now = this.m.HEAPF32.subarray(at, at + count);
    if (!this.last || this.last.length !== count || now.some((v, i) => v !== this.last[i])) {
      this.last = now.slice();
      this.port.postMessage({ type: 'values', values: this.last });
    }
    if (this.heldChanged) { this.heldChanged = false; this.port.postMessage({ type: 'held', held: this.held }); }
    if (this.since >= 2 * sampleRate) {
      this.port.postMessage({ type: 'load', load: this.busy / (this.since / sampleRate * 1000), voices: this.m._ts_active() });
      this.busy = 0; this.since = 0;
    }
  }
}
registerProcessor('tunesampler', TuneSamplerProcessor);
