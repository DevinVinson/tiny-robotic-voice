#!/usr/bin/env python3
"""Build a standalone, offline listening page from matching compact benchmarks."""

import argparse
import base64
import hashlib
import html
import json
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("runs", type=Path, nargs="+", help="compact benchmark output directories")
parser.add_argument("--out", type=Path, required=True)
parser.add_argument("--prompts", type=Path, default=Path(__file__).with_name("prompts.txt"))
args = parser.parse_args()
prompts = args.prompts.read_text(encoding="utf-8").splitlines()
digest = hashlib.sha256(("\n".join(prompts) + "\n").encode()).hexdigest()
voices = {}
for run in args.runs:
    report = json.loads((run / "summary.json").read_text(encoding="utf-8"))
    if report["prompts_sha256"] != digest:
        parser.error(f"Prompt mismatch in {run}")
    for name, metrics in report["results"].items():
        if Path(name).name != name or name in ("", ".", "..") or name in voices:
            parser.error(f"Invalid or duplicate configuration {name!r}")
        voices[name] = (run / name, metrics)

page = ["""<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>TRV · Voice comparison</title>
<style>
body{font:16px/1.5 system-ui;background:#f4f6f3;color:#183631;margin:4% auto;padding:0 4%;max-width:1120px}
h1{letter-spacing:-.04em;font-size:2.3rem;margin:0}h2{font-size:1.15rem;margin:2em 0 .6em}
section{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,235px),1fr));gap:12px}
article{background:white;border:1px solid #d6dfda;border-radius:14px;padding:16px}
small{display:block;color:#4b625c;margin:.3em 0 1em}audio{width:100%;height:42px}
</style>
<h1>Tiny Robotic Voice</h1>
<p>Compare the same words across builds. Times show warm CPU seconds per minute of speech.
These clips use the original output levels. Playback is local.</p>"""]
for i, prompt in enumerate(prompts):
    page.append(f"<h2>{i+1:02d} &nbsp; {html.escape(prompt)}</h2><section>")
    for name, (folder, metrics) in voices.items():
        data = base64.b64encode((folder / f"{i:02}.wav").read_bytes()).decode("ascii")
        label = html.escape(name.removesuffix("-shaped").upper())
        cpu = metrics["warm_cpu_s_per_audio_min"]
        page.append(f'<article><b>{label}</b><small>{cpu:.3f} CPU s/min</small>'
                    f'<audio controls preload="none" aria-label="{label} prompt {i+1}" '
                    f'src="data:audio/wav;base64,{data}"></audio></article>')
    page.append("</section>")
page.append("""<script>
document.addEventListener('play', event => {
  for (const clip of document.querySelectorAll('audio')) if (clip !== event.target) clip.pause();
}, true);
</script></html>""")
with args.out.open("x", encoding="utf-8") as out:
    out.write("\n".join(page))
