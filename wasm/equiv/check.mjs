// Checks that each demo's .wasm gives the same output as a normal C++ build of the same DSP.
// Every demo (site/<name>/manifest.json) is run through the same input and parameter sets in both
// builds, and the largest sample difference must stay below the limit.
//
//   node wasm/equiv/check.mjs <folder with the equiv-<name> programs>
//
// Build first:  bash wasm/build.sh   and   cmake -S wasm/equiv -B build-equiv && cmake --build build-equiv --config Release

import { execFileSync } from 'node:child_process';
import { existsSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const LIMIT_DB = -90;          // largest allowed difference, dB relative to full scale
const SAMPLE_RATE = 48000;
const FRAMES = SAMPLE_RATE * 2;
const BLOCK = 128;             // the AudioWorklet's block size
const RANDOM_SETS = 4;

const repo = resolve(fileURLToPath(import.meta.url), '../../..');
const binDir = process.argv[2] && resolve(process.argv[2]);
if (!binDir) {
  console.error('usage: node wasm/equiv/check.mjs <folder with the equiv-<name> programs>');
  process.exit(2);
}

// Small seeded generator, so every run (and both builds) see the same numbers.
function rng(seed) {
  let s = seed >>> 0;
  return () => ((s = (Math.imul(s, 1664525) + 1013904223) >>> 0) / 2 ** 32);
}

// Stereo test signal: two chords that differ left and right, a decaying noise burst, and silence at the end.
function makeInput() {
  const rand = rng(7);
  const left = new Float32Array(FRAMES), right = new Float32Array(FRAMES);
  for (let i = 0; i < FRAMES; i++) {
    const t = i / SAMPLE_RATE;
    if (t > 1.7) continue;
    const env = Math.min(1, t * 50) * Math.exp(-t * 0.8);
    const burst = t > 0.9 && t < 1.1 ? (rand() * 2 - 1) * Math.exp(-(t - 0.9) * 20) : 0;
    left[i] = 0.25 * env * (Math.sin(2 * Math.PI * 110 * t) + Math.sin(2 * Math.PI * 277.2 * t) + 0.5 * Math.sin(2 * Math.PI * 3300 * t)) + 0.3 * burst;
    right[i] = 0.25 * env * (Math.sin(2 * Math.PI * 164.8 * t) + Math.sin(2 * Math.PI * 440 * t) + 0.5 * Math.sin(2 * Math.PI * 7100 * t)) - 0.3 * burst;
  }
  return [left, right];
}

// The other track for sidechain demos: a kick-like pulse every quarter second, louder on the left.
function makeKey() {
  const left = new Float32Array(FRAMES), right = new Float32Array(FRAMES);
  for (let i = 0; i < FRAMES; i++) {
    const t = i / SAMPLE_RATE, u = t % 0.25;
    const v = 0.6 * Math.sin(2 * Math.PI * 60 * u) * Math.exp(-u * 18);
    left[i] = v; right[i] = 0.7 * v;
  }
  return [left, right];
}

function paramSets(params) {
  const defaults = params.map((p) => p.default);
  const sets = [{ label: 'defaults', values: defaults }];
  sets.push({ label: 'all switches on', values: params.map((p) => (p.type === 'bool' ? 1 : p.default)) });
  // A momentary one is held down by the visitor and hides what the others do
  const pick = (p, r) => p.momentary ? p.default : p.type === 'bool' ? (r < 0.5 ? 0 : 1)
    : p.type === 'choice' ? Math.min(p.options.length - 1, Math.floor(r * p.options.length))
    : p.type === 'int' ? Math.round(p.min + r * (p.max - p.min))
    : p.min + r * (p.max - p.min);
  const rand = rng(11);
  for (let k = 0; k < RANDOM_SETS; k++) {
    const values = params.map((p) => pick(p, rand()));
    sets.push({ label: `random ${k + 1}`, values });
  }
  return sets;
}

function runWasm(wasmBytes, values, [left, right], key) {
  const module = new WebAssembly.Module(wasmBytes);
  const imports = {};
  for (const imp of WebAssembly.Module.imports(module)) (imports[imp.module] ??= {})[imp.name] = () => 0;
  const x = new WebAssembly.Instance(module, imports).exports;
  if (x._initialize) x._initialize();
  x.plug_init(SAMPLE_RATE);
  values.forEach((v, i) => x.plug_set(i, v));
  if (key) x.plug_key(1);

  const view = (ch) => new Float32Array(x.memory.buffer, x.plug_buffer(ch), x.plug_max_block());
  const outL = new Float32Array(FRAMES), outR = new Float32Array(FRAMES);
  for (let pos = 0; pos < FRAMES; pos += BLOCK) {
    const n = Math.min(BLOCK, FRAMES - pos);
    view(0).set(left.subarray(pos, pos + n));
    view(1).set(right.subarray(pos, pos + n));
    if (key) { view(4).set(key[0].subarray(pos, pos + n)); view(5).set(key[1].subarray(pos, pos + n)); }
    x.plug_process(n);
    outL.set(view(2).subarray(0, n), pos);
    outR.set(view(3).subarray(0, n), pos);
  }
  return { latency: x.plug_latency(), outL, outR };
}

function runNative(exe, values, [left, right], key, work) {
  const caseFile = join(work, 'case.txt'), inFile = join(work, 'in.f32'), outFile = join(work, 'out.f32');
  const planes = key ? [left, right, key[0], key[1]] : [left, right];
  writeFileSync(caseFile, `${SAMPLE_RATE} ${FRAMES} ${BLOCK} ${planes.length}\n` + values.map((v, i) => `${i} ${v}`).join('\n') + '\n');
  const input = new Float32Array(FRAMES * planes.length);
  planes.forEach((pl, k) => input.set(pl, k * FRAMES));
  writeFileSync(inFile, Buffer.from(input.buffer));
  execFileSync(exe, [caseFile, inFile, outFile], { stdio: 'inherit' });
  const b = readFileSync(outFile);
  const out = new Float32Array(b.buffer, b.byteOffset, b.byteLength / 4);
  return { latency: out[0], outL: out.subarray(1, 1 + FRAMES), outR: out.subarray(1 + FRAMES) };
}

const toDb = (x) => (x > 0 ? 20 * Math.log10(x) : -Infinity);
const input = makeInput();
const keyInput = makeKey();
const work = mkdtempSync(join(tmpdir(), 'equiv-'));
let failed = false;

try {
  const demos = readdirSync(join(repo, 'site'), { withFileTypes: true })
    .filter((d) => d.isDirectory() && existsSync(join(repo, 'site', d.name, 'manifest.json')))
    .map((d) => d.name);
  if (demos.length === 0) throw new Error('no demos found under site/');

  for (const name of demos) {
    const manifest = JSON.parse(readFileSync(join(repo, 'site', name, 'manifest.json'), 'utf8'));
    const wasmBytes = readFileSync(join(repo, 'site', name, manifest.wasm));
    const exe = [join(binDir, `equiv-${name}`), join(binDir, `equiv-${name}.exe`), join(binDir, 'Release', `equiv-${name}.exe`)].find(existsSync);
    if (!exe) throw new Error(`equiv-${name} not found in ${binDir}`);

    console.log(`${manifest.name}`);
    for (const set of paramSets(manifest.params)) {
      const key = manifest.sidechain ? keyInput : null;
      const w = runWasm(wasmBytes, set.values, input, key);
      const n = runNative(exe, set.values, input, key, work);
      let diff = 0, peak = 0, bad = false;
      for (const [a, b] of [[w.outL, n.outL], [w.outR, n.outR]]) {
        for (let i = 0; i < FRAMES; i++) {
          if (!Number.isFinite(a[i]) || !Number.isFinite(b[i])) bad = true;
          diff = Math.max(diff, Math.abs(a[i] - b[i]));
          peak = Math.max(peak, Math.abs(b[i]));
        }
      }
      const ok = !bad && w.latency === n.latency && toDb(diff) < LIMIT_DB && peak > 0;
      failed ||= !ok;
      const why = bad ? ' (NaN or Inf in output)' : w.latency !== n.latency ? ` (latency ${w.latency} vs ${n.latency})` : peak === 0 ? ' (silent output)' : '';
      console.log(`  ${ok ? 'ok  ' : 'FAIL'} ${set.label.padEnd(16)} difference ${toDb(diff).toFixed(1).padStart(7)} dB  peak ${toDb(peak).toFixed(1).padStart(6)} dB${why}`);
    }
  }
} finally {
  rmSync(work, { recursive: true, force: true });
}

console.log(failed ? `\nFAILED: the .wasm and the native build differ by more than ${LIMIT_DB} dB` : '\nAll demos match.');
process.exit(failed ? 1 : 0);
