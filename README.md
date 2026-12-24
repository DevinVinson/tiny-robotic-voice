# Tiny Robotic Voice

Local streaming text-to-speech for AI agents.

## Give your agent a voice

Open this repo in your coding agent and ask it to try this prompt.

> Read AGENTS.md and use Tiny Robotic Voice to narrate your work aloud.
> Tell me what this repo does, explore how it works, and suggest one improvement.
> Leave the files unchanged.

To try it yourself, run these commands from the repo root in a terminal
with speaker access. The helper needs Python 3.9+. The default build
includes three voices and works offline.

```sh
make
./build/trv doctor --json
.agents/skills/narrate-with-trv/narrate.py say "Hello. I'm ready to get started."
```

Look for `"output_device":"available"` and then `finished (slt)` or another
voice name. If a sandbox reports no audio or you hear nothing, run the
audio commands on the host with permission. Without Python, use
`./build/trv say "Hello."`.

See [AGENTS.md](AGENTS.md) for the full workflow and [narration controls](#narration-for-agents)
for switching voices and interrupting speech.

## Features

- Streams partial responses before generation is complete
- Runs locally with no API key or cloud speech. Only `trv voices install` uses the network
- Adds natural neural voices with one command, while a built-in voice speaks at once
- Bundles Flite's `cmu_us_slt` and `cmu_us_rms` ClusterGen voices plus `cmu_us_kal16` diphone
- Adds prosody contour shaping (natural declination, rising questions, clause continuations, and word-rhythm pacing) and lightweight EQ/tone DSP
- Cleans common AI agent text (smart quotes, markdown emphasis, `snake_case`, `camelCase`, arrows, and abbreviations) and says developer terms such as API, PR, JSON, and `stdin` correctly before synthesis
- Interrupts obsolete speech cleanly without restarting the process
- Keeps text and audio memory bounded

Primary platform is **macOS on Apple Silicon**. Linux x86-64 and arm64 builds
are experimental. The bundled voices are English-focused and intentionally robotic;
the optional neural voices sound natural.

## Build and try the CLI

Install Apple's Command Line Tools if necessary, then build:

```sh
make
./build/trv doctor
./build/trv say "Tiny Robotic Voice is working. Ready for the next step?"
./build/trv say --model rms --preset warm "This uses the deeper ClusterGen voice."
./build/trv say --model kal16 --preset tiny "This uses the classic diphone voice."
```

The repository vendors pinned source revisions of Flite, miniaudio, and yyjson.
Building does not download dependencies, models, or voices. ONNX Runtime's headers are
vendored too; its library is only opened when a neural voice is used. Flite is configured
without its own audio layer; TRV sends its in-memory PCM directly to miniaudio.

## Neural voices

```sh
./build/trv voices                  # list voices; add --json for agents
./build/trv voices install eleanor
./build/trv say --model eleanor "The tests passed. Ready for the next step?"
```

| Voice | Download | Launch to first sentence ready | Next sentences | Peak memory |
| --- | ---: | ---: | ---: | ---: |
| `rms`, built in | none | 26 ms | 21 ms | 24 MB |
| `heart`, smallest and quickest | 3 MB | 231 ms | 10 ms | 260 MB |
| `paradee-heart` | 8 MB | 270 ms | 46 ms | 357 MB |
| `eleanor`, best liked | 10 MB | 401 ms | 95 ms | 136 MB |

Measured on an Apple M1 Pro without opening the speaker. The first install also
downloads [ONNX Runtime](https://github.com/microsoft/onnxruntime), once: 39 MB
on macOS, 11 to 13 MB on Linux. Installing neural voices on Linux is untested.

Files go to `~/.local/share/trv`, or to `$TRV_HOME` if set. Each comes from a
pinned address and must match a pinned SHA-256 checksum before it is used. Running
`install` again checks the files and replaces any that are damaged. Delete the folder
to remove them. Installing needs `curl` and `tar`.

In `stream`, a session never waits for a neural voice to load. A session that starts
too early uses RMS (or the build's own voice) from start to finish, and
`session_started` reports the voice in use. The next session after loading uses the
neural voice. `say` waits for the voice you asked for.

Neural voices follow speed, pitch, and gain. They ignore `expression`, because their
intonation comes from the model.

## Compact builds

Keep the standard executable or build just one voice into a separate binary.
Kal16 is the fast diphone option. Experimental Kal uses 8 kHz speech for a
smaller executable and a narrower frequency range. SLT and RMS are also
available individually.

```sh
make VOICE=kal16 all test
./build/kal16/trv say --no-config "The tests passed."
make VOICE=kal all test
./build/kal/trv doctor --json
```

The selected voice becomes the default for that binary. A configuration or
session requesting an omitted model returns an error. The standard build
still defaults to SLT and includes RMS and Kal16. See the
[headless benchmark](tools/bench/README.md) for WAV comparisons and timings.

## Streaming

Start `./build/trv stream` as a foreground child process. Standard input and
output use newline-delimited JSON. Standard output contains protocol events only;
diagnostics go to standard error. `ready` means the speech engine, bundled voices,
playback device, audio callback, and workers are all usable.

```jsonl
{"type":"ready","voice":{"model":"slt","preset":"default","speed":1.0,"pitch_semitones":0.0,"expression":1.0,"gain_db":0.0}}
{"type":"start","session":"response-42","voice":{"model":"rms","preset":"tiny"}}
{"type":"session_started","session":"response-42","voice":{"model":"rms","preset":"tiny","speed":1.1,"pitch_semitones":4.0,"expression":0.7,"gain_db":-1.0}}
{"type":"append","session":"response-42","text":"The interesting thing "}
{"type":"accepted","session":"response-42","bytes":22}
{"type":"append","session":"response-42","text":"is that speech can begin early."}
{"type":"accepted","session":"response-42","bytes":31}
{"type":"speaking","session":"response-42"}
{"type":"finish","session":"response-42"}
{"type":"finished","session":"response-42"}
{"type":"shutdown"}
{"type":"shutting_down"}
```

Each line sent to the process must contain exactly one JSON object. Producer
fragment boundaries have no speech meaning: TRV reconstructs text and commits
phrases at sentence, newline, clause, preferred-size, or hard-size boundaries. A
400 ms generation pause also flushes useful buffered text. `finish` flushes the
remainder and emits `finished` only after valid audio drains.

An optional integer `seq` on `append` is echoed by `accepted` or `backpressure`
errors. Unknown properties are ignored for forward compatibility. Lines larger
than 1 MiB are rejected.

The optional `voice` object on `start` accepts the same settings as the CLI and
is fixed for that session. `ready` reports process defaults, while
`session_started` reports the effective settings after session overrides.

## Voice controls and repository presets

Both `say` and `stream` accept these options:

- `--model slt|rms|kal16|eleanor|heart|paradee-heart` — select `slt` (clear ClusterGen, default), `rms` (deeper ClusterGen), `kal16` (classic diphone), or an installed neural voice
- `--preset default|warm|tiny|deep|flat`
- `--speed 0.6..1.8` — semantic speed multiplier; larger is faster
- `--pitch-semitones -12..12` — relative pitch shift
- `--expression 0..2` — pitch variation and prosody flow; zero is monotone (built-in voices only)
- `--gain-db -24..6` — output gain with saturating PCM clipping
- `--config <path>` — load a specific JSON preset
- `--no-config` — ignore automatic repository configuration

For a consistent voice within one repository, commit a `.trv.json` file at its
root. TRV checks only the current working directory, avoiding an unexpected
configuration inherited from a parent directory. Start from
`.trv.example.json`:

```json
{
  "model": "rms",
  "preset": "tiny",
  "speed": 1.1,
  "pitch_semitones": 4,
  "expression": 0.7,
  "gain_db": -1
}
```

The file may contain a model, preset, individual settings, or any combination.
Individual values override the preset. Presets change acoustic controls without
changing the selected model. Resolution order is built-in defaults, JSON
configuration, CLI options, then a streaming session's `start.voice` object.
The default model is `slt`; select `rms` for a deeper ClusterGen voice or `kal16` for the classic diphone voice. Unknown keys, models,
or presets, invalid JSON, non-finite numbers, and out-of-range values fail
explicitly. Configuration is limited to 64 KiB.

Examples:

```sh
./build/trv say --speed 1.25 --pitch-semitones 2 "A quick custom voice."
./build/trv say --model rms "Use ClusterGen for this call."
./build/trv stream --config voices/reviewer.json
./build/trv say --no-config "Use the built-in default for this one call."
```

## Narration for agents

The [`narrate-with-trv`](.agents/skills/narrate-with-trv/SKILL.md) skill lets a coding
agent talk while it works. Its helper keeps one `trv stream` open between commands, so
the voice loads once:

```sh
.agents/skills/narrate-with-trv/narrate.py say --model rms "I'll run the tests now."
.agents/skills/narrate-with-trv/narrate.py say "The tests are complete."
.agents/skills/narrate-with-trv/narrate.py stop
```

Each call waits for playback by default. Add `--no-wait` after `say` to
return when speech starts, or `--now` to interrupt and replace queued
speech. Use `stop` after the last line finishes. An idle stream closes
automatically after ten minutes.

Use `./build/trv voices --json` to find installed voices. Pass `--model` on
each line to keep the same override, or omit it to use the repo's
`.trv.json` settings. The helper reports the voice it actually used.
For a [neural voice](#neural-voices) that must speak the first line,
use `./build/trv say --model paradee-heart "Hello."` once that voice is installed.

## Interrupt and replace

```jsonl
{"type":"start","session":"old"}
{"type":"append","session":"old","text":"This is now obsolete and should stop."}
{"type":"interrupt","session":"old"}
{"type":"interrupted","session":"old"}
{"type":"start","session":"new"}
{"type":"append","session":"new","text":"This is the replacement."}
{"type":"finish","session":"new"}
```

Interruption invalidates buffered text, queued synthesis, synthesis already in
progress, queued PCM, and the PCM currently being consumed. A replacement session
can start immediately through the already-open device.

## Commands and exit codes

- `trv doctor [--json]` checks platform, Flite, both voices, Core Audio, and the
  default playback device without speaking.
- `trv voices [--json]` lists every voice, with its download size and licence.
- `trv voices install <id>` downloads and checks a neural voice.
- `trv say [voice options] <text>` synthesizes, plays, drains, and exits.
- `trv stream [voice options]` runs the foreground JSONL protocol until
  `shutdown`, stdin EOF, SIGINT, or SIGTERM.

Exit codes are `0` for success, `2` for CLI misuse, `3` for an unsupported
environment, `4` when audio is unavailable, `5` for an internal failure, and `6`
for invalid or unreadable voice configuration. Protocol errors do not terminate
a healthy stream.

Stable protocol error codes currently include `invalid_json`, `invalid_message`,
`missing_field`, `invalid_field`, `unknown_type`, `line_too_large`,
`invalid_state`, `invalid_voice_settings`, `backpressure`, `synthesis_failed`,
`audio_unavailable`, `unsupported_environment`, and `internal_error`.

## Bounds and privacy

Pending unsynthesized text is capped at 64 KiB, queued audio at approximately 20
seconds, and individual protocol lines at 1 MiB. When text capacity is exhausted,
an append is rejected with a recoverable `backpressure` error; accepted text is
never silently dropped. The reader remains available for `interrupt` and
`shutdown` while audio is saturated.

TRV has no telemetry. Only `trv voices install` makes network requests, to GitHub and
Hugging Face, and it sends no text. Streamed text is parsed as a
JSON string and passed only to the speech engine. It never becomes a command,
option, filename, lifecycle instruction, or log message.

Both `say` and `stream` split long text at UTF-8 boundaries and send at most
40 ms of PCM per write. Short exclamations such as “Done!” can commit immediately.
A trailing numeric period can wait for more digits until idle or finish, subject
to the phrase limit. A stalled device with pending frames fails after five seconds
without progress. Failed turns emit an error and do not emit `finished`.

## Development and acceptance

Run hardware-independent tests, including real in-memory Flite synthesis. They need no
network. With every neural voice installed, the second command speaks through them too:

```sh
make test
TRV_TEST_VOICES=1 build/tests/test_voices
python3 tests/test_narrate.py   # the agent skill's helper, with a stand-in for TRV
```

Then perform the speaker test:

```sh
./tools/acceptance_producer.py ./build/trv
```

You should hear streamed speech start before all three fragments arrive, obsolete
speech stop, and replacement speech finish. This physical-speaker check is
required for release and cannot be replaced by CI.

## Current limitations

This MVP supports one session and English-focused voices with acoustic controls. It has
no daemon, server, GUI, SSML, cloud fallback, or Windows build.
