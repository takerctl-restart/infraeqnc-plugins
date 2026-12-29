// Runs a plugin's WebAssembly DSP inside the audio thread.
// Bypass plays the input delayed by the plugin's latency (as a DAW's delay compensation would),
// so switching A/B never shifts the timing. "Level match" turns the louder of the two down to the
// loudness of the quieter one (never up, so nothing can clip), so the comparison is not decided by volume.

// A file may hold broken samples (NaN, infinity); one of them would silence the page for good
const sound = (v) => (Math.abs(v) < 1e4 ? v : 0);

class PluginDemoProcessor extends AudioWorkletProcessor {
  constructor(options) {
    super();
    const { wasm, defaults, meterCount = 4, sidechain = false, tapInput = false, tapOutput = false } = options.processorOptions;
    this.meterCount = meterCount;
    this.sidechain = sidechain;
    const module = new WebAssembly.Module(wasm);
    const imports = {};
    for (const imp of WebAssembly.Module.imports(module)) {
      (imports[imp.module] ??= {})[imp.name] = () => 0; // nothing in the DSP needs the host
    }
    this.x = new WebAssembly.Instance(module, imports).exports;
    if (this.x._initialize) this.x._initialize();
    this.x.plug_init(sampleRate);
    defaults.forEach((v, i) => this.x.plug_set(i, v));

    this.latency = this.x.plug_latency();       // read again every block: some plugins change it with a setting
    this.dry = null;                                // ring of the input for the bypass, sized by ensureDry()
    this.dryPos = 0;
    this.ensureDry(this.latency);

    this.bypass = false;
    this.mixT = 0;                                  // 0 = plugin, 1 = bypass
    this.mixStep = 1 / (0.015 * sampleRate);        // 15 ms crossfade
    this.match = true;
    this.eWet = 0; this.eDry = 0;
    this.eCoeff = Math.exp(-1 / (1.5 * sampleRate));
    this.wetGain = 1; this.dryGain = 1;
    this.stoppedFor = -1;                           // samples since the visitor pressed stop, -1 while playing
    this.tail = 1;
    this.sinceMeter = 0;
    this.scope = new Float32Array(2 * 2048);       // what is heard, interleaved L R, for the vectorscope
    this.scopePos = 0;
    // Everything that came in since the last message: mono, or with tapInput 2 both sides interleaved
    this.tap = tapInput ? { data: new Float32Array(16384), n: 0, stereo: tapInput === 2 } : null;
    this.tapOut = tapOutput ? { data: new Float32Array(16384), n: 0 } : null; // and what the plugin made of it, both sides
    if (sidechain) {                                // mono, for a spectrum analyser: input before processing, key, plugin output
      this.anSelf = new Float32Array(4096); this.anKey = new Float32Array(4096); this.anOut = new Float32Array(4096); this.anPos = 0;
    }

    this.port.onmessage = (e) => {
      const m = e.data;
      if (m.type === 'param') this.x.plug_set(m.index, m.value);
      else if (m.type === 'bypass') this.bypass = m.on;
      else if (m.type === 'match') this.match = m.on;
      else if (m.type === 'playing') this.stoppedFor = m.on ? -1 : 0;
    };
  }

  // The dry ring must hold the latency plus one block (FineTune's latency is 16384 at 192 kHz).
  // A power of two, so indices wrap with a mask. Grows (rarely) when a setting raises the latency.
  ensureDry(latency) {
    const need = latency + 128 + 1;
    if (this.dry && this.dry[0].length >= need) return false;
    let size = 16384;
    while (size < need) size *= 2;
    this.dry = [new Float32Array(size), new Float32Array(size)];
    this.dryPos = 0;
    return true;
  }

  writeDry(inL, inR, n) {
    const mask = this.dry[0].length - 1;
    for (let i = 0; i < n; i++) {
      const k = (this.dryPos + i) & mask;
      this.dry[0][k] = inL ? sound(inL[i]) : 0;
      this.dry[1][k] = inL ? sound(inR[i]) : 0;
    }
  }

  view(ch, n) { return new Float32Array(this.x.memory.buffer, this.x.plug_buffer(ch), n); }

  process(inputs, outputs) {
    const input = inputs[0];
    const out = outputs[0];
    const n = out[0].length;
    const inL = input[0], inR = input[1] ?? input[0];

    const bL = this.view(0, n), bR = this.view(1, n);
    if (inL) for (let i = 0; i < n; i++) { bL[i] = sound(inL[i]); bR[i] = sound(inR[i]); }
    else { bL.fill(0); bR.fill(0); }
    if (this.tap) for (let i = 0; i < n && this.tap.n < this.tap.data.length; i++) {
      if (this.tap.stereo) { this.tap.data[this.tap.n++] = bL[i]; this.tap.data[this.tap.n++] = bR[i]; }
      else this.tap.data[this.tap.n++] = 0.5 * (bL[i] + bR[i]);
    }
    if (this.sidechain) {
      const key = inputs[1] ?? [];
      const kL = this.view(4, n), kR = this.view(5, n);
      if (key[0]) { kL.set(key[0]); kR.set(key[1] ?? key[0]); } else { kL.fill(0); kR.fill(0); }
      this.x.plug_key(key[0] ? 1 : 0);
      for (let i = 0; i < n; i++) {
        this.anSelf[this.anPos] = 0.5 * (bL[i] + bR[i]);
        this.anKey[this.anPos] = 0.5 * (kL[i] + kR[i]);
        this.anPos = (this.anPos + 1) & 4095;
      }
    }
    // The input goes into the dry ring from the host's arrays, not from the WebAssembly buffers:
    // those views are detached if the DSP grows its memory while processing.
    this.writeDry(inL, inR, n);
    this.x.plug_process(n);
    this.latency = this.x.plug_latency();
    if (this.ensureDry(this.latency)) this.writeDry(inL, inR, n); // a new, larger ring starts with this block
    const mask = this.dry[0].length - 1;
    const wL = this.view(2, n), wR = this.view(3, n);

    if (this.tapOut) for (let i = 0; i < n && this.tapOut.n < this.tapOut.data.length; i++) {
      this.tapOut.data[this.tapOut.n++] = wL[i];
      this.tapOut.data[this.tapOut.n++] = wR[i];
    }

    // Loudness is compared only while the dry sound plays. In its pauses a reverb rings on alone; measuring then
    // would turn it down further and further.
    let sounds = 0;
    for (let i = 0; i < n; i++) { const d = this.dry[0][(this.dryPos + i - this.latency) & mask], e = this.dry[1][(this.dryPos + i - this.latency) & mask]; sounds += d * d + e * e; }
    const listen = sounds / (2 * n) > 1e-7; // -70 dB

    // A plugin that can be reset may sound for ever after stop (PlainDelay past 100 %): its tail fades from the 4th to the 6th second
    if (this.x.plug_reset && this.stoppedFor >= 0) {
      this.stoppedFor += n;
      const tail = Math.min(1, Math.max(0, 3 - this.stoppedFor / (2 * sampleRate)));
      if (tail === 0 && this.tail > 0) this.x.plug_reset();
      this.tail = tail;
    } else this.tail = 1;
    if (this.tail < 1) for (let i = 0; i < n; i++) { wL[i] *= this.tail; wR[i] *= this.tail; }

    for (let i = 0; i < n; i++) {
      // latency-aligned dry
      const r = (this.dryPos + i - this.latency) & mask;
      const dL = this.dry[0][r], dR = this.dry[1][r];

      if (listen) {
        this.eWet = this.eCoeff * this.eWet + (1 - this.eCoeff) * 0.5 * (wL[i] * wL[i] + wR[i] * wR[i]);
        this.eDry = this.eCoeff * this.eDry + (1 - this.eCoeff) * 0.5 * (dL * dL + dR * dR);
      }

      const target = this.bypass ? 1 : 0;
      if (this.mixT < target) this.mixT = Math.min(target, this.mixT + this.mixStep);
      else if (this.mixT > target) this.mixT = Math.max(target, this.mixT - this.mixStep);

      const gw = this.wetGain, gd = this.dryGain, t = this.mixT;
      out[0][i] = gw * wL[i] + t * (gd * dL - gw * wL[i]);
      out[1][i] = gw * wR[i] + t * (gd * dR - gw * wR[i]);
      if (this.anOut) this.anOut[(this.anPos - n + i) & 4095] = 0.5 * (wL[i] + wR[i]); // same slots as this block's input
      this.scope[this.scopePos] = out[0][i];
      this.scope[this.scopePos + 1] = out[1][i];
      this.scopePos = (this.scopePos + 2) % this.scope.length;
    }
    this.dryPos = (this.dryPos + n) & mask;

    let wTarget = 1, dTarget = 1;
    if (this.match && this.eDry > 1e-9 && this.eWet > 1e-9) {
      const r = Math.min(8, Math.max(0.125, Math.sqrt(this.eWet / this.eDry))); // wet / dry loudness
      if (r > 1) wTarget = 1 / r; else dTarget = r;
    }
    this.wetGain += 0.05 * (wTarget - this.wetGain);
    this.dryGain += 0.05 * (dTarget - this.dryGain);

    this.sinceMeter += n;
    if (this.sinceMeter >= sampleRate / 30) {
      this.sinceMeter = 0;
      const scope = new Float32Array(this.scope.length); // oldest first
      scope.set(this.scope.subarray(this.scopePos));
      scope.set(this.scope.subarray(0, this.scopePos), this.scope.length - this.scopePos);
      const msg = {
        scope,
        type: 'meters',
        latency: this.latency,
        sampleRate,
        values: Array.from({ length: this.meterCount }, (_, i) => this.x.plug_meter(i)),
        wetDb: 20 * Math.log10(this.wetGain),
        dryDb: 20 * Math.log10(this.dryGain),
      };
      const transfer = [scope.buffer];
      if (this.tap) { msg.input = this.tap.data.slice(0, this.tap.n); this.tap.n = 0; transfer.push(msg.input.buffer); }
      if (this.tapOut) { msg.output = this.tapOut.data.slice(0, this.tapOut.n); this.tapOut.n = 0; transfer.push(msg.output.buffer); }
      if (this.sidechain) { // oldest first
        const order = (a) => { const o = new Float32Array(a.length); o.set(a.subarray(this.anPos)); o.set(a.subarray(0, this.anPos), a.length - this.anPos); return o; };
        msg.analyser = { self: order(this.anSelf), key: order(this.anKey), out: order(this.anOut), keyConnected: !!(inputs[1] ?? [])[0] };
        transfer.push(msg.analyser.self.buffer, msg.analyser.key.buffer, msg.analyser.out.buffer);
      }
      this.port.postMessage(msg, transfer);
    }
    return true;
  }
}

registerProcessor('plugin-demo', PluginDemoProcessor);
