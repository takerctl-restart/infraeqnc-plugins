// Draws the infræqnc logo and writes every file made from it: a grey tile, one white wave joining two amber points.
// The colours are face, text and lampOn in shared/infraeqnc/InfraeqncLookAndFeel.h; they do not follow dark or light mode.
//   node tools/make-icons.mjs                this site (site/ and site/assets/)
//   node tools/make-icons.mjs <folder>       another site: favicon.svg, favicon.ico, favicon-16.png and favicon-32.png
// PNGs are drawn with headless Microsoft Edge, which leaves the corners outside the tile transparent.
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, writeFileSync, rmSync, existsSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { pathToFileURL } from "node:url";

const edge = process.env.EDGE ?? "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe";
const work = mkdtempSync(join(tmpdir(), "icons-"));

const X0 = 8.4, X1 = 23.6, STEPS = 80, r3 = (v) => String(Math.round(v * 1000) / 1000);
const wave = Array.from({ length: STEPS + 1 }, (_, i) => {
  const x = X0 + ((X1 - X0) * i) / STEPS;
  return `${i ? "L" : "M"}${r3(x)} ${r3(16 - 5 * Math.sin((2 * Math.PI * (x - X0)) / (X1 - X0)))}`;
}).join("");
const logo = (radius = 6.4) => `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32">
  <rect width="32" height="32" rx="${radius}" fill="#2E3033"/>
  <path d="${wave}" fill="none" stroke="#E6E5E1" stroke-width="2.8" stroke-linecap="round" stroke-linejoin="round"/>
  <circle cx="5" cy="16" r="3.4" fill="#F0A43A"/>
  <circle cx="27" cy="16" r="3.4" fill="#F0A43A"/>
</svg>
`;

// One page and one Edge profile per picture (see make-og.mjs), and the size is checked in the PNG itself
let count = 0;
function png(size, radius) {
  const n = count++, page = join(work, `page-${n}.html`), out = join(work, `${n}.png`);
  writeFileSync(page, `<!doctype html><style>*{margin:0}html,body{overflow:hidden;background:transparent}svg{display:block;width:${size}px;height:${size}px}</style>${logo(radius)}`);
  execFileSync(edge, ["--headless", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1", "--default-background-color=00000000",
    `--user-data-dir=${join(work, `profile-${n}`)}`, "--virtual-time-budget=1000", `--window-size=${size},${size}`, `--screenshot=${out}`, pathToFileURL(page).href], { stdio: "ignore" });
  const until = Date.now() + 20000;
  while (!existsSync(out) && Date.now() < until) Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 100);
  const data = readFileSync(out);
  if (data.readUInt32BE(16) !== size || data.readUInt32BE(20) !== size) throw new Error(`${size} px came out as ${data.readUInt32BE(16)}x${data.readUInt32BE(20)}`);
  return data;
}

// An .ico that holds the PNGs as they are
function ico(images) {
  const head = Buffer.alloc(6 + 16 * images.length);
  head.writeUInt16LE(1, 2);
  head.writeUInt16LE(images.length, 4);
  let at = head.length;
  images.forEach(([size, data], i) => {
    const p = 6 + 16 * i;
    head[p] = head[p + 1] = size;
    head.writeUInt16LE(1, p + 4);
    head.writeUInt16LE(32, p + 6);
    head.writeUInt32LE(data.length, p + 8);
    head.writeUInt32LE(at, p + 12);
    at += data.length;
  });
  return Buffer.concat([head, ...images.map(([, data]) => data)]);
}

const write = (path, data) => { writeFileSync(path, data); console.log(`wrote ${path}`); };
const p16 = png(16), p32 = png(32), p48 = png(48), icon = ico([[16, p16], [32, p32], [48, p48]]);
if (process.argv[2]) {
  const dir = resolve(process.argv[2]);
  write(join(dir, "favicon.svg"), logo());
  write(join(dir, "favicon.ico"), icon);
  write(join(dir, "favicon-16.png"), p16);
  write(join(dir, "favicon-32.png"), p32);
} else {
  const site = join(resolve(import.meta.dirname, ".."), "site"), assets = join(site, "assets");
  write(join(site, "favicon.svg"), logo());
  write(join(site, "favicon.ico"), icon);
  write(join(assets, "icon.svg"), logo());
  write(join(assets, "icon-16.png"), p16);
  write(join(assets, "icon-32.png"), p32);
  write(join(assets, "icon-180.png"), png(180, 0)); // iOS rounds the corners itself
}
rmSync(work, { recursive: true, force: true });
