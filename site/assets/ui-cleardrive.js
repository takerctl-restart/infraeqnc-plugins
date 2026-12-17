// ClearDrive's window for the demo: the same layout as the VST3 editor
// (plugins/ClearDrive/Source/PluginEditor.cpp). Mounted by demo.js through manifest.json "ui".
//
// The VST3's preset bar also saves and deletes your own presets; the demo offers only the three
// factory presets (plugins/ClearDrive/Source/PresetManager.cpp).

const PRESETS = [
  { name: 'Default', values: {} },
  { name: 'Backing', values: { width: 0.6 } },
  { name: 'Lead', values: { gain: 42, lead: 8, leadFreq: 2000, width: 0.2, output: -6 } },
];
const PRESET_TIP = '最初から入っているプリセットです。書いていないつまみは初期値になります';

export function mount(api) {
  const { el, manifest, params, values, indexOf, setValue, makeKnob, makeSection } = api;
  el.classList.add('cd');
  el.innerHTML = `${api.header()}<div class="cd-presets" role="radiogroup" aria-label="プリセット" title="${PRESET_TIP}"></div><div class="cd-sections"></div>`;

  const body = el.querySelector('.cd-sections');
  const sections = manifest.layout.sections.map((def) => {
    let sec;
    if (def.toggle) {
      sec = makeSection(def);
      if (def.dim === false) sec.classList.add('no-dim');
    } else {
      sec = document.createElement('section');
      sec.className = 'section';
      sec.innerHTML = `<h3 class="sec-title">${def.label}</h3><div class="knobs"></div>`;
      def.knobs.forEach((id) => sec.querySelector('.knobs').append(makeKnob(id)));
    }
    sec.querySelector('.knobs').classList.add('cols-6');
    body.append(sec);
    sec.sync?.();
    return sec;
  });

  const bar = el.querySelector('.cd-presets');
  const buttons = PRESETS.map((pr) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.setAttribute('role', 'radio');
    b.textContent = pr.name;
    b.addEventListener('click', () => {
      params.forEach((p, i) => setValue(i, pr.values[p.id] ?? p.default));
      el.querySelectorAll('.knob').forEach((k) => k.render());
      sections.forEach((s) => s.sync?.());
      mark();
    });
    bar.append(b);
    return b;
  });
  // A preset is lit while every parameter still has its value
  function mark() {
    buttons.forEach((b, k) => {
      const v = PRESETS[k].values;
      const same = params.every((p, i) => Math.abs(values[i] - (v[p.id] ?? p.default)) < 1e-6);
      b.setAttribute('aria-checked', String(same));
    });
  }
  mark();
  el.addEventListener('pointerup', mark);
  el.addEventListener('keyup', mark);
  el.addEventListener('wheel', mark, { passive: true });
  el.addEventListener('dblclick', mark);
  return null;
}
