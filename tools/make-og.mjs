// Renders the pictures shown when a page is shared (site/assets/og/*.png, 1200x630) and the
// PNG icons (site/assets/icon-180.png, icon-32.png) with headless Microsoft Edge.
// Run after a screenshot in site/assets/shots changes:  node tools/make-og.mjs
// The pages' <meta property="og:*"> tags point at these files.
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, writeFileSync, mkdirSync, rmSync, existsSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve } from "node:path";
import { pathToFileURL } from "node:url";

const root = resolve(import.meta.dirname, "..");
const site = join(root, "site");
const edge = process.env.EDGE ?? "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe";
const work = mkdtempSync(join(tmpdir(), "og-"));

// Each picture gets its own page file and its own Edge profile: with a shared page, an Edge that hands the
// job to one already running returns early, the next picture overwrites the page, and the earlier file
// came out showing the later page (an icon on a blank card). The picture is waited for before going on.
let count = 0;
function shoot(html, out, w, h) {
  const n = count++;
  const page = join(work, `page-${n}.html`);
  writeFileSync(page, html);
  rmSync(out, { force: true });
  execFileSync(edge, ["--headless", "--disable-gpu", "--hide-scrollbars", "--force-device-scale-factor=1",
    `--user-data-dir=${join(work, `profile-${n}`)}`, "--virtual-time-budget=3000",
    `--window-size=${w},${h}`, `--screenshot=${out}`, pathToFileURL(page).href], { stdio: "ignore" });
  const until = Date.now() + 20000;
  while (!existsSync(out) && Date.now() < until) Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 100);
  if (!existsSync(out)) throw new Error(`no picture for ${out}`);
  console.log(`wrote ${out}`);
}

const fileUrl = (p) => pathToFileURL(join(site, p)).href;
const esc = (s) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;");
const lead = (slug) => esc(readFileSync(join(site, slug, "index.html"), "utf8").match(/<p class="lead">([^<]*)<\/p>/)[1]);

const css = `
  * { margin: 0; box-sizing: border-box; }
  body { width: 1200px; height: 630px; overflow: hidden; background: #16181d; color: #d8dce3;
         font-family: "Segoe UI", "Yu Gothic UI", "Noto Sans JP", sans-serif; }
  .brand { display: flex; align-items: center; gap: 14px; font-size: 30px; font-weight: 700; letter-spacing: 0.02em; }
  .brand img { width: 44px; height: 44px; }
  .dim { color: #8a919c; }
  .lead, .tag { word-break: auto-phrase; }
  .meta { font-size: 22px; color: #8a919c; }
  .shot { border-radius: 10px; box-shadow: 0 18px 50px rgba(0, 0, 0, 0.55); display: block; }`;

const plugins = [
  { slug: "widechorus", name: "WideChorus", kind: "ワイドナー・コーラス" },
  { slug: "relativecomp", name: "RelativeComp", kind: "コンプレッサー" },
  { slug: "finetune", name: "FineTune", kind: "ピッチシフター" },
  { slug: "spacepan", name: "SpacePan", kind: "パン・リバーブ" },
  { slug: "cleardrive", name: "ClearDrive", kind: "ディストーション" },
  { slug: "tunesampler", name: "TuneSampler", kind: "サンプラー" },
  { slug: "plainreverb", name: "PlainReverb", kind: "リバーブ" },
  { slug: "plaindelay", name: "PlainDelay", kind: "ディレイ" },
];

mkdirSync(join(site, "assets", "og"), { recursive: true });

for (const p of plugins) {
  shoot(`<!doctype html><meta charset="utf-8"><style>${css}
    .l { position: absolute; left: 64px; top: 60px; bottom: 60px; width: 470px; display: flex; flex-direction: column; }
    h1 { font-size: 64px; line-height: 1.05; margin-top: 64px; letter-spacing: -0.01em; }
    .kind { font-size: 28px; color: #f0a43a; margin-top: 14px; font-weight: 600; }
    .lead { font-size: 26px; line-height: 1.55; margin-top: 26px; }
    .meta { margin-top: auto; }
    .r { position: absolute; left: 580px; right: 48px; top: 48px; bottom: 48px; display: flex; align-items: center; justify-content: center; }
    .r img { max-width: 100%; max-height: 100%; }</style>
    <div class="l"><div class="brand"><img src="${fileUrl("assets/icon.svg")}">infræqnc</div>
      <h1>${p.name}</h1><div class="kind">${p.kind}</div><p class="lead">${lead(p.slug)}</p>
      <p class="meta">無料 · VST3 · Windows · ブラウザで試せます</p></div>
    <div class="r"><img class="shot" src="${fileUrl(`assets/shots/${p.slug}.png`)}"></div>`,
    join(site, "assets", "og", `${p.slug}.png`), 1200, 630);
}

// Top page: the brand and the plugins side by side
shoot(`<!doctype html><meta charset="utf-8"><style>${css}
  .top { position: absolute; left: 64px; top: 56px; right: 64px; }
  .brand { font-size: 56px; gap: 20px; } .brand img { width: 72px; height: 72px; }
  .tag { font-size: 28px; margin-top: 18px; }
  .row { position: absolute; left: 40px; right: 40px; bottom: 56px; height: 300px; display: flex; gap: 20px; align-items: flex-end; }
  .row figure { flex: 1; margin: 0; display: flex; flex-direction: column; align-items: center; gap: 12px; }
  .row img { max-width: 100%; max-height: 240px; }
  figcaption { font-size: 22px; font-weight: 600; }</style>
  <div class="top"><div class="brand"><img src="${fileUrl("assets/icon.svg")}">infræqnc</div>
    <p class="tag dim">無料の VST3 プラグイン。ブラウザで自分の音源を使って試してからダウンロードできます</p></div>
  <div class="row">${plugins.map((p) => `<figure><img class="shot" src="${fileUrl(`assets/shots/${p.slug}.png`)}"><figcaption>${p.name}</figcaption></figure>`).join("")}</div>`,
  join(site, "assets", "og", "index.png"), 1200, 630);

// Icons as PNG for places that do not take SVG (iOS home screen, some apps' link previews)
for (const [size, file, rounded] of [[180, "icon-180.png", false], [32, "icon-32.png", true]]) {
  const svg = readFileSync(join(site, "assets", "icon.svg"), "utf8").replace('rx="14"', rounded ? 'rx="14"' : 'rx="0"');
  shoot(`<!doctype html><style>*{margin:0}body{width:${size}px;height:${size}px;overflow:hidden;background:#16181d}svg{display:block;width:${size}px;height:${size}px}</style>${svg}`,
    join(site, "assets", file), size, size);
}

rmSync(work, { recursive: true, force: true });
