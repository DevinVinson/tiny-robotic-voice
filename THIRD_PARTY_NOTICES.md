# Third-party notices

The source revisions below are vendored and built locally. Their upstream license
files are retained alongside their sources.

## Flite

- Revision: `6c9f20dc915b17f5619340069889db0aa007fcdc`
- Source: <https://github.com/festvox/flite>
- Use: speech core, US English frontend, CMU lexicon, `cmu_us_slt` ClusterGen
  voice, `cmu_us_rms` ClusterGen voice, and `cmu_us_kal16` diphone voice.
  The experimental single-voice Kal build uses `cmu_us_kal` instead.
- License text: [`third_party/flite/COPYING`](third_party/flite/COPYING)
- Local configuration: built with `--with-audio=none --with-langvox=ben`.
- Local modifications (marked with `TRV modification` in source):
  - `third_party/flite/config/ben.lv`: enabled `cmu_us_slt`, `cmu_us_rms`, and
    `cmu_us_kal16`.
  - `third_party/flite/src/cg/cst_cg.c`: applied F0 mean/stddev scaling and
    voicing masking after `cst_spamf0` (so `f0_shift` and `int_f0_target_stddev`
    work on `spamf0` voices such as `cmu_us_rms`), and added an optional
    `cg_post_f0_hook_func` utterance hook prior to MLSA resynthesis.

Flite's notice requires the software to be identified as not being part of the
Festival Speech Synthesis System and not being a derivative of Festival. Tiny
Robotic Voice is an independent utility that uses Flite as a library.

## miniaudio

- Revision: `9634bedb5b5a2ca38c1ee7108a9358a4e233f14d`
- Source: <https://github.com/mackron/miniaudio>
- Use: Core Audio playback abstraction
- License text: [`third_party/miniaudio/LICENSE`](third_party/miniaudio/LICENSE)

Tiny Robotic Voice uses miniaudio under its MIT No Attribution option.

## ONNX Runtime

- Version: 1.32.0
- Source: <https://github.com/microsoft/onnxruntime>
- Use: C API headers only, unmodified. `trv voices install` downloads the library itself
  from the project's release, with its license and notices.
- License text: [`third_party/onnxruntime/LICENSE`](third_party/onnxruntime/LICENSE)

## Downloadable voices

These are not part of this repository or its builds. `trv voices install` fetches them
from their authors.

- Eleanor: [Kitten TTS 2 Pico](https://huggingface.co/KittenML/kitten-tts-2-pico), Apache-2.0
- Heart: [mesm-tts](https://huggingface.co/mesmertech/mesm-tts), Apache-2.0
- Paradee Heart: [Paradee 8M v1.3](https://huggingface.co/sahilmahendrakar/Paradee-8M-v1.3), Apache-2.0

## yyjson

- Revision: `db37a64d63d38a8ddea35aa811b1163831028490`
- Source: <https://github.com/ibireme/yyjson>
- Use: strict JSON parsing and protocol-event serialization
- License text: [`third_party/yyjson/LICENSE`](third_party/yyjson/LICENSE)
