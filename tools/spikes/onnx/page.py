#!/usr/bin/env python3
"""Render every voice and build the blind rating page. Run from the repository root: python3 -I tools/spikes/onnx/page.py"""
import array, base64, io, json, subprocess, tempfile, wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

LINES = ["Hi, I'm ready. What should we work on first?",
         "I found the problem. It was a missing comma, but the fix is easy.",
         "Unfortunately, the upload failed. The files are safe, and you can try again now.",
         "The API returned an error, so I opened a PR.",
         "Done!"]
NAMES = {"rms": "RMS, built in", "pico": "Kitten Pico, Eleanor", "nano": "Kitten Nano, Eleanor", "mini": "Kitten Mini int4, Eleanor",
         "mesm-heart": "mesm-tts Heart", "mesm-hadley": "mesm-tts Hadley", "mesm-miles": "mesm-tts Miles",
         "paradee-heart": "Paradee Heart", "paradee-puck": "Paradee Puck", "kokoro": "Kokoro Heart"}
root = Path("build/onnx-spike").resolve()
text = "".join(line + "\n" for line in LINES)

def render(name):
    with tempfile.TemporaryDirectory() as d:
        if name == "rms":
            subprocess.run([Path("build/rms/trv-bench").resolve(), '{"model":"rms"}', "0", "shaped"], cwd=d, input=text, text=True, check=True, capture_output=True)
            return [clip(16000, array.array("h", Path(d, f"{i}.pcm").read_bytes())) for i in range(len(LINES))]
        family = "kitten" if name in ("pico", "nano", "mini") else "kokoro"
        subprocess.run([root / "spike", "speak", family, root / "voices" / name, "misaki", d, "1", "1"], input=text, text=True, check=True, capture_output=True)
        out = []
        for i in range(len(LINES)):
            with wave.open(f"{d}/{i}.wav") as w:
                out.append(clip(w.getframerate(), array.array("h", w.readframes(w.getnframes()))))
        return out

def clip(rate, x):
    """Trim edge silence and match loudness, so neither gives a voice away."""
    n = rate // 50
    power = [sum(v * v for v in x[i:i + n]) / n for i in range(0, len(x) - n, n)]
    loud = [i for i, p in enumerate(power) if p > max(power) * 1e-4]
    x = x[max(0, loud[0] - 2) * n:(loud[-1] + 5) * n]
    speech = [p for p in power if p > max(power) * 1e-2]
    gain = min(2600 / (sum(speech) / len(speech)) ** 0.5, 32000 / max(map(abs, x)))
    level = 2600 / (sum(speech) / len(speech)) ** 0.5
    b = io.BytesIO()
    with wave.open(b, "wb") as w:
        w.setparams((1, 2, rate, 0, "NONE", "NONE"))
        w.writeframes(array.array("h", (int(v * gain) for v in x)).tobytes())
    return "data:audio/wav;base64," + base64.b64encode(b.getvalue()).decode(), len(x) / rate, gain / level

with ThreadPoolExecutor(4) as pool:
    voices = dict(zip(NAMES, pool.map(render, NAMES)))
print("seconds per line, * marks a clip whose peaks kept it quieter than the rest")
for name, clips in voices.items():
    print(f"{name:14}", " ".join(f"{s:5.2f}{'*' if q < 0.8 else ' '}" for _, s, q in clips))
data = {k: [u for u, _, _ in v] for k, v in voices.items()}
page = """<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Ten voices</title><style>
:root{color-scheme:light dark}body{font:16px/1.5 system-ui;max-width:44rem;margin:2rem auto;padding:0 1rem}
section{border-top:1px solid #8885;padding:1rem 0}h2{font-size:1.1rem;margin:0 0 .4rem}.line{display:flex;gap:.6rem;align-items:center;padding:.15rem 0}.line span{flex:1}
.row{display:flex;gap:.5rem;flex-wrap:wrap;align-items:center;margin-top:.6rem}
button{font:inherit;padding:.3rem .75rem;border:1px solid #8889;border-radius:6px;background:none;color:inherit;cursor:pointer;white-space:nowrap}
button[aria-pressed=true]{background:#1b6e4b;border-color:#1b6e4b;color:#fff}.bad[aria-pressed=true]{background:#a03020;border-color:#a03020}button.on{outline:2px solid #1b6e4b}
textarea{width:100%;height:16rem;font:13px/1.4 ui-monospace,monospace;box-sizing:border-box;margin-top:1rem}</style></head><body>
<h1>Ten voices</h1><p>Same five lines each, in random order, with loudness matched. Eleanor and RMS are hidden among them. Rate each voice as the one you would talk to every day, and mark any line that sounded wrong.</p>
<div id="list"></div><section><button id="done">Show results</button> <span id="count"></span><textarea id="out" readonly hidden aria-label="Results to copy"></textarea></section>
<script>const DATA=__DATA__,NAMES=__NAMES__,LINES=__LINES__,RATES=["Bad","OK","Good","Great"];
const el=(t,p={},...c)=>{const e=Object.assign(document.createElement(t),p);e.append(...c);return e},rate={},wrong={};let audio=new Audio,lit;
const order=Object.keys(DATA);for(let i=order.length-1;i;i--){const j=Math.floor(Math.random()*(i+1));[order[i],order[j]]=[order[j],order[i]]}
const count=()=>document.getElementById("count").textContent=Object.keys(rate).length+" of "+order.length+" rated";
function play(b,u){audio.pause();if(lit)lit.classList.remove("on");lit=b;b.classList.add("on");audio=new Audio(u);audio.onended=()=>b.classList.remove("on");audio.play()}
order.forEach((k,i)=>{const s=el("section",{},el("h2",{textContent:"Voice "+(i+1)}));wrong[k]=new Set;
 LINES.forEach((t,n)=>{const p=el("button",{textContent:"Play"}),w=el("button",{textContent:"Wrong",className:"bad"});p.setAttribute("aria-label","Play voice "+(i+1)+" line "+(n+1));p.onclick=()=>play(p,DATA[k][n]);
  w.setAttribute("aria-label","Mark voice "+(i+1)+" line "+(n+1)+" as wrong");w.setAttribute("aria-pressed",false);w.onclick=()=>{const on=!wrong[k].has(n);on?wrong[k].add(n):wrong[k].delete(n);w.setAttribute("aria-pressed",on)};
  s.append(el("div",{className:"line"},p,el("span",{textContent:t}),w))});
 const r=el("div",{className:"row"},"Overall:");RATES.forEach((t,v)=>{const b=el("button",{textContent:t});b.setAttribute("aria-pressed",false);b.onclick=()=>{rate[k]=v;for(const x of r.querySelectorAll("button"))x.setAttribute("aria-pressed",x===b);count()};r.append(b)});
 s.append(r);document.getElementById("list").append(s)});
count();document.getElementById("done").onclick=()=>{const o=document.getElementById("out");o.hidden=false;
 o.value=[...order].sort((a,b)=>(rate[b]??-1)-(rate[a]??-1)).map(k=>(RATES[rate[k]]??"Not rated")+"  "+NAMES[k]+" (voice "+(order.indexOf(k)+1)+")"+(wrong[k].size?"  wrong lines "+[...wrong[k]].map(n=>n+1).sort().join(","):"")).join("\\n")}</script></body></html>"""
for key, value in (("__DATA__", data), ("__NAMES__", NAMES), ("__LINES__", LINES)): page = page.replace(key, json.dumps(value, ensure_ascii=False))
Path("build/voices-listen.html").write_text(page, encoding="utf-8")
