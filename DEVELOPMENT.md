# Development measurements

Measurements from the first verified MVP build on macOS arm64 (2026-08-23).
They are engineering observations, not product guarantees.

| Measurement | Result |
| --- | ---: |
| Unstripped executable | 3,024,736 bytes |
| `doctor --json` wall time | 0.19 seconds on first measured run |
| `say` wall time, including ~2.25 seconds of speech and drain | 2.53 seconds |
| KAL16 sample rate | 16,000 Hz mono signed 16-bit PCM |
| First real synthesis fixture | 53,546 frames |

The environment sandbox prevented reliable resident-memory sampling through
`time -l`/`ps`, so no memory number is recorded yet. Queue memory is bounded by
design: 64 KiB of owned pending text, 20 seconds of queued mono PCM, and a 1 MiB
protocol-line limit.

The development acceptance fixture produced `speaking` after the first of three
timed fragments, before fragments two and three were sent. It then interrupted an
obsolete session and completed a replacement without restarting the process.
`say` and the full fixture both exited successfully through the default Core Audio
device. Human confirmation of what was physically audible remains a release step.

## Compact build experiments

Local macOS arm64 measurements on the Phase 1 working tree based on b721cd6.
Each single-voice build used the same Makefile defaults. The full executable
was 14,988,448 bytes with all three original voices. The optional 8 kHz Kal
voice uses the already vendored diphone data and a separate build.

| Single voice | Executable bytes | Warm CPU seconds per minute of audio | p95 synthesis RTF | Worker peak KiB |
| --- | ---: | ---: | ---: | ---: |
| Kal16 | 5,677,136 | 0.03 | 0.0006 | 12,416 |
| Kal | 3,085,152 | 0.06 | 0.0010 | 8,512 |
| SLT | 5,979,120 | 0.51 | 0.0089 | 24,352 |
| RMS | 6,671,712 | 0.52 | 0.0092 | 23,744 |

These results cover in-memory synthesis including normal text processing,
waveform shaping and gain. Each voice ran the nine supplied prompts once to
warm up and 12 more times for measurement (108 calls). The worker's peak
includes engine initialization. Executable sizes exclude notices and system
libraries. Timing excludes process startup, waiting for text, audio buffering
and playback. The results are a single-machine comparison without a controlled
LLM load. They establish neither audible latency nor listener preference.

Reproduce from the repository root with fresh output directories.

```sh
for voice in kal16 kal slt rms; do
    make VOICE="$voice" all test bench || exit 1
    wc -c "build/$voice/trv"
    python3 tools/bench/run.py "build/$voice/trv-bench" --repeat 12 --out "build/run-$voice" || exit 1
done
python3 tools/bench/compare.py build/run-kal16 build/run-kal build/run-slt build/run-rms --out build/listen.html
```

The 955-byte regression case completed in both headless delivery paths with
real SLT. The queue tests exercise stalled writes, interrupt and replacement,
ring wraparound and the fade. Core Audio initialization was verified with
`doctor --json`. Audible interrupt latency and end-to-end startup still need
device measurements. The CI matrix covers Linux and macOS builds and a
Windows portable-core test job. Windows CLI playback still requires a port of
the POSIX input and signal handling.
