// The visitor's files (a folder, single files, or one of the page's own instruments) under one shape:
// a Root holds entries { path, size, bytes(): Promise<ArrayBuffer>, url(): Promise<string> }, its paths starting with /in/<number>/<name>/.

const TEXT = new Set(['sfz', 'sfzh', 'txt', 'xml', 'ariax', 'dspreset', 'inc', 'h']);
const MAX_TEXT = 16 * 1024 * 1024;   // as in the plugin (Guard.h)
const MEDIA = new Set(['wav', 'flac', 'ogg', 'aif', 'aiff', 'mp3', 'wv', 'sf2', 'sf3', 'png', 'jpg', 'jpeg', 'gif', 'bmp', 'pdf', 'zip', 'exe', 'dll']);
export const extension = (path) => path.slice(path.lastIndexOf('/') + 1).match(/\.([^.]+)$/)?.[1].toLowerCase() ?? '';
export const baseName = (path) => path.slice(path.lastIndexOf('/') + 1);
export const isInstrument = (path) => ['sfz', 'sf2', 'sf3', 'dspreset'].includes(extension(path));
export const isAudio = (path) => ['wav', 'flac', 'ogg', 'aif', 'aiff'].includes(extension(path));
export const isSoundFont = (path) => ['sf2', 'sf3'].includes(extension(path));

let count = 0;
export class Root {
  constructor(name, entries) {
    this.name = name;
    this.path = `/in/${++count}/${name.replaceAll('/', ' ')}`;   // the folder's own name shows in the Library
    this.entries = new Map();
    for (const e of entries) {
      if (e.path.split('/').some((part) => part.startsWith('.'))) continue;   // .git, .DS_Store
      e.path = `${this.path}/${e.path}`;
      this.entries.set(e.path, e);
    }
    this.lower = new Map([...this.entries.keys()].map((p) => [p.toLowerCase(), p]));
  }
  // As Windows finds it: upper and lower case are the same
  find(path) { return this.entries.get(path) ?? this.entries.get(this.lower.get(path.toLowerCase())); }
  isText(e) { const ext = extension(e.path); return TEXT.has(ext) ? e.size <= MAX_TEXT : !MEDIA.has(ext) && e.size < 262144; }
  // What the worker is given: every text, and the names of the rest
  async texts() {
    return this.known ??= await Promise.all([...this.entries.values()].map(async (e) => [e.path, this.isText(e) ? await e.bytes() : null]));
  }
}

function fromFile(file, path) {
  let url;
  return {
    path, size: file.size,
    bytes: () => file.arrayBuffer(),
    // As data: the page's rules (site/_headers) let in no other address for the visitor's pictures
    url: () => url ??= new Promise((done, fail) => {
      const r = new FileReader();
      r.onload = () => done(r.result);
      r.onerror = () => fail(r.error);
      r.readAsDataURL(file);
    }),
  };
}

export function fromFolder(list) {   // <input webkitdirectory>
  const files = [...list];
  const name = files[0]?.webkitRelativePath.split('/')[0] ?? '';
  return new Root(name, files.map((f) => fromFile(f, f.webkitRelativePath.split('/').slice(1).join('/'))));
}
export function fromFiles(list) {
  const files = [...list];
  return new Root(files.length === 1 ? files[0].name : `${files.length} 個のファイル`, files.map((f) => fromFile(f, f.name)));
}

// What was dropped: folders with everything in them, or files
export async function fromDrop(transfer) {
  const items = [...transfer.items].map((i) => i.webkitGetAsEntry?.()).filter(Boolean);
  if (!items.some((i) => i.isDirectory)) return fromFiles(transfer.files);
  const found = [];
  const walk = async (entry, path) => {
    if (entry.isFile) { found.push(fromFile(await new Promise((ok, no) => entry.file(ok, no)), path)); return; }
    if (entry.name.startsWith('.')) return;
    const reader = entry.createReader();
    for (;;) {   // a reader gives at most 100 at a time
      const some = await new Promise((ok, no) => reader.readEntries(ok, no));
      if (!some.length) break;
      await Promise.all(some.map((e) => walk(e, `${path}/${e.name}`)));
    }
  };
  const one = items.length === 1;
  await Promise.all(items.map((i) => walk(i, i.name)));
  if (one) for (const e of found) e.path = e.path.slice(items[0].name.length + 1);
  return new Root(one ? items[0].name : `${items.length} 個のフォルダー`, found);
}

// One of the page's own instruments (tools/pack-demo-instruments.py)
export async function fromSite(name, folder) {
  const get = async (url) => { const r = await fetch(url); if (!r.ok) throw new Error(`${r.status} ${url}`); return r; };
  const list = await (await get(new URL('index.json', folder))).json();
  return new Root(name, list.map(([path, size]) => {
    const url = new URL(path, folder).href;
    return { path, size, bytes: () => get(url).then((r) => r.arrayBuffer()), url: async () => url };
  }));
}
