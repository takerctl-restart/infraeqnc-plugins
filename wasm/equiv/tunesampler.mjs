// Checks TuneSampler's WebAssembly (site/tunesampler/tunesampler.wasm).
//
//   node wasm/equiv/tunesampler.mjs
//        plays a sine written here: pitch, tuning, level, pan, and that notes stop
//   node wasm/equiv/tunesampler.mjs <TuneSamplerRender> <instrument> <folder> [bank] [program] [note ...]
//        plays an instrument here and in the plugin, and prints how far apart the two are. <folder> holds everything
//        the instrument uses. With an instrument that has round robins or random opcodes they differ more.

import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, readdirSync, rmSync, statSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, relative, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const site = resolve(fileURLToPath(import.meta.url), '../../../site/tunesampler');
const { default: create } = await import(pathToFileURL(join(site, 'tunesampler.js')));
const wasmBinary = readFileSync(join(site, 'tunesampler.wasm'));
const RATE = 48000;

async function engine() {
  const m = await create({ wasmBinary, print: () => {}, printErr: () => {} });
  const open = (path, bank = -1, program = -1) =>
    m.ccall('ts_open', 'number', ['string', 'number', 'number', 'string', 'number', 'number'], [path, bank, program, '', RATE, 64]);
  // events: [frame, status, data1, data2] sorted by frame
  function play(frames, events, block = 128) {
    const l = new Float32Array(frames), r = new Float32Array(frames);
    let e = 0, ms = 0;
    for (let at = 0; at < frames; at += block) {
      const n = Math.min(block, frames - at);
      for (; e < events.length && events[e][0] < at + n; e++) m._ts_midi(events[e][1], events[e][2], events[e][3], events[e][0] - at);
      const t = performance.now();
      m._ts_render(n);
      ms += performance.now() - t;
      [l, r].forEach((out, c) => { const p = m._ts_output(c) >> 2; out.set(m.HEAPF32.subarray(p, p + n), at); });
    }
    return { l, r, load: ms / (frames / RATE * 1000) };
  }
  return { m, open, play };
}
const rms = (x) => Math.sqrt(x.reduce((s, v) => s + v * v, 0) / x.length);
const db = (x) => 20 * Math.log10(Math.max(x, 1e-9));

function wav(samples) {
  const b = Buffer.alloc(44 + samples.length * 2);
  b.write('RIFF', 0); b.writeUInt32LE(36 + samples.length * 2, 4); b.write('WAVEfmt ', 8); b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20);
  b.writeUInt16LE(1, 22); b.writeUInt32LE(RATE, 24); b.writeUInt32LE(RATE * 2, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34);
  b.write('data', 36); b.writeUInt32LE(samples.length * 2, 40);
  samples.forEach((v, i) => b.writeInt16LE(Math.round(v * 32767), 44 + 2 * i));
  return b;
}
function frequency(x) {
  let first = -1, last = -1, n = 0;
  for (let i = x.length >> 1; i < x.length; i++) if (x[i - 1] < 0 && x[i] >= 0) { const at = i - x[i] / (x[i] - x[i - 1]); if (first < 0) first = at; last = at; n++; }
  return n > 1 ? RATE * (n - 1) / (last - first) : 0;
}

// The sine is longer than what sfizz reads ahead of a file (8192 frames), so it sounds only if whole samples are in memory
async function selfCheck() {
  let failed = 0;
  const check = (ok, what) => { console.log(`[${ok ? 'PASS' : 'FAIL'}] ${what}`); if (!ok) failed++; };
  const { m, open, play } = await engine();
  m.FS.mkdirTree('/in/Samples');
  m.FS.writeFile('/in/Samples/Sine.wav', wav(Array.from({ length: RATE }, (_, i) => 0.5 * Math.sin(2 * Math.PI * 440 * i / RATE))));
  m.FS.writeFile('/in/a.sfz', '<control> label_cc20=Level set_cc20=127\n<region> sample=Samples\\Sine.wav pitch_keycenter=69 loop_mode=loop_continuous loop_start=0 loop_end=47999 ampeg_release=0.05 volume_oncc20=20 volume=-20\n');
  check(open('/in/a.sfz') === 1, 'an SFZ opens');
  const info = JSON.parse(m.ccall('ts_describe', 'string', [], []));
  check(info.regions === 1 && info.keys[60] === 1 && info.screen.elements.length === 1 && info.screen.elements[0].attrs.label === 'Level', 'it is described with its control');
  const cents = (hz, ref) => 1200 * Math.log2(hz / ref);
  const on = (k) => [[0, 0x90, k, 100]];
  const a = play(RATE, on(69));
  check(Math.abs(cents(frequency(a.l), 440)) < 1, `A4 is ${frequency(a.l).toFixed(2)} Hz`);
  const off = play(RATE, [[0, 0x80, 69, 0]]);
  check(rms(off.l.subarray(RATE / 2)) < 1e-6 && m._ts_active() === 0, 'a released note ends');
  m._ts_control(0, 0, 0);
  const quiet = play(RATE, on(69)); play(RATE, [[0, 0x80, 69, 0]]);
  check(Math.abs(db(rms(a.l) / rms(quiet.l)) - 20) < 0.5, 'its control moves the sound');
  m._ts_control(0, 0, 1);
  m.ccall('ts_common', null, Array(5).fill('number'), [12, 1, -1, 1, 0]);
  play(RATE / 10, []);
  const up = play(RATE, on(69)); play(RATE, [[0, 0x80, 69, 0]]);
  check(Math.abs(cents(frequency(up.l), 880)) < 1 && rms(up.r) < 1e-4, 'Transpose and Pan');
  m.ccall('ts_common', null, Array(5).fill('number'), [0, 1, 0, 1, 0]);
  const factory = JSON.parse(m.ccall('ts_factory', 'string', [], []));
  const edo = factory.find((t) => t.name === '19-EDO');
  m.ccall('ts_tuning', null, ['string'], [JSON.stringify(edo)]);
  const e61 = play(RATE, on(61)); play(RATE, [[0, 0x80, 61, 0]]);
  const c4 = 440 * 2 ** (-9 / 12);
  check(Math.abs(cents(frequency(e61.l), c4) - 1200 / 19) < 1, `a step of 19-EDO is ${cents(frequency(e61.l), c4).toFixed(1)} cents`);
  const marks = JSON.parse(m.ccall('ts_tuning_info', 'string', ['string'], [JSON.stringify(edo)])).marks;
  check(marks.length === 20, 'the marks of an octave');
  const found = JSON.parse(m.ccall('ts_instruments', 'string', ['string'], ['/in']));
  check(found.length === 1 && found[0].path === '/in/a.sfz' && found[0].name === 'a', 'instruments in a folder');
  console.log(failed ? `${failed} FAILED` : 'ALL PASSED');
  return failed;
}

async function compare([exe, instrument, folder, bank = '-1', program = '-1', ...notes]) {
  const { m, open, play } = await engine();
  const walk = (dir) => {
    for (const n of readdirSync(dir)) {
      const p = join(dir, n);
      if (n === '.git') continue;
      if (statSync(p).isDirectory()) walk(p);
      else { const to = '/in/' + relative(folder, p).replaceAll('\\', '/'); m.FS.mkdirTree(to.replace(/\/[^/]*$/, '')); m.FS.writeFile(to, readFileSync(p)); }
    }
  };
  walk(folder);
  if (!open('/in/' + relative(folder, instrument).replaceAll('\\', '/'), +bank, +program)) throw new Error('could not open it');
  const steps = notes.length ? notes.map((n) => [+n]) : [[60], [64], [67], [72], [60, 64, 67, 72]];
  const step = Math.ceil(2.5 * RATE / 512) * 512, events = [];   // the tool plays whole blocks of 512
  steps.forEach((keys, i) => {
    keys.forEach((k) => events.push([i * step, 0x90, k, 100]));
    keys.forEach((k) => events.push([i * step + 1.5 * RATE, 0x80, k, 0]));
  });
  const here = play(steps.length * step, events, 512);
  const dir = mkdtempSync(join(tmpdir(), 'ts-equiv-')), file = join(dir, 'a.wav');
  execFileSync(resolve(exe), [instrument, bank, program, file, ...notes], { stdio: 'ignore' });
  const b = readFileSync(file);
  rmSync(dir, { recursive: true });
  const bits = b.readUInt16LE(b.indexOf('fmt ') + 22), size = bits / 8 * 2, data = b.indexOf('data') + 8;
  const there = { l: new Float32Array(here.l.length), r: new Float32Array(here.l.length) };
  for (let i = 0; i < here.l.length && data + (i + 1) * size <= b.length; i++)
    ['l', 'r'].forEach((c, k) => { const p = data + i * size + k * bits / 8; there[c][i] = bits === 24 ? b.readIntLE(p, 3) / 2 ** 23 : bits === 32 ? b.readFloatLE(p) : b.readInt16LE(p) / 2 ** 15; });
  const diff = here.l.map((v, i) => v - there.l[i]);
  console.log(`level ${db(rms(here.l)).toFixed(2)} dB here, ${db(rms(there.l)).toFixed(2)} dB in the plugin; apart ${db(rms(diff) / rms(there.l)).toFixed(1)} dB; load here ${(100 * here.load).toFixed(1)} %`);
}

process.exitCode = process.argv.length > 2 ? await compare(process.argv.slice(2)) : await selfCheck() ? 1 : 0;
