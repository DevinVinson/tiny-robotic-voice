#pragma once

#include "trv/audio.h"
#include "trv/voice_settings.h"

#include <memory>
#include <string>

namespace trv {

class SpeechEngine {
public:
    virtual ~SpeechEngine() = default;
    [[nodiscard]] virtual int sample_rate() const = 0;
    virtual PcmAudio synthesize(const std::string& text,
                                const VoiceSettings& settings) = 0;
    // Returns the model a new session should use now, without waiting. An engine whose voice is
    // still loading starts that load and names a voice that can already speak.
    [[nodiscard]] virtual std::string ready_model(const std::string& model) { return model; }
};

std::unique_ptr<SpeechEngine> make_flite_engine(bool shape_audio = true);
// Flite's voices plus any installed neural voice.
std::unique_ptr<SpeechEngine> make_speech_engine();

}  // namespace trv
