#!/usr/bin/env python3
"""Lay out the downloaded models for the spike. Run with: python3 -I prepare.py <dl> <pico-model-dir> <out>"""
import ast, json, shutil, sys, zipfile
from pathlib import Path

dl, pico, out = map(Path, sys.argv[1:4])

def folder(name, model):
    d = out / name
    d.mkdir(parents=True, exist_ok=True)
    shutil.copy(model, d / "model.onnx")
    return d

def tokens(d, vocab):
    (d / "tokens.txt").write_text("".join(f"{c} {i}\n" for c, i in vocab.items() if len(c) == 1))

def pack(npz, voice):
    raw = zipfile.ZipFile(npz).read(voice + ".npy")
    size = int.from_bytes(raw[8:10], "little")  # .npy version 1 header
    header = ast.literal_eval(raw[10:10 + size].decode())
    assert raw[6] == 1 and header["descr"] == "<f4" and not header["fortran_order"] and header["shape"][-1] == 256, header
    return raw[10 + size:]

d = folder("norman", dl / "norman/en_US-norman-medium.onnx")
shutil.copy(dl / "norman/tokens.txt", d / "tokens.txt")
for name, model, home in (("pico", dl / "pico/pico.onnx", pico), ("nano", dl / "nano/model.onnx", dl / "nano"),
                          ("mini", dl / "mini/model.onnx", dl / "mini")):
    d = folder(name, model)
    vocab = json.loads((home / "vocab.json").read_text())
    tokens(d, vocab.get("vocab", vocab))
    (d / "style.f32").write_bytes(pack(home / "voices_en.npz", "eleanor"))
mesm = json.loads((dl / "mesm/tokenizer.json").read_text())["model"]["vocab"]
for voice in ("heart", "hadley", "miles"):
    tokens(folder("mesm-" + voice, dl / f"mesm/{voice}.onnx"), mesm)
config = json.loads((dl / "paradee/config.json").read_text())
for voice in ("af_heart", "am_puck"):
    d = folder("paradee-" + voice[3:], dl / "paradee/model.onnx")
    tokens(d, config["vocab"])
    (d / "voice.txt").write_text(str(config["voices"].index(voice)))
d = folder("kokoro", dl / "kokoro/model.onnx")
tokens(d, json.loads((dl / "kokoro/tokenizer.json").read_text())["model"]["vocab"])
shutil.copy(dl / "kokoro/af_heart.bin", d / "style.f32")
for d in sorted(out.iterdir()):
    print(f"{d.name:14} {sum(f.stat().st_size for f in d.iterdir()) / 1e6:6.1f} MB")
