"""Make the demo's built-in sample: a mono plucked-guitar arpeggio (Karplus-Strong), 8 s, loops cleanly.

Mono on purpose: WideChorus is meant for mono sources, so the widening is easy to hear.
Usage: python tools/make_sample.py  ->  site/assets/sample.wav
"""
import math
import random
import struct
import wave
from pathlib import Path

SR = 44100
BEAT = 0.25                    # 8th notes at 120 BPM
LENGTH = 8.0
CHORDS = [                     # Am - F - C - G, one bar each
    [45, 52, 57, 60, 64, 60, 57, 52],
    [41, 48, 53, 57, 60, 57, 53, 48],
    [48, 55, 60, 64, 67, 64, 60, 55],
    [43, 50, 55, 59, 62, 59, 55, 50],
]

random.seed(7)
out = [0.0] * int(SR * LENGTH)


def pluck(start, midi, dur=1.6, amp=0.32):
    f = 440.0 * 2 ** ((midi - 69) / 12)
    period = SR / f
    n = int(period)
    frac = period - n
    buf = [random.uniform(-1, 1) for _ in range(n)]
    # soften the attack a little (pick near the middle of the string)
    buf = [0.5 * (buf[i] + buf[i - 1]) for i in range(n)]
    s0 = int(start * SR)
    count = int(dur * SR)
    idx = 0
    prev = 0.0
    for k in range(count):
        a, b = buf[idx], buf[(idx + 1) % n]
        y = a + frac * (b - a)
        new = 0.996 * 0.5 * (y + prev)
        prev = y
        buf[idx] = new
        idx = (idx + 1) % n
        pos = (s0 + k) % len(out)  # wrap the tail so the loop point is seamless
        out[pos] += amp * y


for bar, notes in enumerate(CHORDS):
    for step, midi in enumerate(notes):
        pluck(bar * 2.0 + step * BEAT, midi)

peak = max(abs(v) for v in out)
scale = 0.5 / peak  # about -6 dBFS
path = Path(__file__).resolve().parent.parent / "site" / "assets" / "sample.wav"
with wave.open(str(path), "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, v * scale)) * 32767)) for v in out))
print(f"wrote {path} ({path.stat().st_size} bytes)")
