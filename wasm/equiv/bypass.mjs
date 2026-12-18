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
