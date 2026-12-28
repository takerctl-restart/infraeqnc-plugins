// Reading a typed value for a parameter. Shared by the demo pages (demo.js) and the test (shared/Tests/value-text.mjs).
// Parameters are the manifest.json entries: { type?: 'choice' | 'bool' | 'int', unit?, options?, default, max }.

// Plain value for typed text, or NaN when the text does not name one (it is then ignored).
//   numbers with units: "2.5 k", "2.5 kHz", "-3 dB", "−1.5" (the first number counts; a k right after it means x1000)
//   percent parameters (unit "pct", stored as 0..1): the number is in percent, so "50" is 0.5
//   ratios: "4:1" and "4 : 1" are 4
//   choices: the name or its start ("24" for "24 dB/oct"), or the index
//   switches: on / off / true / false / 1 / 0
//   pans (-1..1, shown as L30, C, R30): the same words, or the number in percent with its sign
//   "off" on a number parameter means its default (the pass filters' Off)
//   "full" on a number parameter means its maximum (SpacePan's ITD Band Full)
// shared/infraeqnc/ValueEntry.h valueFromText follows the same rules; change both together.
export function valueFromText(p, typed) {
  const t = typed.trim().replaceAll('−', '-');
  const m = t.split(':')[0].match(/([-+]?(?:\d+\.?\d*|\.\d+))\s*(k)?/i);
  const num = m ? parseFloat(m[1]) * (m[2] ? 1000 : 1) : NaN;
  if (p.type === 'choice') {
    if (!t) return NaN;
    const names = p.options.map(String);
    let k = names.findIndex((n) => n.toLowerCase() === t.toLowerCase());
    if (k < 0) k = names.findIndex((n) => n.toLowerCase().startsWith(t.toLowerCase()));
    return k >= 0 ? k : Math.round(num);
  }
  if (p.type === 'bool') {
    if (/^(on|true)$/i.test(t)) return 1;
    if (/^(off|false)$/i.test(t)) return 0;
    return Number.isFinite(num) ? (num > 0.5 ? 1 : 0) : NaN;
  }
  if (p.min === -1 && p.max === 1) { // a pan
    const n = parseFloat(t.replace(/^[lr]\s*/i, '')) / 100;
    return /^c/i.test(t) ? 0 : /^l/i.test(t) ? -n : n;
  }
  if (/off/i.test(t)) return p.default;
  if (/full/i.test(t)) return p.max;
  return p.unit === 'pct' ? num / 100 : num;
}
