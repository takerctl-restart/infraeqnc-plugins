// Bypass path of site/assets/worklet.js: at 48, 96 and 192 kHz an impulse must come out exactly `latency` samples
// later (FineTune has the longest latency, 16384 samples at 192 kHz).  node wasm/equiv/bypass.mjs  (after wasm/build.sh)
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
const repo = fileURLToPath(new URL('../..', import.meta.url)).replace(/\\/g, '/').replace(/\/$/, '');
let Cls;
globalThis.AudioWorkletProcessor = class { constructor() { this.port = { postMessage() {}, onmessage: null }; } };
globalThis.registerProcessor = (_, c) => { Cls = c; };
for (const rate of [48000, 96000, 192000]) {
  globalThis.sampleRate = rate;
  await import(`${new URL("../../site", import.meta.url).href}/assets/worklet.js?${rate}`);
  const wasm = readFileSync(`${repo}/site/finetune/finetune.wasm`);
  const defaults = JSON.parse(readFileSync(`${repo}/site/finetune/manifest.json`, 'utf8')).params.map((q) => q.default);
  const p = new Cls({ processorOptions: { wasm, defaults, meterCount: 1 } });
  p.port.onmessage({ data: { type: 'bypass', on: true } });
  p.port.onmessage({ data: { type: 'match', on: false } });
  p.mixT = 1;
  const lat = p.x.plug_latency();
  let at = -1, peak = 0, pos = 0;
  for (let b = 0; b < Math.ceil((lat + 2000) / 128); b++) {
    const L = new Float32Array(128), R = new Float32Array(128);
    if (b === 3) { L[5] = 1; R[5] = 1; }
    const out = [new Float32Array(128), new Float32Array(128)];
    p.process([[L, R]], [out]);
    for (let i = 0; i < 128; i++) if (Math.abs(out[0][i]) > peak) { peak = Math.abs(out[0][i]); at = pos + i; }
    pos += 128;
  }
  const want = 3 * 128 + 5 + lat;
  if (!(at === want && Math.abs(peak - 1) < 1e-6)) process.exitCode = 1;
  console.log(`${rate} Hz: latency ${lat}, ring ${p.dry[0].length}, impulse at ${at} (want ${want}) ${at === want && Math.abs(peak - 1) < 1e-6 ? 'ok' : 'FAIL'}`);
}

// PlainDelay past 100 %: after stop its tail fades and is gone, also on the next start; broken samples in a file pass as silence.
{
  globalThis.sampleRate = 48000;
  await import(`${new URL('../../site', import.meta.url).href}/assets/worklet.js?delay`);
  const { params } = JSON.parse(readFileSync(`${repo}/site/plaindelay/manifest.json`, 'utf8'));
  const defaults = params.map((q) => (q.id === 'feedback' ? 1.2 : q.id === 'mix' ? 1 : q.default));
  const p = new Cls({ processorOptions: { wasm: readFileSync(`${repo}/site/plaindelay/plaindelay.wasm`), defaults, meterCount: 1, tapInput: 2 } });
  const run = (seconds, sound) => { // the loudest of the last half second
    let peak = 0;
    const blocks = Math.round((seconds * 48000) / 128);
    for (let b = 0; b < blocks; b++) {
      const out = [new Float32Array(128), new Float32Array(128)];
      p.process([sound ? [Float32Array.from({ length: 128 }, sound)] : []], [out]);
      if (b > blocks - 190) for (const v of out[0]) peak = Number.isFinite(v) ? Math.max(peak, Math.abs(v)) : Infinity;
    }
    return peak;
  };
  const playing = (on) => p.port.onmessage({ data: { type: 'playing', on } });
  const noise = () => Math.random() * 0.4 - 0.2;
  const check = (name, value, ok) => { if (!ok) process.exitCode = 1; console.log(`${name}: ${value.toFixed(3)} ${ok ? 'ok' : 'FAIL'}`); };
  playing(true);
  const loud = run(3, noise);
  check('PlainDelay at 120 %, playing', loud, loud > 0.1 && loud < 4);
  playing(false);
  const tail = run(3);
  check('3 s after stop it still repeats', tail, tail > 0.1);
  const gone = run(4);
  check('7 s after stop it is silent', gone, gone === 0);
  playing(true);
  const old = run(2);
  check('nothing old on the next start', old, old === 0);
  run(1, (_, i) => [NaN, Infinity, -1e30, 0][i % 4]);
  const after = run(2, noise);
  check('sound after a stretch of broken samples', after, after > 0.05 && after < 4);
}
