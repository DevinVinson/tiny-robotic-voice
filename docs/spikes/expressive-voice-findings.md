# Findings: a tiny voice that can act

Desk research, 2026-12-24. Nothing was downloaded, built or listened to.

Labels: **[M]** measured by us, **[U]** reported upstream, **[C]** calculated here, **[E]** estimate or inference.

## Recommendation

**Fund one experiment: put our RMS direction layer on [tiny-voca](https://github.com/n4ze3m/tiny-voca), a 4.5M-parameter English model released in November 2026.** It is Apache-2.0, already runs in C++, and could come to about 10 MB installed. Like RMS, it makes sound from a pulse train, noise and a filter. Unlike RMS, a small neural network chooses the filter. It computes every phoneme's length and every frame's pitch, voicing and energy as plain numbers before making sound, so our word-level direction can replace them without retraining.

**Confidence:** high that it fits and can be steered; medium that the owner will prefer it to directed RMS; low that direction alone gives full emotional range, because the released voices were trained on [neutral readings only](https://huggingface.co/datasets/n4ze3m/tiny-voca). If moods still sound flat, the next step is training a mood version (shortlist 2).

**What would change this:** the owner dislikes the stock samples, or moderate pitch and timing changes break the voice. Then stay with directed RMS.

## Comparison

Targets: 10 MB or less (30 stretch), 64 MB memory, 10x real time on one core, first sound within 150 ms.

| Option | Mood controls in the released version | Installed size | Memory | Speed, one core | Licence | Main miss |
|---|---|---|---|---|---|---|
| **Directed RMS** (no change) | Word and 5 ms frame: pitch, timing, loudness, brightness, breath, tract size. Owner could identify the moods **[M]** | 6.7 MB **[M]** | Under 25 MB **[M]** | About 120x **[C]** from 0.5 CPU s/min **[M]** | Flite, permissive | Judged "good, not great" |
| **tiny-voca + our direction** | Stock: speed, pitch shift, pitch range per sentence. Word and frame control needs a small code change | About 9–10 MB with an 8-bit engine **[E]**; about 25 MB with today's C++ port **[E]** | [54 MB peak](https://github.com/0xShug0/audio.cpp/blob/main/docs/models/tiny_voca.md) **[U]** | About 23x **[C]** from real-time factor 0.043 **[U]**, server CPU | Apache-2.0 code and weights; CMUdict (BSD-style) | 10 MB needs an 8-bit C++ engine; long phrases miss 150 ms |
| **Mood-trained tiny-voca** | None in English yet. German, Hindi and Hebrew versions have sentence-level styles | Same, plus a few KB **[E]** | Same **[E]** | Same **[E]** | Ours to set; teacher is Apache-2.0 | Must be trained; style strength is a known risk |
| [fiato](https://huggingface.co/cfahlgren1/fiato) (tiny-voca fork) | `<sigh>`, `<exhale>`, `<gasp>`; no moods | 18 MB weights **[U]** | Not reported | 150x on four M3 Max threads **[U]** | Apache-2.0 | Sounds are fainter than its teacher's **[U]** |
| [nano-edge-tts](https://huggingface.co/drmhse/nano-edge-tts-standalone) (3.3M) | 28 voices; predicts pitch, energy and duration internally | About 30 MB, US English, one voice **[C]** | 600 MB in Python **[U]** | About 220x **[C]** from 0.0045 **[U]** | Apache-2.0, but word list was computed with GPL eSpeak NG | No C++ port; larger front end |
| [Kitten Pico](https://huggingface.co/KittenML/kitten-tts-2-pico) | Voice choice and speed only | 8 MB graph plus voices, ONNX Runtime and front end **[U]** | 125 MiB in Python **[M, earlier study]** | About 9x **[C]** from 0.107 **[M, earlier study]** | Apache-2.0 | No mood control; just misses speed |

Earlier-study figures are model-only, from one Linux host. Speeds come from different machines, so treat them as rough. On these figures tiny-voca uses about five times the CPU of RMS **[C]**.

## Why tiny-voca fits

- **Control point.** The [model code](https://github.com/n4ze3m/tiny-voca/blob/main/src/tiny_voca/model.py) predicts pitch, voicing and energy, then feeds those values to the layers that shape the sound. The [C++ port](https://github.com/0xShug0/audio.cpp/blob/main/src/community_models/tiny_voca/runtime.cpp) holds the same values in ordinary arrays (about lines 550–630). That is where `cghook()` and `contour()` from `build/mood-demo/direct.cpp` would attach. No released version exposes this, and large changes are untested.
- **Voice quality.** Breathiness, brightness and tract size are not inputs. They could be approximated in the noise level and filter, as the demo does for RMS **[E]**.
- **Size.** One [7.99 MB file](https://github.com/n4ze3m/tiny-voca/blob/main/js/README.md) holds 8-bit weights, dictionary and rules **[U]**. Only the author's JavaScript engine is documented reading that file. The audio.cpp port supports only the 23.6 MB full-precision file. Code should add 1–2 MB **[E]**.
- **First sound.** A 3-second phrase needs about 130 ms on one core, an 8-second one about 340 ms **[C]**. Audio arrives a whole phrase at a time, so split at pauses.
- **What stays in TRV.** Playback, chunking, protocol and mood direction stay. Flite's text handling would not feed this voice, because the model was trained on its own phonemizer, [dizione](https://github.com/n4ze3m/dizione), which has a standalone C++ port. Keeping RMS as a fallback gives roughly 16 MB in total **[E]**.
- **Maintenance.** Last pushed 2026-12-20, with many community ports. It is about six weeks old and has one main author, so we would vendor a fixed copy.
- **Data licence.** The dataset is CC BY 4.0, but some rows carry text marked "provider-terms". Check this before redistributing the data; we do not need to ship it.

## Evidence on trained moods

This is mixed, and it matters for shortlist 2.

- **It can be built in.** [German](https://github.com/marselnenaj/tiny-voca-de) v0.2 ships 10 styles plus neutral. [Hindi](https://huggingface.co/RL10x/tiny-voca-hindi) ships eight styles in an 11.1 MB file with a C++ engine. [Hebrew](https://huggingface.co/useless-ai/pitput) has eight styles and eight sound tags (research use only).
- **It can also come out weak.** A [user's measurements](https://github.com/marselnenaj/tiny-voca-de/issues/3) of the German model found most styles close to neutral, and some differences within random variation. Doubling or tripling the style strength helped excited, annoyed and sad, but barely moved about half the styles. This is one user's report, and the maintainer had not replied.
- **Likely lesson [E].** Use few, strongly acted moods, a larger share of emotional clips than the German model's 23%, and keep our word-level direction on top.

## Shortlist

### 1. Direct the existing tiny-voca voice (recommended)

**Listen:** [browser demo](https://tiny-voca.n4ze3m.com) · [male sample](https://huggingface.co/n4ze3m/tiny-voca/resolve/main/samples/M2-3.wav) · [female sample](https://huggingface.co/n4ze3m/tiny-voca/resolve/main/samples/F2-3.wav)

**Experiment:** outside TRV, patch the C++ port to accept word-level pitch, length and energy. Render the ten mood-demo clips with M2 and F2, then compare blind with directed RMS at matched loudness.

**Needs:** audio.cpp source (about 170 MB repository) and [one 23.6 MB model file](https://huggingface.co/n4ze3m/tiny-voca/tree/main/gguf). No training.

**Stop if:**
- the owner dislikes both stock voices (check this first; it costs nothing);
- pitch moves of 4–6 semitones or 1.4x stretches cause obvious breakage;
- the owner identifies fewer moods than with RMS, or prefers it on fewer than 7 of 10 clips.

### 2. Train a mood version of tiny-voca

**Listen:** Hindi [happy](https://huggingface.co/RL10x/tiny-voca-hindi/resolve/main/samples/style_happy.wav), [sad](https://huggingface.co/RL10x/tiny-voca-hindi/resolve/main/samples/style_sad.wav), [angry](https://huggingface.co/RL10x/tiny-voca-hindi/resolve/main/samples/style_anger.wav) · [German emotion video](https://github.com/marselnenaj/tiny-voca-de/releases/download/v0.2.0/tiny-voca-de-v01-vs-v02.mp4) · English [sigh](https://huggingface.co/cfahlgren1/fiato/resolve/main/samples/F1-sigh.wav) and [gasp](https://huggingface.co/cfahlgren1/fiato/resolve/main/samples/F1-gasp.wav)

**Experiment, in two gates:**
1. Generate 50 clips (five moods, ten lines) from a teacher model. [Qwen3-TTS CustomVoice](https://huggingface.co/Qwen/Qwen3-TTS-12Hz-1.7B-CustomVoice) is Apache-2.0, has two fixed English male voices and accepts mood instructions. **Stop if** the owner cannot identify the moods in the teacher's own clips.
2. Generate the full set and fine-tune with style inputs. **Stop if** moods differ from neutral by no more than different random seeds do, or the owner identifies no more than with option 1.

**Cost:** the original project spent [$9.56](https://github.com/n4ze3m/tiny-voca#cost) on GPU time and fiato [$18.27](https://huggingface.co/cfahlgren1/fiato#cost), failed runs included **[U]**. Allow $20–60 for ours **[E]**. Needs a rented GPU, the 4.5 GB teacher and, optionally, the 2 GB original dataset.

**Recording:** none is required. If the teacher cannot act, the owner's own recordings are the cleanest alternative. The amount needed is unknown; the German fine-tune used 7.9 hours of synthetic clips.

### 3. Stay with RMS and improve its sound source

Reading `cst_mlsa.c` shows a crude source: single-sample pulses placed on whole samples at 16 kHz. A smoother, fractionally placed pulse with a more natural shape would add almost no size.

**Listen:** the current baseline is `build/mood-demo.html`. No official sample exists for this change.

**Experiment:** change only the pulse and re-render the ten demo clips. No downloads.

**Stop if** the owner cannot pick the new version in 8 of 10 blind pairs. The inaudible kal16 smoothing is a warning that measured gains may not be heard. This would improve texture, not acting.

## Ruled out

| Option | Reason |
|---|---|
| Larger Flite voices | The [full RMS voice is 26 MB](http://www.festvox.org/flite/packed/flite-2.0/voices/), and the listing shows no expressive voice |
| Expressive ClusterGen retraining | Needs the same data as option 2 for an older acoustic model |
| HTS / hts_engine | Has [voice interpolation](https://dyn.manpages.debian.org/trixie/htsengine/hts_engine.1), but the latest release is from 2015 and I found no redistributable emotional English voice |
| WORLD-style vocoder | Replaces the vocoder but not RMS's averaged acoustic model |
| FARGAN on RMS | [Small and fast](https://arxiv.org/html/2405.21069v2) (820k weights, under 1 MB), but needs matching features and training, and adds no mood control. [Samples](https://ahmed-fau.github.io/fargan_demo) |
| [PiVo](https://huggingface.co/empero-ai/PiVo-1.4M) (1.4M, FARGAN-based) | 16 kHz, speed control only; its card reports metallic texture on some sentences |
| eSpeak NG | GPL-3.0; no evidence it would beat RMS |
| DECtalk | The public source carries a [proprietary licence](https://github.com/dectalk/dectalk/blob/develop/LICENCE) |
| Custom Klatt or articulatory voice | Full control, but every sound transition needs hand-tuning; no current open expressive English system found |
| [Inflect Nano v2](https://huggingface.co/owensong/Inflect-Nano-v2) | Speed and random variation only; no documented pitch or mood control |
| [TinyTTS](https://github.com/tronghieuit/tiny-tts) | 3.4 MB, but only speed control; training data not stated |
| [SobbieTTS](https://huggingface.co/PatnaikAshish/SobbieTTS) | An "expressive" tiny-voca fine-tune with no mood input; training dataset not named |
| [Supertonic 3](https://huggingface.co/Supertone/supertonic-3) | Has laugh, breath and sigh tags, but OpenRAIL-M licence; size not rechecked |

## Expressive English datasets

| Dataset | Licence | Use for a shipped voice |
|---|---|---|
| [EMNS](https://www.openslr.org/136/) | Apache 2.0 | Usable; one British speaker, small (40 MB cleaned) |
| [CREMA-D](https://github.com/CheyneyComputerScience/CREMA-D) | Open Database License | Share-alike terms need review |
| [Expresso](https://huggingface.co/datasets/ylacombe/expresso) | CC BY-NC 4.0 | No, non-commercial |
| [EmoV-DB](https://github.com/numediart/EmoV-DB/blob/master/LICENSE.md) | Non-commercial | No |
| [RAVDESS](https://zenodo.org/records/1188976) | CC BY-NC-SA 4.0 | No, unless a commercial licence is bought |

This is why synthetic teacher speech looks more practical than public recordings.

## Only a test can settle

**Listening**
- Is the stock tiny-voca voice more pleasant than RMS to the owner? Its published scores are automatic; its author ran no formal listening test.
- How far can pitch, length and energy move before the voice breaks?
- Does direction alone carry gloomy and suspicious, which relied on breath and tract changes in RMS?
- Can Qwen3-TTS act the five moods clearly in one steady voice?

**Local measurement**
- Speed, memory and first sound on the development Mac, warm and cold. The one-core figure is from a Linux server.
- Real installed size with an 8-bit C++ engine, and whether 8-bit weights change the sound.
- Pronunciation of TRV's technical text. dizione's author says [about one unknown word in three](https://github.com/n4ze3m/dizione) contains an error.

## Review notes, 2026-12-24

The main claims were rechecked against the tiny-voca model card, model code, C++ port and port documentation.

- **Confirmed:** 4.5M parameters, Apache-2.0, pulse-plus-noise source, steerable per-sound length and per-frame pitch, voicing and energy, 54 MB peak, 0.043 real-time factor on one core, full-precision weights only in audio.cpp.
- **Missed in the first pass:** [llama.cpp](https://github.com/ggml-org/llama.cpp/blob/master/docs/multimodal/tts.md#tiny-voca) also runs tiny-voca. Its published files are full precision too, about 26 MB in total.
- **8-bit path:** the model repository holds 8-bit (10.9 MB) and 4-bit (8.7 MB) files, but no engine documented as reading them was found. The [Hindi fork](https://huggingface.co/RL10x/tiny-voca-hindi) runs 8-bit weights in C++, so a compact English build looks feasible. It is unproven.
- **Pronunciation:** llama.cpp documents that the ported text rules cover versions, units, file names and codes, which TRV misreads today. Not tested on TRV's prompts.

## Correction: Kitten Pico can probably be directed

The comparison table says Kitten Pico has no mood control. That is true of its public interface, not of the model.

- **Control point.** Pico's published [PyTorch runtime](https://github.com/KittenML/KittenTTS/blob/main/kittenml/kittentts2_tiny/torch_model.py) computes durations, pitch (`F0`) and energy (`N`) as separate values, then passes them to the decoder. Word-level direction could change them there. The shipped ONNX graph hides them, so it would need re-exporting. Untested.
- **Files.** [Weights, voices and pronunciation files](https://huggingface.co/KittenML/kitten-tts-2-pico) are Apache-2.0: 29 MB PyTorch, 8.0 MB int8, 4.0 MB int4, about 0.5 MB per voice, 6.4 MB pronunciation data. ONNX Runtime and a C++ text front end are extra.
- **Origin.** The project does not state what recordings or data Pico or the Eleanor voice came from. No training code was found in the repository.
- **Do not distil the larger model.** Kitten-TTS 2 (1.7B) also has an Eleanor voice and emotion tags, but its [licence](https://huggingface.co/KittenML/kitten-tts-2/blob/main/LICENSE.md) bars using its output to train other models. It cannot be the teacher for a tiny-voca voice.
- **Owner feedback, 2026-12-24.** Pico with Eleanor "sounds very good" in the four short listening-room clips.

**Tested the same day.** A scratch prototype in `build/pico-demo/` (git-ignored) changes Pico's duration, pitch and energy values per word, using the PyTorch weights and hand-entered phonemes. It reproduced the study's clip lengths exactly. Across ten directed performances the output pitch followed the requested pitch with a median error of 0.19 semitones, and 94% of 2,102 checked frames were within one semitone. Listening results are pending in `build/pico-mood-demo.html`. Speed, installed size and ordinary text input were not tested.

## Cadence planner idea, 2026-12-24

The owner found directed Eleanor better on some lines and undirected better on others, and suggested leaving her melody alone and planning pauses from the mood of the next one or two sentences.

A scratch planner (`build/pico-demo/cadence.py`, git-ignored) does this with short word lists and rules: a long pause after an apology before bad news, a shorter one within a run of the same mood, and "But ..." joined to the sentence before it. On "I'm sorry. I deleted the wrong file. But I think I can get it back." the measured silences moved from 250 and 320 ms to 890 and 210 ms. Listening results are pending in `build/cadence-demo.html`.

**Licences for shipping Pico:** weights, voices and bundled pronunciation files are declared Apache-2.0 on the model card; the inference code and misaki are Apache-2.0; ONNX Runtime is MIT. Keep the licence texts and any notices. CMUdict has its own notice, which must be kept too.
