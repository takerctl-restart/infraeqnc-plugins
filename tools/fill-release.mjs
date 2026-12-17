// Writes the release details (version, download URLs, SHA-256, sizes) into the site's HTML before it is deployed,
// so each page describes the zips its download links serve. Every plugin has its own releases, tagged
// <slug>-v<version> (widechorus-v0.1.0); the pages name the plugin in each placeholder.
//
//   node tools/fill-release.mjs <site dir> [releases.json]
//
// releases.json (made by the release-info job in .github/workflows/site.yml), one entry per plugin, its newest release:
//   { "releases": [ { "tag": "widechorus-v0.1.0", "assets": [{ "name", "size", "digest" }],
//                     "sums": "<SHA256SUMS.txt>", "run": "<URL of the Actions run that built it>", "attested": true } ] }
// Every zip's line in sums must match the digest GitHub reports for that asset, or the script fails.
// A plugin without a release keeps its download links pointing at the releases page, and its release-only parts go.
//
// In the HTML (<slug> is the plugin's lower-case name):
//   {{dl:<slug>}}        base URL for its downloads (…/releases/download/<tag>; without a release "{{dl:<slug>}}/<file>"
//                        becomes the releases page)
//   {{version:<slug>}}   its version without the leading "v"
//   {{releases:<slug>}}  the releases page filtered to that plugin (older versions and their SHA-256)
//   {{sha:NAME}}         SHA-256 of asset NAME
//   {{size:NAME}}        size of asset NAME in MB
//   <!--release:<slug>-->…<!--/release:<slug>-->  kept only when the plugin has a release
//   <!--attest:<slug>-->…<!--/attest:<slug>-->    kept only when its zip has a build provenance attestation
//   <!--run:<slug>-->…<!--/run:<slug>-->          kept only with the URL of the run that built it; {{run:<slug>}} is that URL

import { readFileSync, writeFileSync, readdirSync, statSync } from "node:fs";
import { join } from "node:path";

const REPO_URL = "https://github.com/takerctl-restart/infraeqnc-plugins";
const RUN_URL = /^https:\/\/github\.com\/[\w.-]+\/[\w.-]+\/actions\/runs\/\d+(\/attempts\/\d+)?$/;

const [siteDir, releasesPath] = process.argv.slice(2);
if (!siteDir) throw new Error("usage: fill-release.mjs <site dir> [releases.json]");

const releases = new Map(); // slug -> { tag, version, run, attested }
const assets = new Map();   // asset name -> { sha, size }
if (releasesPath) {
  for (const r of JSON.parse(readFileSync(releasesPath, "utf8")).releases) {
    const m = r.tag.match(/^([a-z0-9]+)-v(\d+\.\d+\.\d+)$/);
    if (!m) throw new Error(`unexpected tag ${r.tag}`);
    const sums = new Map();
    for (const line of r.sums.split(/\r?\n/)) {
      const s = line.match(/^([0-9a-f]{64}) [ *](.+)$/);
      if (s) sums.set(s[2].trim(), s[1]);
    }
    for (const a of r.assets) {
      if (!a.name.endsWith(".zip")) continue;
      const sha = sums.get(a.name);
      if (!sha) throw new Error(`${r.tag}: ${a.name} is not in SHA256SUMS.txt`);
      if (a.digest && a.digest !== `sha256:${sha}`) throw new Error(`${a.name}: SHA256SUMS.txt says ${sha}, GitHub says ${a.digest}`);
      assets.set(a.name, { sha, size: a.size });
    }
    if (r.run && !RUN_URL.test(r.run)) throw new Error(`unexpected run URL ${r.run}`);
    releases.set(m[1], { tag: r.tag, version: m[2], run: r.run || "", attested: !!r.attested });
  }
}

function asset(name) {
  const a = assets.get(name);
  if (!a) throw new Error(`the page refers to ${name}, which no release has`);
  return a;
}

function block(html, kind, keep) {
  return html.replace(new RegExp(`<!--${kind}:([a-z0-9]+)-->([\\s\\S]*?)<!--/${kind}:\\1-->`, "g"),
                      (_, slug, body) => (keep(slug, releases.get(slug)) ? body : ""));
}

function fill(html) {
  html = block(html, "release", (_, r) => !!r);
  html = block(html, "attest", (_, r) => r?.attested);
  html = block(html, "run", (_, r) => !!r?.run);
  html = html.replace(/\{\{releases:([a-z0-9]+)\}\}/g, (_, slug) => `${REPO_URL}/releases?q=${slug}-v&expanded=true`);
  // Zip names carry the version, so without a release a link can only go to the releases page
  html = html.replace(/\{\{dl:([a-z0-9]+)\}\}\/[^"<\s]*/g, (link, slug) => (releases.has(slug) ? link : `${REPO_URL}/releases`));
  html = html.replace(/\{\{(dl|version|run):([a-z0-9]+)\}\}/g, (all, what, slug) => {
    const r = releases.get(slug);
    if (!r) throw new Error(`${all} is used outside the release-only parts, and ${slug} has no release`);
    return what === "dl" ? `${REPO_URL}/releases/download/${r.tag}` : what === "version" ? r.version : r.run;
  });
  html = html.replace(/\{\{sha:([^}]+)\}\}/g, (_, n) => asset(n).sha);
  html = html.replace(/\{\{size:([^}]+)\}\}/g, (_, n) => (asset(n).size / 1e6).toFixed(1) + " MB");
  const left = html.match(/\{\{[^}]*\}\}|<!--\/?(release|attest|run)\b[^>]*-->/);
  if (left) throw new Error(`unfilled ${left[0]}`);
  return html;
}

function* htmlFiles(dir) {
  for (const name of readdirSync(dir)) {
    const p = join(dir, name);
    if (statSync(p).isDirectory()) yield* htmlFiles(p);
    else if (name.endsWith(".html")) yield p;
  }
}

for (const file of htmlFiles(siteDir)) {
  const before = readFileSync(file, "utf8");
  const after = fill(before);
  if (after !== before) {
    writeFileSync(file, after);
    console.log(`filled ${file}`);
  }
}
console.log(releases.size
  ? [...releases].map(([slug, r]) => `${r.tag}${r.attested ? " (attested)" : ""}${r.run ? ` built by ${r.run}` : ""}`).join("\n")
  : "no releases: release-only parts removed");
