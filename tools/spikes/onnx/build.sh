#!/bin/sh
# Builds build/onnx-spike/spike. Needs `make` to have built Flite, and ONNX Runtime unpacked in dl/ort.
set -eu
cd "$(dirname "$0")/../../.."
out=build/onnx-spike
flite=$(ls -d third_party/flite/build/*/lib | head -1)
c++ -std=c++17 -O2 -Wall -Wextra -Iinclude -isystem third_party/flite/include -isystem "$out/dl/ort/include" \
  tools/spikes/onnx/main.cpp tools/spikes/onnx/phonemes.cpp src/text_normalizer.cpp \
  -L"$flite" -lflite_usenglish -lflite_cmulex -lflite \
  "$out/dl/ort/lib/libonnxruntime.1.32.0.dylib" -Wl,-rpath,"@executable_path/dl/ort/lib" \
  -Wl,-dead_strip -o "$out/spike"
