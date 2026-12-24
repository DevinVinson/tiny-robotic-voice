#!/bin/sh
# Downloads the shortlist's voices (about 190 MB) and checks each against Hugging Face's published SHA-256.
set -eu
cd "$(dirname "$0")/../../.."
dl=build/onnx-spike/dl
get() { # repo revision remote local
  mkdir -p "$dl/$(dirname "$4")"
  url="https://huggingface.co/$1"
  [ -s "$dl/$4" ] || { curl -fsSL --retry 3 -o "$dl/$4.part" "$url/resolve/$2/$3" && mv "$dl/$4.part" "$dl/$4"; }
  want=$(curl -fsSL "$url/raw/$2/$3" | sed -n 's/^oid sha256://p' | head -1)
  have=$(shasum -a 256 "$dl/$4" | cut -d' ' -f1)
  if [ -z "$want" ]; then echo "$have  $4 (small file, no published checksum)"
  elif [ "$want" = "$have" ]; then echo "$have  $4 verified"
  else echo "MISMATCH $4"; return 1; fi
}
mesm=mesmertech/mesm-tts; mesm_rev=40a3b2aa25ac9f1eea64b7ecb1da39891590820e
paradee=sahilmahendrakar/Paradee-8M-v1.3; paradee_rev=b569f5efb789af5ba643a44af348427242ceb784
nano=KittenML/kitten-tts-2-nano; nano_rev=0843ae614780b04e4260c91b601e374c4b81250d
mini=KittenML/kitten-tts-2-mini; mini_rev=8e89ae2a718ee4bb893c67d67657e520e6112faf
kokoro=onnx-community/Kokoro-82M-v1.0-ONNX; kokoro_rev=1939ad2a8e416c0acfeecc08a694d14ef25f2231
pids=""
bg() { get "$@" & pids="$pids $!"; }
bg $mesm $mesm_rev onnx/heart/v2f_lite.onnx mesm/heart.onnx
bg $mesm $mesm_rev onnx/voices/hadley.onnx mesm/hadley.onnx
bg $mesm $mesm_rev onnx/voices/miles.onnx mesm/miles.onnx
bg $mesm $mesm_rev tokenizer.json mesm/tokenizer.json
bg $mesm $mesm_rev voices.json mesm/voices.json
bg $paradee $paradee_rev onnx/paradee_int8.onnx paradee/model.onnx
bg $paradee $paradee_rev config.json paradee/config.json
bg $nano $nano_rev kitten_tts_2_nano_en.onnx nano/model.onnx
bg $nano $nano_rev voices_en.npz nano/voices_en.npz
bg $nano $nano_rev vocab.json nano/vocab.json
bg $mini $mini_rev kitten_tts_2_mini_int4.onnx mini/model.onnx
bg $mini $mini_rev voices_en.npz mini/voices_en.npz
bg $mini $mini_rev vocab.json mini/vocab.json
bg $kokoro $kokoro_rev onnx/model_quantized.onnx kokoro/model.onnx
bg $kokoro $kokoro_rev voices/af_heart.bin kokoro/af_heart.bin
bg $kokoro $kokoro_rev tokenizer.json kokoro/tokenizer.json
bad=0; for p in $pids; do wait "$p" || bad=1; done
exit $bad
