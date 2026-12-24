# Headless voice benchmark

From the repository root, build the worker and run its Python 3 standard library driver. No speaker, installed speech service or model download is required. Choose a fresh output directory for each run.

```sh
make bench
python3 tools/bench/run.py build/trv-bench --out build/baseline --compare-dsp

make VOICE=kal16 bench
python3 tools/bench/run.py build/kal16/trv-bench --out build/compact --repeat 12
```

The driver discovers the linked voices and runs each in a fresh process. Use `--settings '{"speed":1.2,"expression":0.5}'` to try a different configuration across voices. Pass a UTF-8 file with one utterance per line via `--prompts`. Use synthetic inputs only. The resulting WAVs contain the words supplied. The worker processes each line as one whole request, so use short phrases rather than files of arbitrary size.

Each configuration has `calls.csv` and zero-indexed WAVs corresponding to lines in [prompts.txt](prompts.txt). Pass zero supplies listening samples and warms the engine. It is excluded from all warm metrics. The default five subsequent passes measure 45 calls. The optional bypass skips waveform shaping including EQ, trimming, leveling, pauses and fades. It retains normalization, Flite prosody hooks and output gain. Listen for legibility and harshness with similar playback loudness. Check durations as shaping can also change the amount of silence.

## Reading summary.json

- `init_ms` measures one in-process engine construction. `first_call_ms` measures synthesis of the entire first line after construction. Neither includes process startup, device initialization, text buffering, playback queues or time to first sound.
- `warm_rtf` divides total warm synthesis and output gain wall time by total returned audio time. Smaller is faster. `warm_p95_rtf` is the nearest-rank percentile of per-call ratios over all prompts. CPU seconds per audio minute use process CPU time on macOS and Linux. Disk writes and WAV conversion are outside the timed sections.
- `peak_kib` is process peak resident memory sampled after each request on macOS and Linux. It includes the driver and loaded engine, and is null where unavailable. For installed size, measure the corresponding production executable and required assets separately.
- The report includes the worker and normalized prompt file hashes, OS, architecture, pass count and settings patch. Record the source revision, build flags, hardware and concurrent workload alongside results. Compare builds with matching inputs, alternate their order and rerun under representative load. Increase `--repeat` and `--timeout` for longer studies. These measurements are exploratory and impose no pass/fail budget.

## Listen side by side

Generate a self-contained comparison from runs using identical prompts and distinct model/mode labels. The page embeds the prompts and WAV files. Use synthetic text and keep the file local. Clips are unmodified and have no loudness matching. Use Python 3.9 or newer.

```sh
python3 tools/bench/compare.py build/baseline build/run-kal --out build/listen.html
```

Here `build/run-kal` is a fresh run generated using the single-voice `make VOICE=kal bench` worker at `build/kal/trv-bench`.

## Quick blind test on macOS

After generating all four compact runs as described in [DEVELOPMENT.md](../../DEVELOPMENT.md), run
`python3 tools/bench/listen.py --auto` to play four rounds with macOS afplay.
Omit `--auto` to pause between rounds, repeat individual voices and reveal labels
with `?`. Letters are randomized once per run. Press Ctrl-C to stop during playback.
