#!/usr/bin/env python3
"""Measure complete in-memory synthesis and save first-pass audio for listening."""

import argparse
import csv
import hashlib
import json
import math
import platform
import statistics
import subprocess
import sys
import tempfile
import wave
from pathlib import Path


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def summary(rows):
    warm = [row for row in rows if int(row["pass"]) > 0]
    seconds = [int(row["frames"]) / int(row["hz"]) for row in warm]
    ms = [float(row["wall_ms"]) for row in warm]
    rtfs = sorted(t / (1000 * duration) for t, duration in zip(ms, seconds))
    peak = max(int(row["peak_kib"]) for row in rows)
    return {
        "init_ms": float(rows[0]["init_ms"]),
        "first_call_ms": float(rows[0]["wall_ms"]),
        "warm_calls": len(warm),
        "warm_wall_median_ms": statistics.median(ms),
        "warm_wall_max_ms": max(ms),
        "warm_rtf": sum(ms) / (1000 * sum(seconds)),
        "warm_p95_rtf": rtfs[math.ceil(0.95 * len(rtfs)) - 1],
        "warm_cpu_s_per_audio_min": sum(float(r["cpu_ms"]) for r in warm) * 0.06 / sum(seconds),
        "peak_kib": peak if peak >= 0 else None,
    }


def run(args, prompts, model, mode):
    folder = args.out / f"{model}-{mode}"
    folder.mkdir()
    settings = dict(args.settings, model=model)
    command = [args.binary, json.dumps(settings), str(args.repeat), mode]
    with tempfile.TemporaryDirectory() as work:
        result = subprocess.run(command, cwd=work, input=prompts, stdout=subprocess.PIPE,
                                check=True, timeout=args.timeout)
        (folder / "calls.csv").write_bytes(result.stdout)
        rows = list(csv.DictReader(result.stdout.decode("ascii").splitlines()))
        if len(rows) != (args.repeat + 1) * prompts.count(b"\n"):
            raise ValueError("Incomplete benchmark output")
        for row in rows:
            if row["pass"] != "0":
                continue
            number = int(row["prompt"])
            pcm = (Path(work) / f"{number}.pcm").read_bytes()
            if len(pcm) != 2 * int(row["frames"]):
                raise ValueError(f"Unexpected PCM length for prompt {number}")
            with wave.open(str(folder / f"{number:02}.wav"), "wb") as wav:
                wav.setparams((1, 2, int(row["hz"]), 0, "NONE", "NONE"))
                wav.writeframes(pcm)
    stats = summary(rows)
    print(f"{folder.name:14} {stats['init_ms']:9.2f} {stats['first_call_ms']:10.2f}"
          f" {stats['warm_rtf']:9.4f} {stats['warm_p95_rtf']:9.4f}"
          f" {stats['warm_cpu_s_per_audio_min']:10.2f} {stats['peak_kib'] or '-':>10}")
    return stats


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path, help="path to trv-bench built by make bench")
    parser.add_argument("--out", type=Path, required=True, help="fresh results directory")
    parser.add_argument("--prompts", type=Path, default=Path(__file__).with_name("prompts.txt"))
    parser.add_argument("--settings", type=json.loads, default={}, help="voice JSON without model")
    parser.add_argument("--repeat", type=int, default=5, help="timed passes per configuration")
    parser.add_argument("--timeout", type=int, default=120, help="seconds per configuration")
    parser.add_argument("--compare-dsp", action="store_true", help="also run without audio shaping")
    args = parser.parse_args()
    if args.repeat < 1 or args.timeout < 1:
        parser.error("repeat and timeout must be positive")
    if not isinstance(args.settings, dict) or "model" in args.settings:
        parser.error("settings must be a JSON object without model")
    lines = args.prompts.read_text(encoding="utf-8").splitlines()
    if not lines or any(not line.strip() or "\0" in line for line in lines):
        parser.error("expected non-empty UTF-8 prompts, one per line, without NUL")
    if args.out.exists():
        parser.error("output already exists, use a new directory")

    args.binary = args.binary.resolve()
    models = subprocess.check_output([args.binary, "--voices"], text=True).split()
    modes = ["shaped", "bypass"] if args.compare_dsp else ["shaped"]
    prompts = ("\n".join(lines) + "\n").encode()
    args.out.mkdir(parents=True)
    report = {
        "platform": platform.platform(),
        "machine": platform.machine(),
        "bench_sha256": digest(args.binary),
        "prompts_sha256": hashlib.sha256(prompts).hexdigest(),
        "settings_patch": args.settings,
        "repeat": args.repeat,
        "results": {},
    }
    print("configuration    init_ms   first_ms       RTF   p95_RTF  CPU_s/min   peak_KiB")
    for model in models:
        for mode in modes:
            report["results"][f"{model}-{mode}"] = run(args, prompts, model, mode)
    (args.out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(str(exc))
