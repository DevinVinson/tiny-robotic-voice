#!/usr/bin/env python3
"""Time both spike voices. Run from the repository root: python3 -I tools/spikes/onnx/bench.py"""
import csv, os, re, statistics, subprocess
from pathlib import Path

root = Path("build/onnx-spike")
prompts = Path("tools/bench/prompts.txt").read_text()
print("voice   threads  cold ready  ready  first sentence p50/worst  compute/audio  CPU s per audio min  peak MB")
for family, name, style in (("kitten", "pico", "misaki"), ("piper", "norman", "gb")):
    for threads in (1, 2, 4):
        ready, peak, rows, cpu = [], [], [], []
        for _ in range(3):
            before = os.times()
            run = subprocess.run([root / "spike", "speak", family, root / "voices" / name, style, "-", str(threads), "6"],
                                 input=prompts, text=True, capture_output=True, check=True)
            after = os.times()
            got = list(csv.DictReader(run.stdout.splitlines()))
            used = after.children_user + after.children_system - before.children_user - before.children_system
            cpu.append(used / sum(float(r["audio_s"]) for r in got) * 60)
            rows += [r for r in got if r["pass"] != "0"]
            ready.append(float(re.search(r"ready_ms (\S+)", run.stderr)[1]))
            peak.append(float(re.search(r"peak_mb (\S+)", run.stderr)[1]))
        first = [float(r["first_ms"]) for r in rows]
        ratio = sum(float(r["total_ms"]) for r in rows) / 1000 / sum(float(r["audio_s"]) for r in rows)
        print(f"{name:7} {threads:7}  {ready[0]:7.0f} ms {statistics.median(ready):4.0f} ms  {statistics.median(first):8.0f} / {max(first):.0f} ms"
              f"  {ratio:13.3f}  {statistics.median(cpu):19.1f}  {statistics.median(peak):7.0f}")
