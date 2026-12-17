"""Makes site/assets/sample-key.wav: the stand-in "other track" for the RelativeComp demo.

A synthesized drum pattern (kick, snare, closed hi-hat) at 120 BPM, 8 seconds (4 bars), mono, 44.1 kHz,
the same length as site/assets/sample.wav so the two loop together. Everything is generated here,
so the sample has no third-party rights.  Run:  python tools/make-key-sample.py
"""
import math
import random
import struct
import wave
from pathlib import Path

FS = 44100
SECONDS = 8.0
BPM = 120.0
N = int(FS * SECONDS)
out = [0.0] * N
rand = random.Random(3)


def add(start, length, f):
    for i in range(length):
        j = start + i
        if j >= N:
            break
        out[j] += f(i / FS)


def kick(t):
    # pitch falls from 120 Hz to 45 Hz; phase is the integral of the frequency
    f0, f1, k = 120.0, 45.0, 30.0
    phase = 2 * math.pi * (f1 * t + (f0 - f1) * (1 - math.exp(-k * t)) / k)
    return 0.9 * math.sin(phase) * math.exp(-t * 7.0)


def snare(t):
    tone = 0.3 * math.sin(2 * math.pi * 190 * t) * math.exp(-t * 25)
    noise = (rand.random() * 2 - 1) * 0.45 * math.exp(-t * 14)
    return tone + noise


def hat(t):
    return (rand.random() * 2 - 1) * 0.12 * math.exp(-t * 70)


beat = 60.0 / BPM
for b in range(int(SECONDS / beat)):
    at = int(b * beat * FS)
    if b % 4 in (0, 2) or b % 8 == 7:          # kick on 1 and 3, plus a push into the next bar
        add(at, int(0.6 * FS), kick)
    if b % 4 in (1, 3):                         # snare on 2 and 4
        add(at, int(0.35 * FS), snare)
    for e in range(2):                          # eighth-note hats
        add(at + int(e * beat / 2 * FS), int(0.08 * FS), hat)

peak = max(abs(v) for v in out)
scale = 0.5 / peak                              # about -6 dBFS
target = Path(__file__).resolve().parent.parent / "site" / "assets" / "sample-key.wav"
with wave.open(str(target), "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(FS)
    w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, v * scale)) * 32767)) for v in out))
print(f"wrote {target} ({N / FS:.1f} s)")
