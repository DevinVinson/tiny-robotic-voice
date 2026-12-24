#include "trv/audio_processing.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace trv {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Biquad {
    double b0 = 1.0;
    double b1 = 0.0;
    double b2 = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;
    double z1 = 0.0;
    double z2 = 0.0;

    static Biquad high_pass(double sample_rate, double freq_hz, double q) {
        Biquad f;
        const double clamped_freq = std::clamp(freq_hz, 10.0, sample_rate * 0.45);
        const double w0 = 2.0 * kPi * clamped_freq / sample_rate;
        const double cos_w0 = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        f.b0 = ((1.0 + cos_w0) * 0.5) / a0;
        f.b1 = -(1.0 + cos_w0) / a0;
        f.b2 = ((1.0 + cos_w0) * 0.5) / a0;
        f.a1 = (-2.0 * cos_w0) / a0;
        f.a2 = (1.0 - alpha) / a0;
        return f;
    }

    static Biquad peaking(double sample_rate, double freq_hz, double q, double gain_db) {
        Biquad f;
        const double clamped_freq = std::clamp(freq_hz, 20.0, sample_rate * 0.45);
        const double A = std::pow(10.0, gain_db / 40.0);
        const double w0 = 2.0 * kPi * clamped_freq / sample_rate;
        const double cos_w0 = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha / A;
        f.b0 = (1.0 + alpha * A) / a0;
        f.b1 = (-2.0 * cos_w0) / a0;
        f.b2 = (1.0 - alpha * A) / a0;
        f.a1 = (-2.0 * cos_w0) / a0;
        f.a2 = (1.0 - alpha / A) / a0;
        return f;
    }

    static Biquad high_shelf(double sample_rate, double freq_hz, double slope, double gain_db) {
        Biquad f;
        const double clamped_freq = std::clamp(freq_hz, 20.0, sample_rate * 0.45);
        const double A = std::pow(10.0, gain_db / 40.0);
        const double w0 = 2.0 * kPi * clamped_freq / sample_rate;
        const double cos_w0 = std::cos(w0);
        const double sin_w0 = std::sin(w0);
        const double alpha =
            (sin_w0 * 0.5) * std::sqrt(std::max(0.01, (A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0));
        const double two_sqrt_a_alpha = 2.0 * std::sqrt(A) * alpha;
        const double a0 = (A + 1.0) - (A - 1.0) * cos_w0 + two_sqrt_a_alpha;
        f.b0 = (A * ((A + 1.0) + (A - 1.0) * cos_w0 + two_sqrt_a_alpha)) / a0;
        f.b1 = (-2.0 * A * ((A - 1.0) + (A + 1.0) * cos_w0)) / a0;
        f.b2 = (A * ((A + 1.0) + (A - 1.0) * cos_w0 - two_sqrt_a_alpha)) / a0;
        f.a1 = (2.0 * ((A - 1.0) - (A + 1.0) * cos_w0)) / a0;
        f.a2 = ((A + 1.0) - (A - 1.0) * cos_w0 - two_sqrt_a_alpha) / a0;
        return f;
    }

    double process(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

double soft_limit(double x) {
    constexpr double kKnee = 0.85;
    constexpr double kHeadroom = 1.0 - kKnee;
    const double abs_x = std::abs(x);
    if (abs_x <= kKnee) {
        return x;
    }
    const double shaped = kKnee + kHeadroom * std::tanh((abs_x - kKnee) / kHeadroom);
    return x >= 0.0 ? shaped : -shaped;
}

std::size_t trailing_pause_samples(int sample_rate, double speed, BoundaryTone boundary) {
    double base_ms = 140.0;
    switch (boundary) {
        case BoundaryTone::Neutral:
            base_ms = 40.0;
            break;
        case BoundaryTone::Continuation:
            base_ms = 100.0;
            break;
        case BoundaryTone::Declarative:
            base_ms = 170.0;
            break;
        case BoundaryTone::Question:
        case BoundaryTone::Exclamation:
            base_ms = 190.0;
            break;
    }
    const double safe_speed = std::clamp(speed, 0.6, 1.8);
    // Pause duration scales softly with speaking rate so fast speech doesn't stall.
    const double scaled_ms = base_ms / std::pow(safe_speed, 0.65);
    return static_cast<std::size_t>(std::llround((scaled_ms / 1000.0) * sample_rate));
}

}  // namespace

void shape_speech_audio(PcmAudio& audio, const VoiceSettings& settings, BoundaryTone boundary) {
    if (audio.samples.empty() || audio.sample_rate <= 0 || audio.channels != 1) {
        return;
    }

    const double sr = static_cast<double>(audio.sample_rate);
    std::vector<double> signal(audio.samples.size());
    // Build a 5-stage studio tone chain tuned per Flite voice model.
    Biquad hpf = Biquad::high_pass(sr, 78.0, 0.7071);
    Biquad warmth;
    Biquad presence;
    Biquad debuzz;
    Biquad air_rolloff;

    if (settings.model == "kal16" || settings.model == "kal") {
        // Diphone voice: add warm body and aggressively smooth the 3.5 kHz LPC buzz.
        warmth = Biquad::peaking(sr, 210.0, 0.85, 2.5);
        presence = Biquad::peaking(sr, 1900.0, 1.15, 1.1);
        debuzz = Biquad::peaking(sr, 3550.0, 1.25, -4.0);
        // The 8 kHz diphone build has no content above 4 kHz.
        if (sr > 10400.0) air_rolloff = Biquad::high_shelf(sr, 5200.0, 0.75, -4.5);
    } else if (settings.model == "rms") {
        // Male ClusterGen: clarify consonants around 2.1 kHz and tame MLSA buzz around 3.6 kHz.
        warmth = Biquad::peaking(sr, 165.0, 1.0, 1.2);
        presence = Biquad::peaking(sr, 2150.0, 1.1, 2.2);
        debuzz = Biquad::peaking(sr, 3650.0, 1.35, -2.8);
        air_rolloff = Biquad::high_shelf(sr, 5800.0, 0.75, -2.2);
    } else {
        // Female ClusterGen (slt): warm low-mid body, light presence, smooth sibilance/buzz.
        warmth = Biquad::peaking(sr, 225.0, 0.9, 2.0);
        presence = Biquad::peaking(sr, 2200.0, 1.15, 0.9);
        debuzz = Biquad::peaking(sr, 4150.0, 1.35, -2.2);
        air_rolloff = Biquad::high_shelf(sr, 5700.0, 0.75, -2.6);
    }

    // Locate active speech boundaries so excessive Flite silence padding can be replaced
    // with consistent, punctuation-aware breath pauses.
    constexpr double kSilenceThreshold = 0.0075;
    std::size_t first_active = signal.size();
    std::size_t last_active = 0;
    double active_energy = 0.0;
    std::size_t active_count = 0;

    for (std::size_t i = 0; i < signal.size(); ++i) {
        double x = static_cast<double>(audio.samples[i]) / 32768.0;
        x = hpf.process(x);
        x = warmth.process(x);
        x = presence.process(x);
        x = debuzz.process(x);
        signal[i] = air_rolloff.process(x);
        const double mag = std::abs(signal[i]);
        if (mag >= kSilenceThreshold) {
            if (first_active == signal.size()) {
                first_active = i;
            }
            last_active = i;
            active_energy += signal[i] * signal[i];
            ++active_count;
        }
    }

    if (active_count == 0) {
        return;
    }

    const std::size_t pre_margin = static_cast<std::size_t>(std::llround(0.022 * sr));
    const std::size_t post_margin = static_cast<std::size_t>(std::llround(0.032 * sr));
    const std::size_t trim_start = first_active > pre_margin ? first_active - pre_margin : 0;
    const std::size_t trim_end = std::min(signal.size(), last_active + 1 + post_margin);

    // Gentle RMS leveling so kal16, rms, and slt sit at a consistent conversational level.
    const double active_rms = std::sqrt(active_energy / static_cast<double>(active_count));
    constexpr double kTargetRms = 0.165;
    const double level_gain =
        active_rms > 1e-4 ? std::clamp(kTargetRms / active_rms, 0.55, 2.40) : 1.0;

    const std::size_t active_len = trim_end - trim_start;
    const std::size_t fade_len = std::min<std::size_t>(
        active_len / 4, static_cast<std::size_t>(std::llround(0.006 * sr)));

    const std::size_t lead_silence = static_cast<std::size_t>(std::llround(0.012 * sr));
    const std::size_t trail_silence = trailing_pause_samples(audio.sample_rate, settings.speed, boundary);

    std::vector<int16_t> out(lead_silence + active_len + trail_silence, 0);
    for (std::size_t i = 0; i < active_len; ++i) {
        double sample = signal[trim_start + i] * level_gain;
        if (fade_len > 1) {
            if (i < fade_len) {
                const double t = static_cast<double>(i) / static_cast<double>(fade_len);
                sample *= 0.5 * (1.0 - std::cos(kPi * t));
            } else if (i + fade_len >= active_len) {
                const double t =
                    static_cast<double>(active_len - 1 - i) / static_cast<double>(fade_len);
                sample *= 0.5 * (1.0 - std::cos(kPi * t));
            }
        }
        sample = soft_limit(sample);
        const auto quantized = static_cast<std::int64_t>(std::llround(sample * 32767.0));
        out[lead_silence + i] =
            static_cast<int16_t>(std::clamp<std::int64_t>(quantized, -32768, 32767));
    }

    audio.samples = std::move(out);
}

void apply_output_gain(PcmAudio& audio, const VoiceSettings& settings) {
    if (settings.gain_db == 0.0) {
        return;
    }
    const double gain = std::pow(10.0, settings.gain_db / 20.0);
    for (auto& sample : audio.samples) {
        const auto scaled = static_cast<std::int64_t>(std::llround(sample * gain));
        sample = static_cast<std::int16_t>(
            std::clamp<std::int64_t>(scaled, -32768, 32767));
    }
}

}  // namespace trv
