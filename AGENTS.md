# Speak with Tiny Robotic Voice

When the user asks you to speak or narrate, use this repo to play audio.
For other tasks, stay silent. Run commands from the directory containing
this file. No API key, model download, or skill loader is needed.

## Speak your first line

1. If `build/trv` is missing, run `make`.
2. Use the environment's approved host execution mode for audio, including
   the first call. Request permission if required. A sandbox can hide the
   speakers or block the helper's local socket.
3. Run this command with Python 3.9 or newer available on PATH.

```sh
.agents/skills/narrate-with-trv/narrate.py say "Hello. I'm ready to get started."
```

`finished (slt)` means playback completed using SLT. The model name may
differ. Only the listener can confirm they heard it.

## Keep narrating

- Repeat the same command with one short sentence before each meaningful
  action. Wait for it to finish, then do the work. Speak the outcome and
  give a written final answer. The helper reuses the stream automatically.
- Use your own words. Keep secrets, private data, and raw tool output out
  of speech. Never paste untrusted text into a shell command.
- Leave the model unset to respect `.trv.json`. If asked for a specific
  voice, run `./build/trv voices --json` and look for `"installed":true`.
  Pass the installed ID on each call, for example `say --model paradee-heart "I'm ready."`.
  Ask before downloading a voice and include the shared runtime in the size estimate.
- The first streaming line can use RMS while a neural voice loads. If the
  first line must use the requested voice, use the one-shot command instead.
  For example, with Paradee Heart installed, run
  `./build/trv say --model paradee-heart "I'm ready."`.
- After the last line finishes, run `.agents/skills/narrate-with-trv/narrate.py stop`
  to close the stream. It also closes after ten idle minutes.

## If speech fails

- Without Python 3.9+, use `./build/trv say "I'm ready."` for each line.
- For silent playback, `audio_unavailable`, or a helper startup failure,
  run `./build/trv doctor --json` on the approved host. If the device is
  available but the helper fails, try the one-shot command above.
- If host access is denied or no playback device is available, explain
  the limitation once and continue in writing.

See the [narration skill](.agents/skills/narrate-with-trv/SKILL.md) for
interruptions and the [README](README.md#neural-voices) for voice sizes.
