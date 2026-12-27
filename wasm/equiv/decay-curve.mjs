// The PlainReverb demo draws its curve of decay times in JavaScript (site/assets/ui-plainreverb.js); the VST3 draws it
// from reverb::Engine::decayAt. This checks that both give the same curve.
//   node wasm/equiv/decay-curve.mjs  (after wasm/build.sh)
import { readFileSync } from 'node:fs';
const { decayAt } = await import(new URL('../../site/assets/ui-plainreverb.js', import.meta.url).href);
const manifest = JSON.parse(readFileSync(new URL('../../site/plainreverb/manifest.json', import.meta.url), 'utf8'));
const module = new WebAssembly.Module(readFileSync(new URL('../../site/plainreverb/plainreverb.wasm', import.meta.url)));
const imports = {};
for (const imp of WebAssembly.Module.imports(module)) (imports[imp.module] ??= {})[imp.name] = () => 0;
const x = new WebAssembly.Instance(module, imports).exports;
x._initialize?.();
x.plug_init(48000);

const cases = [
  {},
  { type: 0, decay: 0.2, size: 0, lowDecay: 4, lowFreq: 1000, highDecay: 2, highFreq: 1000 },
  { type: 3, decay: 30, size: 1, lowDecay: 0.1, lowFreq: 50, highDecay: 0.05, highFreq: 16000 },
  { type: 2, decay: 1.9, lowDecay: 0.8, highDecay: 0.7, highFreq: 8000 },
];
let worst = 0;
for (const c of cases) {
  const p = Object.fromEntries(manifest.params.map((q) => [q.id, c[q.id] ?? q.default]));
  manifest.params.forEach((q, i) => x.plug_set(i, p[q.id]));
  for (let i = 0; i <= 60; i++) {
    const hz = 20 * 1000 ** (i / 60);
    worst = Math.max(worst, Math.abs(decayAt(p, hz) / x.plug_decay(hz) - 1));
  }
}
const ok = worst < 1e-5;
console.log(`decay curve: largest difference ${(100 * worst).toExponential(2)} % over ${cases.length} settings ${ok ? 'ok' : 'FAIL'}`);
if (!ok) process.exitCode = 1;
