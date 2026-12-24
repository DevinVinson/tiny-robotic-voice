#include "trv/speech_engine.h"

#include "onnx_voice.h"
#include "phonemizer.h"
#include "trv/audio_processing.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <future>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>

namespace trv {
namespace {

// The voices were trained on sentences. Longer input, such as a long number, is split at a space.
constexpr std::size_t kMaximumSymbols = 400;

std::vector<std::string> split_phonemes(const std::string& phonemes) {
    std::vector<std::string> parts;
    std::size_t begin = 0, space = 0, symbols = 0;
    for (std::size_t i = 0; i < phonemes.size(); ++i) {
        if ((static_cast<unsigned char>(phonemes[i]) & 0xC0) == 0x80) continue;
        if (++symbols > kMaximumSymbols) {
            const std::size_t cut = space > begin ? space : i;
            parts.push_back(phonemes.substr(begin, cut - begin));
            begin = phonemes[cut] == ' ' ? cut + 1 : cut;
            i = begin;
            symbols = 1;
        }
        if (phonemes[i] == ' ') space = i;
    }
    if (begin < phonemes.size()) parts.push_back(phonemes.substr(begin));
    return parts;
}

class VoiceEngine final : public SpeechEngine {
public:
    VoiceEngine() : flite_(make_flite_engine()), sample_rate_(flite_->sample_rate()) {
        for (const auto& voice : neural_voices()) {
            if (voice_installed(voice)) sample_rate_ = kNeuralSampleRate;
        }
    }

    int sample_rate() const override { return sample_rate_; }

    std::string ready_model(const std::string& model) override {
        const NeuralVoice* voice = find_neural_voice(model);
        if (!voice) return model;
        const std::string stand_in = has_voice_model("rms") ? "rms" : kVoiceModels[0];
        const auto loading = load(*voice);
        if (loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return stand_in;
        try {
            loading.get();
            return model;
        } catch (const std::exception& error) {
            std::cerr << "trv: " << voice->id << " is unavailable, using " << stand_in << ". "
                      << error.what() << '\n';
            forget(*voice);
            return stand_in;
        }
    }

    // Waits for a neural voice that is still loading.
    PcmAudio synthesize(const std::string& text, const VoiceSettings& settings) override {
        const NeuralVoice* voice = find_neural_voice(settings.model);
        if (!voice) {
            PcmAudio audio = flite_->synthesize(text, settings);
            if (audio.sample_rate == sample_rate_) return audio;
            const std::vector<float> input(audio.samples.begin(), audio.samples.end());
            return to_pcm(resample(input, audio.sample_rate, sample_rate_), 1.0f);
        }

        const auto loaded = load(*voice).get();
        if (!phonemizer_) phonemizer_.emplace();
        // Raise pitch by playing the voice faster, and slow the voice to keep its timing.
        const double ratio = std::pow(2.0, settings.pitch_semitones / 12.0);
        const int source_rate = static_cast<int>(std::lround(kNeuralSampleRate * ratio / 10)) * 10;
        PcmAudio combined;
        combined.sample_rate = sample_rate_;
        for (const auto& sentence : phonemizer_->sentences(text)) {
            const auto parts = split_phonemes(sentence.phonemes);
            for (std::size_t i = 0; i < parts.size(); ++i) {
                const auto speech =
                    loaded->speak(parts[i], static_cast<float>(settings.speed / ratio));
                auto pcm = to_pcm(resample(speech, source_rate, sample_rate_), 32767.0f);
                shape_speech_audio(pcm, settings, i + 1 == parts.size() ? sentence.boundary
                                                                        : BoundaryTone::Neutral);
                combined.samples.insert(combined.samples.end(), pcm.samples.begin(),
                                        pcm.samples.end());
            }
        }
        // Text such as "$" can hold nothing to say. A moment of silence keeps the turn alive.
        if (combined.samples.empty()) {
            combined.samples.assign(static_cast<std::size_t>(sample_rate_ / 25), 0);
        }
        return combined;
    }

private:
    using Loading = std::shared_future<std::shared_ptr<OnnxVoice>>;

    Loading load(const NeuralVoice& voice) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto& loading = voices_[voice.id];
        if (!loading.valid()) {
            loading = std::async(std::launch::async, [&voice] {
                          return std::shared_ptr<OnnxVoice>(load_onnx_voice(voice));
                      }).share();
        }
        return loading;
    }

    // Lets a repaired installation be tried again.
    void forget(const NeuralVoice& voice) {
        std::lock_guard<std::mutex> lock(mutex_);
        voices_.erase(voice.id);
    }

    PcmAudio to_pcm(const std::vector<float>& input, float scale) const {
        PcmAudio audio;
        audio.sample_rate = sample_rate_;
        audio.samples.reserve(input.size());
        for (float x : input) {
            audio.samples.push_back(static_cast<int16_t>(
                std::lround(std::clamp(x * scale, -32768.0f, 32767.0f))));
        }
        return audio;
    }

    std::unique_ptr<SpeechEngine> flite_;
    int sample_rate_;
    std::optional<Phonemizer> phonemizer_;
    std::mutex mutex_;
    std::map<std::string, Loading> voices_;
};

}  // namespace

std::unique_ptr<SpeechEngine> make_speech_engine() { return std::make_unique<VoiceEngine>(); }

}  // namespace trv
