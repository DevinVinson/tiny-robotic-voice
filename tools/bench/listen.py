#!/usr/bin/env python3
"""Short blind comparison of locally rendered TRV voices on macOS."""

import argparse
import hashlib
import json
import random
import shutil
import subprocess
import sys
import time
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VOICES = ("kal16", "kal", "slt", "rms")
ROUNDS = (1, 3, 2, 8)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--auto", action="store_true", help="play all rounds without stopping")
    args = parser.parse_args()
    player = shutil.which("afplay")
    if not player:
        sys.exit("This test needs macOS afplay. Open build/listen.html for browser playback.")
    prompts = Path(__file__).with_name("prompts.txt").read_text(encoding="utf-8").splitlines()
    digest = hashlib.sha256(("\n".join(prompts) + "\n").encode()).hexdigest()
    clips = {}
    seconds = 0.0
    for voice in VOICES:
        folder = ROOT / "build" / ("run-" + voice)
        report = json.loads((folder / "summary.json").read_text(encoding="utf-8"))
        if report["prompts_sha256"] != digest:
            sys.exit(f"Prompt mismatch in {folder}. Regenerate the samples.")
        for index in ROUNDS:
            clip = folder / (voice + "-shaped") / f"{index:02}.wav"
            with wave.open(str(clip)) as wav:
                seconds += wav.getnframes() / wav.getframerate()
            clips[index, voice] = clip

    order = list(VOICES)
    random.shuffle(order)
    choices = dict(zip("ABCD", order))
    print(f"Four voices · four rounds · about {round(seconds + 6)} seconds of playback")
    print("Letters stay the same throughout. Ctrl-C stops playback.")
    if not args.auto:
        print("Press Enter to play each round, or A–D to hear one voice.")
    for number, index in enumerate(ROUNDS, 1):
        print(f"\n{number}/4  {prompts[index]}", flush=True)
        while True:
            key = "" if args.auto else input("[Enter] play all  [A–D] solo  [N] next  [?] reveal  [Q] quit > ").strip().upper()
            if key == "Q":
                return
            if key == "N":
                break
            if key == "?":
                reveal(choices)
                continue
            if key and key not in choices:
                continue
            for label in ([key] if key else choices):
                print(f"  ▶ {label}", flush=True)
                subprocess.run([player, str(clips[index, choices[label]])], check=True)
                time.sleep(0.4)
            if args.auto:
                break
    reveal(choices)


def reveal(choices):
    print("  ".join(f"{letter} = {voice.upper()}" for letter, voice in choices.items()))


if __name__ == "__main__":
    try:
        main()
    except (EOFError, KeyboardInterrupt):
        print()
    except (OSError, ValueError, wave.Error, subprocess.CalledProcessError) as exc:
        sys.exit(f"Listening test failed. {exc}\nSee DEVELOPMENT.md for sample generation.")
