#!/usr/bin/env python3
"""Time to talk: from launching a voice to having one short sentence ready to play. Silent.

Run from the repository root: python3 -I tools/bench/talk.py [voice ...]
TRV's own voices run by default: install the neural ones first with `trv voices install`. Names of
voices in build/onnx-spike/voices run through the spike.
"Launch" covers the whole process: loading the voice, speaking and exiting. It leaves out opening
the speaker, which costs every voice the same. "Lead" is silence at the start of the clip.
"""
import array, csv, re, statistics, subprocess, sys, tempfile, time, wave
from pathlib import Path

TEXT = "Hello, I am ready to talk.\n"
LAUNCHES = 5
root = Path.cwd()
spike = root / "build/onnx-spike"
FAMILY = {"pico": "kitten", "nano": "kitten", "mini": "kitten", "norman": "piper"}

TRV = {"rms": root / "build/rms/trv-bench", "eleanor": root / "build/trv-bench", "heart": root / "build/trv-bench", "paradee-heart": root / "build/trv-bench"}

def command(name, folder, passes):
    if name in TRV:
        return [TRV[name], '{"model":"%s"}' % name, str(passes - 1), "shaped"]
    family = FAMILY.get(name, "kokoro")
    return [spike / "spike", "speak", family, spike / "voices" / name, "gb" if family == "piper" else "misaki", folder, "2", str(passes)]

def lead_ms(name, folder):
    if name in TRV:
        rate, x = 16000 if name == "rms" else 24000, array.array("h", Path(folder, "0.pcm").read_bytes())
    else:
        with wave.open(f"{folder}/0.wav") as w:
            rate, x = w.getframerate(), array.array("h", w.readframes(w.getnframes()))
    n = rate // 100
    power = [sum(v * v for v in x[i:i + n]) for i in range(0, len(x) - n, n)]
    return 10 * next(i for i, p in enumerate(power) if p > max(power) * 1e-3)

names = sys.argv[1:] or list(TRV)
prompts = Path("tools/bench/prompts.txt").read_text()
print("voice          files MB  launch first/median/worst ms  lead ms  running: first sentence ms  x real time  peak MB")
for name in names:
    with tempfile.TemporaryDirectory() as work:
        times = []
        for _ in range(LAUNCHES):
            start = time.perf_counter()
            subprocess.run(command(name, work, 1), cwd=work, input=TEXT, text=True, capture_output=True, check=True)
            times.append((time.perf_counter() - start) * 1000)
        lead = lead_ms(name, work)
        run = subprocess.run(command(name, work, 2), cwd=work, input=prompts, text=True, capture_output=True, check=True)
    rows = [r for r in csv.DictReader(run.stdout.splitlines()) if r["pass"] != "0"]
    if name in TRV:
        first = [float(r["wall_ms"]) for r in rows]
        total, audio = sum(first), sum(int(r["frames"]) / int(r["hz"]) for r in rows)
        peak, size = int(rows[-1]["peak_kib"]) * 1024 / 1e6, float("nan")
    else:
        first = [float(r["first_ms"]) for r in rows]
        total, audio = sum(float(r["total_ms"]) for r in rows), sum(float(r["audio_s"]) for r in rows)
        peak = float(re.search(r"peak_mb (\S+)", run.stderr)[1])
        size = sum(f.stat().st_size for f in (spike / "voices" / name).iterdir()) / 1e6
    print(f"{name:14} {size:8.1f}  {times[0]:8.0f} {statistics.median(times):6.0f} {max(times):6.0f}      {lead:7}  {statistics.median(first):15.0f}  {audio / total * 1000:18.0f}  {peak:7.0f}", flush=True)
