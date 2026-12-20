// The ClearDrive demo draws its tone curve in JavaScript (site/assets/ui-cleardrive.js); the VST3 draws it from
// drive::toneResponseDb and drive::cabResponseDb. This checks that both give the same curves.
//   node wasm/equiv/tone-curve.mjs  (after wasm/build.sh)
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
const repo = fileURLToPath(new URL('../..', import.meta.url)).replace(/\\/g, '/').replace(/\/$/, '');
const { toneFilters, toneResponseDb, cabResponseDb } = await import(`${new URL('../../site', import.meta.url).href}/assets/ui-cleardrive.js`);
const manifest = JSON.parse(readFileSync(`${repo}/site/cleardrive/manifest.json`, 'utf8'));
const module = new WebAssembly.Module(readFileSync(`${repo}/site/cleardrive/cleardrive.wasm`));
const imports = {};
for (const imp of WebAssembly.Module.imports(module)) (imports[imp.module] ??= {})[imp.name] = () => 0;
const x = new WebAssembly.Instance(module, imports).exports;
x._initialize?.();
x.plug_init(48000);

const cases = [
  {},
  { tight: 250, mud: -8, presence: 6, lead: 12, leadFreq: 1000, hiCut: 6000, air: 6, cab: 0 },
  { tight: 40, mud: 0, presence: -6, lead: 5, leadFreq: 4000, hiCut: 16000, air: 3, cab: 1 },
];
let worst = 0;
for (const c of cases) {
  const p = Object.fromEntries(manifest.params.map((q) => [q.id, c[q.id] ?? q.default]));
  manifest.params.forEach((q, i) => x.plug_set(i, p[q.id]));
  const f = toneFilters(p);
  for (let i = 0; i <= 60; i++) {
    const hz = 20 * 1000 ** (i / 60);
    worst = Math.max(worst, Math.abs(toneResponseDb(f, hz) - x.plug_tone(hz)));
  }
}
for (let i = 0; i <= 60; i++) {
  const hz = 20 * 1000 ** (i / 60);
  worst = Math.max(worst, Math.abs(cabResponseDb(hz) - x.plug_cab(hz)));
}
const ok = worst < 0.01;
console.log(`tone curve: largest difference ${worst.toExponential(2)} dB over ${cases.length} settings and the cabinet line ${ok ? 'ok' : 'FAIL'}`);
if (!ok) process.exitCode = 1;
