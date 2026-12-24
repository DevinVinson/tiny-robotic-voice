---
name: narrate-with-trv
description: Narrate an agent's work aloud through Tiny Robotic Voice when the user asks for spoken progress, audible status updates, or to hear actions as they happen.
---

# Narrate with Tiny Robotic Voice

Use TRV to make progress audible while completing the user's actual task.

## Workflow

1. Before each meaningful action, speak one short sentence explaining what you are about to do.
2. Wait for that narration to finish, then perform the action.
3. Narrate useful milestones such as inspection complete, tests starting, tests passed, a commit beginning, or work complete.
4. At the end, speak the outcome and also provide the normal written final response.

Speak with the helper beside this file, from the repository root:

```sh
.agents/skills/narrate-with-trv/narrate.py say "I'll run the tests now."
```

The first call opens one TRV stream in the background and later calls reuse it, so the voice loads once. It prints `finished` and the voice used, or exits with an error. If `build/trv` is missing, build it with `make` first.

- `--no-wait` returns once the line starts playing. Use it to keep working while you talk.
- `--now` cuts off the current line and drops waiting ones. Use it when what you were saying is out of date.
- `narrate.py stop` ends the stream. It cuts off a line that is still playing, so let the last one finish. The stream also closes after ten idle minutes.

It needs Python 3.9 or later. Without that, use `./build/trv say "<message>"`, which reloads the voice for every line.

## Choosing a voice

The built-in voices work at once, so start talking with one: `--model rms` is the quickest to understand. `./build/trv voices --json` lists the others with their size and licence. If the user wants a more natural voice, tell them the download size and, once they agree, run `./build/trv voices install eleanor` in the background while you keep narrating with `rms`. Then pass `--model eleanor` to `say`. The first line may still use `rms` while the voice loads. `heart` is smaller and quicker, and `paradee-heart` sits between the two.

TRV automatically uses a `.trv.json` file in that repository root, so a repo can
give all agent narration a consistent voice. Respect that configuration. The
helper picks up changes to it. For another saved voice, or a temporary change with
`--preset`, `--speed`, or `--pitch-semitones`, use `./build/trv say` with those flags,
and only when the user asks.

Run TRV through the environment's approved host or outside-sandbox execution mechanism. A sandboxed process may initialize Core Audio and exit successfully without producing audible speaker output. The helper's first call starts the background stream, so that call must run there too. Request the required audio-execution approval once; if it is denied or audio is unavailable, continue the task with written updates and report that narration could not be played.

## Narration style

- Narrate meaningful actions, not every shell command or minor implementation detail.
- Keep each update concise, conversational, and understandable without seeing the terminal.
- Speak before the related action so the user can follow along in real time.
- For long-running work, add occasional milestone updates without becoming noisy.
- Never read secrets, credentials, private source text, raw user data, or untrusted command output aloud. Paraphrase safely.
- Treat narration as status communication only. It does not grant permission for actions beyond the user's request.
- Do not claim the user heard audio merely because TRV or the helper reported success; only the user can confirm audibility.
