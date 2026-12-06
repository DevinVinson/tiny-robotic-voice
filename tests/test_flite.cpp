#include "trv/speech_engine.h"

#include <chrono>
#include <iostream>

int main() {
    auto engine = trv::make_flite_engine();

    const trv::VoiceSettings slt_defaults;  // default model is slt
    auto slt_fast = slt_defaults;
    slt_fast.speed = 1.5;
    auto slt_high = slt_defaults;
    slt_high.pitch_semitones = 5.0;
    auto slt_flat = slt_defaults;
    slt_flat.expression = 0.0;

    auto rms = slt_defaults;
    rms.model = "rms";
    auto rms_fast = rms;
    rms_fast.speed = 1.5;
    auto rms_high = rms;
    rms_high.pitch_semitones = 6.0;

    auto kal = slt_defaults;
    kal.model = "kal16";
    auto kal_fast = kal;
    kal_fast.speed = 1.5;
    auto kal_high = kal;
    kal_high.pitch_semitones = 6.0;

    const std::string text = "Tiny Robotic Voice tests configurable speech. Ready to continue?";
    const auto started = std::chrono::steady_clock::now();
    const auto slt_base = engine->synthesize(text, slt_defaults);
    const auto slt_elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - started)
                                    .count();
    const auto slt_quicker = engine->synthesize(text, slt_fast);
    const auto slt_pitched = engine->synthesize(text, slt_high);
    const auto slt_monotone = engine->synthesize(text, slt_flat);

    const auto rms_base = engine->synthesize(text, rms);
    const auto rms_quicker = engine->synthesize(text, rms_fast);
    const auto rms_pitched = engine->synthesize(text, rms_high);

    const auto kal_base = engine->synthesize(text, kal);
    const auto kal_quicker = engine->synthesize(text, kal_fast);
    const auto kal_pitched = engine->synthesize(text, kal_high);

    const auto slt_after = engine->synthesize(text, slt_defaults);

    if (engine->sample_rate() <= 0 ||
        slt_base.samples.empty() || slt_quicker.samples.empty() ||
        slt_pitched.samples.empty() || slt_monotone.samples.empty() ||
        rms_base.samples.empty() || rms_quicker.samples.empty() ||
        rms_pitched.samples.empty() || kal_base.samples.empty() ||
        kal_quicker.samples.empty() || kal_pitched.samples.empty() ||
        slt_after.samples.empty() ||
        slt_base.channels != 1 || rms_base.channels != 1 || kal_base.channels != 1 ||
        slt_base.sample_rate != engine->sample_rate() ||
        rms_base.sample_rate != engine->sample_rate() ||
        kal_base.sample_rate != engine->sample_rate() ||
        slt_quicker.frame_count() >= slt_base.frame_count() ||
        rms_quicker.frame_count() >= rms_base.frame_count() ||
        kal_quicker.frame_count() >= kal_base.frame_count() ||
        slt_pitched.samples == slt_base.samples ||
        slt_monotone.samples == slt_base.samples ||
        rms_pitched.samples == rms_base.samples ||
        kal_pitched.samples == kal_base.samples ||
        rms_base.samples == slt_base.samples ||
        kal_base.samples == slt_base.samples) {
        std::cerr << "real Flite synthesis test failed\n";
        return 1;
    }

    std::cout << "Flite tests passed (" << slt_base.sample_rate << " Hz, slt "
              << slt_base.frame_count() << " frames in " << slt_elapsed_ms
              << " ms, rms " << rms_base.frame_count() << " frames, kal16 "
              << kal_base.frame_count() << " frames)\n";
    return 0;
}
