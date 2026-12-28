// Checks site/assets/value-text.js against the cases shared with the C++ test (value-text-cases.json).
//   node shared/Tests/value-text.mjs
import { readFileSync } from 'node:fs';
import { valueFromText } from '../../site/assets/value-text.js';

const spec = JSON.parse(readFileSync(new URL('value-text-cases.json', import.meta.url), 'utf8'));
let failed = 0;
for (const [name, typed, expect] of spec.cases) {
  const d = spec.params[name];
  const p = { type: d.kind === 'float' ? undefined : d.kind, unit: d.unit, options: d.options, default: d.default, min: d.min, max: d.max };
  const got = valueFromText(p, typed);
  const ok = expect === null ? !Number.isFinite(got) : Math.abs(got - expect) < 1e-6;
  if (!ok) { failed++; console.log(`FAIL ${name} ${JSON.stringify(typed)}: got ${got}, want ${expect}`); }
}
console.log(failed ? `${failed} failed` : `all ${spec.cases.length} passed`);
process.exit(failed ? 1 : 0);
