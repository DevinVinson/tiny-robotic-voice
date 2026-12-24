# TRV voice study • reproduction notes

Start with the roadmap and listening room. This directory contains source, input hashes, raw per-call CSV data, logs, 24 WAVs and a small set of difficult English test cases. No weights or runtime binaries are included. The samples are synthetic. Do not use them as training data or as evidence of human preference.

## What was run

Linux x86-64, Intel Xeon Platinum 8573C as reported by the guest, CPU quota 2 cores, shared host. CPython 3.12.14, NumPy 2.3.5, ONNX Runtime 1.23.2 CPU provider. Sequential model processes, one session per process. Top level uses two intra-op threads and one inter-op thread. Under one/ the only script change is one intra-op thread. No affinity pinning, CPU isolation or hardware playback. First sweep in order nano, pico, nano4, kokoro, danny. Second sweep pico, nano4, nano, kokoro. Wall time can drift with host load. Comparisons between sweeps are exploratory. No claim of an optimal thread count.

The runner measures only session.run on arrays prepared in memory. Each CSV has one pass for warmup and five timed passes. Column phrase indexes text.txt from 0. Time in ms, returned audio duration in seconds after Kitten end trim, real-time factor = run time / audio duration. summary.py prints four per-line warm medians in ms, then pooled median in ms and aggregate RTF. run.log reports one session construction per model excluding imports, style pack and vocab load. Linux ru_maxrss for the whole Python process includes libraries, buffers and allocator high-water marks. Neither number predicts a packaged C++ build. WAVs are pass zero. Only top-level WAVs are included. Unseeded graph noise can change waveforms.

Inputs are hand-written US English phoneme strings encoded per model. This deliberately removes the text frontend from the timing. They are approximations, not gold phonetics. In particular, test the upstream frontend's stress, reductions and rhotics before attributing errors to the model. Kitten uses the reference token recipe, duration trim and fades for a single initial chunk. Kokoro uses the ONNX export card's style indexing. No common EQ. TRV SLT uses full default Flite synthesis from raw text including TRV processing. The standalone HTML applies constant per-clip gain using FFmpeg loudnorm measurements. The WAVs in audio/ have no such adjustment. Listening page labels are shuffled per load and can be revealed. No network, telemetry, tracking or saved votes.

## Reproduce neural runs

In a fresh environment install the Python packages above. In a separate models directory acquire these files from Hugging Face. Revisions below are the repository heads returned during the study. The actual downloads used main, so verify file hashes against SHA256SUMS before running.

| Repository and revision | Remote files → local file names |
|---|---|
| [KittenML/kitten-tts-2-nano](https://huggingface.co/KittenML/kitten-tts-2-nano/tree/0843ae614780b04e4260c91b601e374c4b81250d) | kitten_tts_2_nano_en.onnx, voices_en.npz, vocab.json unchanged. kitten_tts_2_nano_en_int4.onnx → kit4.onnx |
| [KittenML/kitten-tts-2-pico](https://huggingface.co/KittenML/kitten-tts-2-pico/tree/a5632deac7d92f6178db814d933eba746a97f2dc) | kitten_tts_2_pico_en.onnx → pico.onnx, voices_en.npz → pvoices.npz, vocab.json → pvocab.json |
| [onnx-community/Kokoro-82M-v1.0-ONNX](https://huggingface.co/onnx-community/Kokoro-82M-v1.0-ONNX/tree/1939ad2a8e416c0acfeecc08a694d14ef25f2231) | onnx/model_quantized.onnx → kokmodel_quantized.onnx, voices/af_heart.bin → kokaf_heart.bin |
| [hexgrad/Kokoro-82M](https://huggingface.co/hexgrad/Kokoro-82M/tree/f3ff3571791e39611d31c381e3a41a3af07b4987) | config.json → kocab |

Use a working copy of study to preserve the original results. From the models directory, set STUDY to the absolute path of that copy.

```sh
sha256sum -c "$STUDY/SHA256SUMS"
mkdir -p "$STUDY/audio" "$STUDY/one/audio"
for m in nano pico nano4 kokoro danny; do python "$STUDY/bench.py" "$m"; done
for m in pico nano4 nano kokoro; do python "$STUDY/one/bench.py" "$m"; done
python "$STUDY/summary.py"
```

## Reproduce TRV probes

From a fresh TRV checkout of b721cd68ef85860bdddb67b0a716af0233cba602 run make test. The Linux build here failed in the vendored Flite command line tools after producing all required static archives. Only in that state, make -o flite test skips rebuilding them. All three suites then passed. Build the probe from the checkout using those objects. This probe never opens a device or waits on the oversized buffer.

```sh
g++ -std=c++17 -O2 -Iinclude "$STUDY/probe.cpp" \
  build/src/{chunker,flite_engine,audio_processing,text_normalizer}.o \
  -Lthird_party/flite/build/x86_64-linux-gnu/lib -lflite_cmu_us_slt \
  -lflite_cmu_us_rms -lflite_cmu_us_kal16 -lflite_usenglish -lflite_cmulex -lflite \
  -o "$STUDY/probe"
cd "$STUDY"
./probe
```

To regenerate the player run python player.py from the directory containing study/ and player.py, with FFmpeg on PATH. It converts the four raw SLT files and embeds all 24 clips.

## Replay seeds

cases.jsonl is an authored development set, separate from the four benchmark lines. Each record is a scenario for the future replay harness, not a literal JSONL protocol message. Send start, one append per part, then finish. Compare with the concatenation and with random valid UTF-8 fragmentations. Try 0, 40 and 160 ms gaps unless gap_ms is specified. For replace, finish the first input and interrupt during playback at the indicated delay, then start a fresh session with replacement and finish it. Use expect as a reviewer rubric, not exact-string equality. Cases with policy use that explicit reading mode. Create independent held-out templates before tuning.
