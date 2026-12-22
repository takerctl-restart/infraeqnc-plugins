// The audio thread lacks performance, which the generated tunesampler.js asks for as it starts. Imported before it.
globalThis.performance ??= { now: () => Date.now() };
