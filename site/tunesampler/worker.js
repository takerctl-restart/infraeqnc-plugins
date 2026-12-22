// Looks through the files the visitor gives, away from the page and the audio thread: which instruments are in them,
// which recordings one needs, and the figures of the Tuning tab. It holds the texts; every other file is an empty
// stand-in, and reading an instrument shows which of those it asks for.
import createTuneSampler from './tunesampler.js';

const m = await createTuneSampler({ print: () => {}, printErr: () => {} });
const standIns = new Set();
let asked = null;
const open = m.FS.open;
m.FS.open = (path, ...rest) => {
  if (asked && typeof path === 'string') {
    try {
      const real = m.FS.getPath(m.FS.lookupPath(path, { follow: true }).node);
      if (standIns.has(real)) asked.add(real);
    } catch { /* not there: open says so */ }
  }
  return open(path, ...rest);
};
const json = (name, types = [], args = []) => JSON.parse(m.ccall(name, 'string', types, args));

const jobs = {
  // files: [[path, text bytes or null]]; gives the instruments under root
  add({ root, files }) {
    for (const [path, text] of files) {
      m.FS.mkdirTree(path.slice(0, path.lastIndexOf('/')));
      m.FS.writeFile(path, text ? new Uint8Array(text) : new Uint8Array(0));
      if (!text) standIns.add(path);
    }
    return json('ts_instruments', ['string'], [root]);
  },
  needs({ path }) {
    asked = new Set();
    m.ccall('ts_open', 'number', ['string', 'number', 'number', 'string', 'number', 'number'], [path, -1, -1, '', 48000, 64]);
    const found = [...asked];
    asked = null;
    return found;
  },
  neighbour: ({ path, step }) => json('ts_neighbour', ['string', 'number'], [path, step]),
  factory: () => json('ts_factory'),
  tuning: ({ tuning }) => json('ts_tuning_info', ['string'], [JSON.stringify(tuning)]),
};

const answer = ({ data }) => {
  try { postMessage({ id: data.id, result: jobs[data.job](data) }); }
  catch (err) { asked = null; postMessage({ id: data.id, error: String(err?.message ?? err) }); }
};
onmessage = answer;
postMessage({ ready: true });
