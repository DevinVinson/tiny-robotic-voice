#pragma once

#include "trv/voice_catalog.h"

#include <memory>
#include <string>
#include <vector>

namespace trv {

inline constexpr int kNeuralSampleRate = 24000;

// One loaded neural voice. ONNX Runtime is opened at run time, so TRV neither links nor needs it
// until a neural voice is used.
class OnnxVoice {
public:
    virtual ~OnnxVoice() = default;
    virtual std::vector<float> speak(const std::string& phonemes, float speed) = 0;
};

// Throws std::runtime_error when the files are missing or unusable.
std::unique_ptr<OnnxVoice> load_onnx_voice(const NeuralVoice& voice);

}  // namespace trv
