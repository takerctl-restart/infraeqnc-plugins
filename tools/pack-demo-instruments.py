"""Makes the demo page's two instruments (site/tunesampler/instruments/) from Karoryfer Lecolds' originals (CC0):

    python tools/pack-demo-instruments.py <war-tuba folder> <shinyguitar folder> <TuneSamplerRender>

    https://github.com/sfzinstruments/karoryfer.war-tuba      at 5b62dd6ef6b00281bb734769e44a63f5e013018a
    https://github.com/sfzinstruments/karoryfer.shinyguitar   at 57243cca85277dbcc120ce17c6178032f93c80f3

Tubaborg is War Tuba's program 7 with every recording it uses. Shinyguitar keeps one of its four or five round robins
and two of its four strengths, each recording at most 6 s long. The recordings become 16-bit FLAC. FLAC does not carry
a WAV file's loop points, so they are written into the SFZ. Each folder gets the original's licence and an index.json
that lists its files for the page.
"""
import json
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile

tuba, guitar, render = map(pathlib.Path, sys.argv[1:4])
out = pathlib.Path(__file__).resolve().parent.parent / "site" / "tunesampler" / "instruments"
SAMPLE = re.compile(r"sample=(.+?\.wav)", re.I)


def loop_of(wav):
    """(start, end) of a WAV file's first loop, or None"""
    b = wav.read_bytes()
    at = 12
    while at + 8 <= len(b):
        size = struct.unpack("<I", b[at + 4:at + 8])[0]
        if b[at:at + 4] == b"smpl" and struct.unpack("<I", b[at + 36:at + 40])[0] > 0:
            return struct.unpack("<II", b[at + 52:at + 60])
        at += 8 + size + (size & 1)
    return None


def pack(source, name, programs, others, rename=lambda n: n, seconds=0):
    target = out / name
    shutil.rmtree(target, ignore_errors=True)
    samples = {p.name.lower() if p.parent.name == "Samples" else f"{p.parent.name}/{p.name}".lower(): p for p in (source / "Samples").rglob("*.wav")}
    jobs = {}
    for program in programs:
        text = (source / program).read_text(encoding="utf-8", errors="replace")

        def replaced(m):
            key = rename(re.sub(r"^.*samples/", "", m[1].replace("\\", "/"), flags=re.I)).lower()
            wav = samples[key]
            flac = "Samples/" + wav.relative_to(source / "Samples").with_suffix(".flac").as_posix()
            jobs[flac] = wav
            prefix = m[1].replace("\\", "/")
            prefix = prefix[: re.search(r"samples/", prefix, re.I).end()] if re.search(r"samples/", prefix, re.I) else ""
            line = f"sample={prefix}{flac[len('Samples/'):]}"
            loop = loop_of(wav)
            return line + (f"\nloop_mode=loop_continuous loop_start={loop[0]} loop_end={loop[1]}" if loop else "")

        file = target / program
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_text(SAMPLE.sub(replaced, text), encoding="utf-8", newline="\n")
    for other in others:
        (target / other).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source / other, target / other)
    with tempfile.TemporaryDirectory() as tmp:
        todo = pathlib.Path(tmp) / "list.txt"
        todo.write_text("".join(f"{seconds}\t{w.resolve()}\t{(target / f).resolve()}\n" for f, w in jobs.items()), encoding="utf-8")
        subprocess.run([str(render.resolve()), "--flac", str(todo)], check=True)
    files = sorted(p.relative_to(target).as_posix() for p in target.rglob("*") if p.is_file())
    index = [[f, os.path.getsize(target / f)] for f in files]
    (target / "index.json").write_text(json.dumps(index, separators=(",", ":")), encoding="utf-8", newline="\n")
    print(f"{name}: {len(jobs)} recordings, {sum(s for _, s in index) / 1e6:.1f} MB")


parts = [p.relative_to(tuba).as_posix() for p in sorted((tuba / "Programs" / "tubaborg").glob("*.sfz"))]
pack(tuba, "tubaborg", ["Programs/7-tubaborg.sfz", *parts],
     ["War_tuba.bank.xml", "GUI/7-tubaborg.xml", "LICENSE", "readme.txt", "GUI/war_tuba_tubaborg_controls.png", "GUI/smallish_sepia.png"])


def thinner(name):
    name = re.sub(r"_rr\d+_", "_rr1_", name, flags=re.I)
    return re.sub(r"_vl([1-4])_", lambda m: "_vl2_" if m[1] in "12" else "_vl4_", name, flags=re.I)


pack(guitar, "shinyguitar", [p.relative_to(guitar).as_posix() for p in sorted((guitar / "Programs").glob("*.sfz"))],
     ["Shinyguitar.bank.xml", "GUI/main.xml", "LICENSE", "readme.txt", "GUI/shinyguitar_gui.png", "GUI/shinyguitar_knob.png"],
     thinner, 6)
