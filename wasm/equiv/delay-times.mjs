// The PlainDelay demo works out the two times in JavaScript for its picture (site/assets/ui-plaindelay.js); the sound
// takes them from delay::noteSeconds. This checks that both agree for every note, tied to a tempo or not.
//   node wasm/equiv/delay-times.mjs  (after wasm/build.sh)
import { readFileSync } from 'node:fs';
const { delayTimes } = await import(new URL('../../site/assets/ui-plaindelay.js', import.meta.url).href);
const { params } = JSON.parse(readFileSync(new URL('../../site/plaindelay/manifest.json', import.meta.url), 'utf8'));
const module = new WebAssembly.Module(readFileSync(new URL('../../site/plaindelay/plaindelay.wasm', import.meta.url)));
const imports = {};
for (const imp of WebAssembly.Module.imports(module)) (imports[imp.module] ??= {})[imp.name] = () => 0;
const x = new WebAssembly.Instance(module, imports).exports;
x._initialize?.();
x.plug_init(48000);

const notes = params.find((p) => p.id === 'noteL').options;
let worst = 0, count = 0;
for (const bpm of [20, 47, 120, 300])
  for (const [link, sync] of [[0, 0], [0, 1], [1, 0], [1, 1]])
    for (let n = 0; n < notes.length; n++) {
      const c = { bpm, link, sync, noteL: n, noteR: notes.length - 1 - n, timeL: 1 + 170 * n, timeR: 2900 - 90 * n };
      const p = Object.fromEntries(params.map((q) => [q.id, c[q.id] ?? q.default]));
      params.forEach((q, i) => x.plug_set(i, p[q.id]));
      delayTimes(p, notes).forEach((s, side) => { worst = Math.max(worst, Math.abs(s / x.plug_time(side) - 1)); count++; });
    }
const ok = worst < 1e-6;
console.log(`delay times: largest difference ${(100 * worst).toExponential(2)} % over ${count} times ${ok ? 'ok' : 'FAIL'}`);
if (!ok) process.exitCode = 1;
