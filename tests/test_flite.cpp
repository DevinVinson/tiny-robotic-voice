#include "trv/speech_engine.h"

#include <chrono>
#include <iostream>
#include <stdexcept>

int main() {
    auto engine = trv::make_flite_engine();
    const std::string text = "Tiny Robotic Voice tests configurable speech. Ready to continue?";
    const trv::VoiceSettings defaults;
    trv::PcmAudio first;
    for (const auto* model : {"slt", "rms", "kal16", "kal"}) {
        auto settings = defaults;
        settings.model = model;
        if (!trv::has_voice_model(model)) {
            try {
                engine->synthesize(text, settings);
                std::cerr << "unlinked voice unexpectedly available: " << model << '\n';
                return 1;
            } catch (const std::runtime_error&) {
                continue;
            }
        }

        const auto started = std::chrono::steady_clock::now();
        auto base = engine->synthesize(text, settings);
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - started)
                                    .count();

        auto fast = settings;
        fast.speed = 1.5;
        const auto quicker = engine->synthesize(text, fast);
        auto high = settings;
        high.pitch_semitones = 5.0;
        const auto pitched = engine->synthesize(text, high);
        auto flat = settings;
        flat.expression = 0.0;
        const auto monotone = engine->synthesize(text, flat);

        if (engine->sample_rate() <= 0 || base.samples.empty() || quicker.samples.empty() ||
            pitched.samples.empty() || monotone.samples.empty() || base.channels != 1 ||
            base.sample_rate != engine->sample_rate() ||
            quicker.frame_count() >= base.frame_count() ||
            pitched.samples == base.samples || monotone.samples == base.samples ||
            base.samples == first.samples) {
            std::cerr << "real Flite synthesis test failed: " << model << '\n';
            return 1;
        }
        std::cout << model << ": " << base.frame_count() << " frames at "
                  << base.sample_rate << " Hz in " << elapsed_ms << " ms\n";
        if (first.samples.empty()) first = std::move(base);
    }
    if (engine->synthesize(text, defaults).samples.empty()) {
        std::cerr << "return to default voice failed\n";
        return 1;
    }
    std::cout << "Flite tests passed\n";
    return 0;
}
