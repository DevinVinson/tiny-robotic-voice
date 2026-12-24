// Headless synthesis worker for run.py. Each process measures one configuration.
#include "trv/audio_processing.h"
#include "trv/speech_engine.h"
#include "trv/voice_catalog.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(__APPLE__) || defined(__linux__)
#include <sys/resource.h>
#endif

namespace {
using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

long peak_kib() {
#if defined(__APPLE__) || defined(__linux__)
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
#ifdef __APPLE__
        return usage.ru_maxrss / 1024;
#else
        return usage.ru_maxrss;
#endif
    }
#endif
    return -1;
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc == 2 && std::string(argv[1]) == "--voices") {
        for (auto model : trv::kVoiceModels) std::cout << model << '\n';
        return 0;
    }
    if (argc != 4) {
        throw std::runtime_error("Use tools/bench/run.py to run this worker.");
    }
    const auto patch = trv::parse_voice_settings_json(argv[1]);
    if (!patch.settings) throw std::runtime_error(patch.message);
    trv::VoiceSettings voice;
    std::string error;
    if (!trv::apply_voice_settings_patch(voice, *patch.settings, error)) {
        throw std::runtime_error(error);
    }

    const int repeat = std::stoi(argv[2]);
    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);) lines.push_back(line);
    const auto start = Clock::now();
    // Neural voices are always shaped. Synthesis waits for one to load, so pass 0 includes that.
    const bool neural = trv::find_neural_voice(voice.model) != nullptr;
    auto engine = neural ? trv::make_speech_engine()
                         : trv::make_flite_engine(std::string(argv[3]) == "shaped");
    const double init_ms = elapsed_ms(start);

    std::cout << "pass,prompt,init_ms,wall_ms,cpu_ms,frames,hz,peak_kib\n"
              << std::fixed << std::setprecision(6);
    for (int pass = 0; pass <= repeat; ++pass) {
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const auto cpu_start = std::clock();
            const auto before = Clock::now();
            auto audio = engine->synthesize(lines[i], voice);
            trv::apply_output_gain(audio, voice);
            const auto wall_ms = elapsed_ms(before);
            const auto cpu_ms = 1000.0 * (std::clock() - cpu_start) / CLOCKS_PER_SEC;
            if (audio.channels != 1 || audio.sample_rate <= 0 ||
                std::none_of(audio.samples.begin(), audio.samples.end(),
                             [](auto sample) { return sample != 0; })) {
                throw std::runtime_error("Invalid or silent PCM for prompt " + std::to_string(i));
            }
            std::cout << pass << ',' << i << ',' << init_ms << ',' << wall_ms << ','
                      << cpu_ms << ',' << audio.frame_count() << ',' << audio.sample_rate
                      << ',' << peak_kib() << '\n';
            if (pass == 0) {
                std::ofstream output;
                output.exceptions(std::ios::failbit | std::ios::badbit);
                output.open(std::to_string(i) + ".pcm", std::ios::binary);
                output.write(reinterpret_cast<const char*>(audio.samples.data()),
                             audio.samples.size() * sizeof(audio.samples[0]));
                output.close();
            }
        }
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << "trv-bench: " << error.what() << '\n';
    return 1;
}
