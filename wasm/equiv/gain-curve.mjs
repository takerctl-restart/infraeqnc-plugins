// The RelativeComp demo draws each band's curve in JavaScript (site/assets/ui-relativecomp.js); the VST3 draws it
// from rc::staticGainDb. This checks that both give the same curve for every mode over a few settings.
//   node wasm/equiv/gain-curve.mjs  (after wasm/build.sh)
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
const repo = fileURLToPath(new URL('../..', import.meta.url)).replace(/\\/g, '/').replace(/\/$/, '');
const { staticGainDb } = await import(`${new URL('../../site', import.meta.url).href}/assets/ui-relativecomp.js`);
const manifest = JSON.parse(readFileSync(`${repo}/site/relativecomp/manifest.json`, 'utf8'));
const module = new WebAssembly.Module(readFileSync(`${repo}/site/relativecomp/relativecomp.wasm`));
const imports = {};
for (const imp of WebAssembly.Module.imports(module)) (imports[imp.module] ??= {})[imp.name] = () => 0;
const x = new WebAssembly.Instance(module, imports).exports;
x._initialize?.();
x.plug_init(48000);

const KEYS = ['thresh', 'ratio', 'knee', 'duckThresh', 'duckRatio', 'target', 'amount', 'maxCut', 'maxBoost'];
const cases = [
  {},
  { thresh: -35, ratio: 8, knee: 0, duckThresh: -6, duckRatio: 2, target: 4, amount: 0.5, maxCut: 9, maxBoost: 3 },
  { thresh: -10, ratio: 1.5, knee: 18, duckThresh: 10, duckRatio: 20, target: -12, amount: 1, maxCut: 40, maxBoost: 20 },
];
let worst = 0, n = 0;
for (const c of cases) {
  for (const [s, pre] of ['full_', 'low_', 'mid_', 'high_'].entries()) {
    const v = Object.fromEntries(manifest.params.map((q) => [q.id, q.id.startsWith(pre) && c[q.id.slice(pre.length)] !== undefined ? c[q.id.slice(pre.length)] : q.default]));
    manifest.params.forEach((q, i) => x.plug_set(i, v[q.id]));
    const b = Object.fromEntries(KEYS.map((k) => [k, v[pre + k]]));
    for (let mode = 0; mode < 3; mode++) {
      b.mode = mode;
      for (let i = 0; i <= 120; i++) {
        const at = -60 + i * 0.75;
        worst = Math.max(worst, Math.abs(staticGainDb(b, at) - x.plug_curve(s, mode, at)));
        n++;
      }
    }
  }
}
const ok = worst < 0.001;
console.log(`gain curve: largest difference ${worst.toExponential(2)} dB over ${n} points (3 modes, 4 sets, ${cases.length} settings) ${ok ? 'ok' : 'FAIL'}`);
if (!ok) process.exitCode = 1;
