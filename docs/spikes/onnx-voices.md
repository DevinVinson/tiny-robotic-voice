# Spike: ONNX voices with Flite's front end

2026-12-24, Apple M1 Pro. Code: `tools/spikes/onnx/`. Outputs: `build/onnx-spike/` and `build/onnx-listen.html` (git-ignored).

**Question:** can one small C++ adapter run different open voices without eSpeak NG (GPL-3.0) or a Python front end?

**Answer so far:** yes, technically. One adapter runs Kitten Pico and Norman (Piper) from Flite's own pronunciations. The owner found Pico's Eleanor much better than RMS, and rejected Norman for clear mispronunciations and an unintelligible "Done!".

## Measured

Eight benchmark prompts, 25 warm passes per setting (`bench.py` now does 15, to finish sooner), resident model.

| | Pico, Eleanor | Norman int8 |
|---|---:|---:|
| Voice files | 8.5 MB | 19.3 MB |
| Installed with runtime (stripped) and program | 40.5 MB | 51.4 MB |
| Same, compressed with xz | about 15 MB | about 21 MB |
| Process start to ready | 0.28 s | 0.44 s |
| First sentence computed, 1 thread, median / worst | 116 / 302 ms | 66 / 205 ms |
| Compute per second of speech, 1 thread | 0.058 s | 0.034 s |
| CPU per minute of speech, 1 thread | 3.6 s | 2.2 s |
| Peak memory | 134 MB | 221 MB |

Two or four threads shorten the wait but use slightly more CPU. Flite's text step takes under 0.4 ms per prompt. Other apps were running (load average 3), so treat these as typical, not best case. "Start" used files already in the disk cache.

**The runtime is the size problem.** The official macOS ONNX Runtime library is 47.6 MB, or 31.3 MB stripped: larger than either voice. A custom build with only the operators these voices use should be much smaller, but was not tried.

## Pronunciation

Flite's lexicon and rules need no extra data. A table maps its sounds to each model's symbols.

- **Against Kitten's own dictionary** (117,330 words): 77% identical, 91% identical apart from unstressed vowels, 4.6% symbol error. On words in TRV's own docs, 79% and 88%. The dictionary is a reference, not proof of what sounds right, and it has odd entries of its own.
- **Beattie's voices expect British symbols.** The seven configs checked all name eSpeak voice `en`, which is British, even for American speakers. One mapping should therefore cover Norman, Kristin, John, Bryce, Cori, LJSpeech and Jenny. Only Norman was run, and no eSpeak output was available to compare with.
- **Technical words were wrong in the built-in voices too.** Flite read API as "oppy", URL as "earl" and PR as "Puerto Rico". Fixed the same day in `src/text_normalizer.cpp`.

## Problems found

- **Norman babbles after single words.** "Done!" lasts 2.7 to 4.6 seconds. Lower randomness does not help. Removing the end punctuation, which the adapter now does, brings most to between 0.5 and 1.8 seconds, and "Fixed" to about 2. Two-word phrases are fine. The int8 conversion was not ruled out as the cause. "Done!" is also far quieter than his other lines.
- **Pico handles single words normally** (0.75 to 0.85 seconds).
- Sample rates differ (16, 22.05 and 24 kHz), so TRV needs one resampling step before playback.
- Norman's file exposes speed and randomness only, with no pitch control.

## Next

See [the voice shortlist](voice-shortlist.md).

## Reproduce

Sources, with SHA-256:

| File, saved under `build/onnx-spike/dl/` | SHA-256 |
|---|---|
| [ONNX Runtime 1.32.0, macOS arm64](https://github.com/microsoft/onnxruntime/releases/tag/v1.32.0), unpacked in `ort/` | `8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043` |
| [Norman int8, sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx/releases/tag/tts-models), unpacked in `norman/` | `cb481a514bc213ccf3899391c0f27fdcc4e4b814ec30496f28089a027b5aa01b` |
| [`kitten_tts_2_pico_en.onnx`](https://huggingface.co/KittenML/kitten-tts-2-pico) as `pico/pico.onnx` | `1968e082b71154a1e0e64ebea01d659b75683729b23869d021e183364dcd338a` |

Pico's `vocab.json`, `voices_en.npz` and `cmu_misaki_us.json` come from the same Pico repository, in `build/pico-demo/model/`. The Norman archive includes eSpeak data, which the spike does not use. `prepare.py` and `page.py` now also cover the shortlist voices, so run `tools/spikes/onnx/fetch.sh` first; the original three-voice page is no longer generated. The page also needs `make VOICE=rms bench`.

```sh
python3 -I tools/spikes/onnx/prepare.py build/onnx-spike/dl build/pico-demo/model build/onnx-spike/voices
sh tools/spikes/onnx/build.sh
python3 -I tools/spikes/onnx/score.py build/onnx-spike/spike build/pico-demo/model/cmu_misaki_us.json README.md DEVELOPMENT.md docs/english-speech-plan.md tools/bench/prompts.txt
python3 -I tools/spikes/onnx/bench.py
python3 -I tools/spikes/onnx/page.py
```
