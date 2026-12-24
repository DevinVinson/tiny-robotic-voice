# Voice shortlist

2026-12-24. Goal: voices comparable to Kitten Pico's Eleanor, for an agent to install quickly, pick from and talk with. Small is preferred; 50 to 100 MB is fine if the result earns it.

**Listening so far:** Eleanor is much better than RMS. RMS is good enough as the instant first voice. Norman was rejected: clear mispronunciations, and "Done!" was unintelligible.

Sizes come from the published files. Speeds marked **[U]** are the authors' own, on different machines. Voices 1 to 7 have since been run here: see the results at the end. Voices 8 to 10 have not.

## Works with the current adapter

These use the same phoneme alphabet as Pico, and every symbol our Flite mapping produces is in their vocabularies. Each needs only small input changes.

| # | Voice | Download | English voices | Licence | Speed, 1 thread | Why test it |
|---|---|---:|---|---|---|---|
| 1 | [Kitten Pico](https://huggingface.co/KittenML/kitten-tts-2-pico) | 8.5 MB | Eleanor and others | Apache-2.0 | 17x, measured here | Baseline |
| 2 | [mesm-tts Phonon voices](https://huggingface.co/mesmertech/mesm-tts) | 5.3 MB each | 9: Hadley, Wren, Everly, Bryony, Maeve, Miles, Trevor, Hugh, Edwin (6.5 MB) | Apache-2.0 | 82–106x **[U]** | Most variety per megabyte |
| 3 | [mesm-tts Heart](https://huggingface.co/mesmertech/mesm-tts) | 2.6 MB | 1 | Apache-2.0 | 274x **[U]** | Smallest; could become the quick first voice |
| 4 | [Paradee-8M v1.3](https://huggingface.co/sahilmahendrakar/Paradee-8M-v1.3) | 8.5 MB | 4: Heart, Puck, Isabella, Fable | Apache-2.0 | 62x **[U]** | Four voices in one file |
| 5 | [Kitten Nano](https://huggingface.co/KittenML/kitten-tts-2-nano) | 17.9 MB | 10, Eleanor included | Apache-2.0 | About 5x, earlier study | Is a bigger Eleanor audibly better? |
| 6 | [Kitten Mini](https://huggingface.co/KittenML/kitten-tts-2-mini) | 48 MB int4, 83 MB int8 | 11, Eleanor included | Apache-2.0 | Unknown | Best Eleanor; tests the 50–100 MB range |
| 7 | [Kokoro 82M](https://huggingface.co/onnx-community/Kokoro-82M-v1.0-ONNX) | 93 MB | Many | Apache-2.0 | Slower than real time, earlier study | Quality reference for 3 and 4 |

Kitten and Kokoro sizes are the model plus one 0.5 MB voice. The British voices would need a British mapping. All of these also need ONNX Runtime (31 MB stripped, 7.5 MB compressed), once.

## Needs its own engine or front end

| # | Voice | Download | Licence | Extra work |
|---|---|---:|---|---|
| 8 | [Phonon 31M](https://huggingface.co/gradium/phonon-31m-en) | 65 MB plus a 9 MB program | Apache-2.0 | Reads text directly and streams, with 42 English voices. Its own Rust engine replaces ONNX Runtime |
| 9 | [tiny-voca](https://huggingface.co/n4ze3m/tiny-voca) | 21 MB | Apache-2.0 | Its own phoneme alphabet. The best option for steering moods |
| 10 | [Inflect Nano v2](https://huggingface.co/owensong/Inflect-Nano-v2-ONNX) | 16 MB | Apache-2.0 | Expects eSpeak phonemes, the area where Norman failed |

## Left out

- **Smaller Phonon models (4.5M, 13.3M) and Phonon 40M:** CC BY-NC, so not freely usable.
- **[Supertonic 3](https://huggingface.co/Supertone/supertonic-3):** 398 MB, with use restrictions in its licence.
- **Pocket TTS:** about 125 MB in int8. Phonon 31M builds on it and is smaller.
- **Piper voices, Norman included:** on hold until we know whether our phonemes or the voice caused the errors.

## Time to talk

Apple M1 Pro. Launch to a complete short sentence, ready to play, 20 launches (`tools/bench/talk.py`):

| Voice | First launch | Typical | Worst |
|---|---:|---:|---:|
| RMS, built in | 203 ms | 22 ms | 203 ms |
| Pico, Eleanor | 386 ms | 383 ms | 396 ms |

Opening the speaker adds up to about 0.1 s to either. These use files already in the disk cache. Almost all of Pico's time is loading, so a running process answers faster: its first sentence takes about 85 ms with two threads.

From nothing, on this connection: cloning took 8.3 s, and the public version then built in 18.5 s. That is **about 27 seconds to a talking RMS**.

**Proposed bar for a downloadable voice:** talking within 0.5 s of launch, and preferred to Eleanor on at least some lines.

## Making it easy for an agent

1. **Publish a prebuilt download.** RMS compresses to 3.3 MB, so it would replace the 27-second clone and build. The repository has no releases yet, and no description or topics to help agents find it.
2. **Talk first, upgrade second.** RMS speaks at once while the chosen voice downloads in the background.
3. **Give the agent facts to choose from:** `trv voices --json` with size, licence, gender, accent, style and measured time to talk.

## Results, 2026-12-24

Voices 1 to 7 all run through the one adapter, from Flite's pronunciations, with no unknown symbols. Their clip lengths agree with each other, so none babbles as Norman did.

**Blind listening verdict (one listener, 2026-12-24).** Good: Pico, Nano, Kokoro, Paradee Heart, Paradee Puck and mesm-tts Heart. OK: RMS, Mini, Hadley and Miles. Six voices were marked wrong on "The API returned an error, so I opened a PR." (Mini, Kokoro, both Paradee voices, mesm-tts Heart and Miles).

**Built into TRV:** `eleanor` (Pico), rated Good with nothing marked wrong, and `heart` (mesm-tts), rated Good and the smallest and quickest. `paradee-heart` was added afterwards, when the listener called it "also very good". Paradee Puck is the best next candidate: Good, and male.

**The API line, fixed:** abbreviations reached the voices as separate words, `ˈA pˈi I`. TRV now joins them the way the voices were trained, `ˌApˌiˈI`. The listener confirmed by ear that the line now sounds right in both voices.

Apple M1 Pro, two threads, silent. Launch is 10 whole-process launches of one short sentence.

| Voice | Files | Launch to sentence ready | Silence at start of clip | First sentence, already running | Times real time | Peak memory |
|---|---:|---:|---:|---:|---:|---:|
| RMS | built in | 23 ms | 40 ms | 21 ms | 116x | 21 MB |
| mesm-tts Heart | 2.6 MB | 232 ms | 310 ms | 9 ms | 274x | 253 MB |
| mesm-tts Miles | 5.3 MB | 256 ms | 150 ms | 23 ms | 113x | 313 MB |
| mesm-tts Hadley | 5.3 MB | 260 ms | 140 ms | 23 ms | 114x | 324 MB |
| Paradee Puck | 8.5 MB | 262 ms | 240 ms | 40 ms | 55x | 349 MB |
| Paradee Heart | 8.5 MB | 266 ms | 310 ms | 45 ms | 55x | 349 MB |
| Kitten Pico, Eleanor | 8.5 MB | 381 ms | 320 ms | 86 ms | 24x | 131 MB |
| Kitten Nano, Eleanor | 17.9 MB | 492 ms | 340 ms | 186 ms | 13x | 304 MB |
| Kokoro Heart | 92.9 MB | 728 ms | 310 ms | 406 ms | 6x | 489 MB |
| Kitten Mini int4, Eleanor | 48.0 MB | 1396 ms | 330 ms | 1052 ms | 2x | 407 MB |

- **The silence at the start of each clip is often longer than the computing.** TRV now trims it. Eleanor also opens every clip with a click under 10 ms long, which TRV removes.
- **Kitten Mini int4 is too slow for conversation here.** The larger int8 file might be faster; it was not tried.
- **The small new voices use two to three times Pico's memory.** ONNX Runtime's settings were not tuned.
- Kokoro ran far faster than in the earlier study, which used a shared Linux host.

Reproduce with `fetch.sh`, `prepare.py`, `build.sh` and `page.py` in `tools/spikes/onnx/`, then `tools/bench/talk.py`. `talk.py` now defaults to five launches, to finish sooner.
