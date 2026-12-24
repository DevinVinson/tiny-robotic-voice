# Tiny Robotic Voice handoff

This is a research snapshot for DevinVinson/tiny-robotic-voice at b721cd6. Check the current branch and any local changes before using these findings.

## Start here

Read TRV-roadmap.md for the evidence and proposed work orders. Open Listening-room.html in a browser for a blind comparison. See study/README.md for measurement boundaries, raw results, reproducibility and replay cases. Model weights are excluded.

## Suggested first conversation

Review the current checkout against docs/trv-research/TRV-roadmap.md. Identify which findings still apply. Propose a first PR for the long-utterance playback stall and UTF-8 chunk boundaries, with regression tests for both say and stream. Then outline parallel work on native ONNX inference, English pronunciation and streaming evaluation. Preserve the existing offline build, Flite defaults, JSONL compatibility, bounded queues and interruption behavior. Start with a plan and wait for implementation instructions.

## Decisions still open

- No neural voice has won a human listening test. Pico and Nano are prototype candidates.
- Neural timings are graph-only measurements on one Linux host with hand-entered phonemes. Validate real text and local hardware.
- The roadmap targets are proposals. Confirm release priorities and redistribution rights before shipping a pack.
