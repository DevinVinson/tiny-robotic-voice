// Installer, pronunciation and stand-in voice tests. No network: a stand-in curl serves fake files.
// With voices installed, TRV_TEST_VOICES=1 also speaks through each of them.
#include "../src/phonemizer.h"
#include "../src/voice_installer.h"
#include "trv/audio_processing.h"
#include "trv/speech_engine.h"
#include "trv/voice_catalog.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;
int failures = 0;

void expect(bool condition, const std::string& message) {
    if (condition) return;
    std::cerr << "FAILED: " << message << '\n';
    ++failures;
}

void write(const fs::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

bool nothing_in(const fs::path& path) { return !fs::exists(path) || fs::is_empty(path); }

void test_pronunciation() {
    const trv::Phonemizer phonemizer;
    const auto says = [&](const std::string& text, const std::string& wanted) {
        std::string all;
        for (const auto& sentence : phonemizer.sentences(text)) all += sentence.phonemes + "|";
        expect(all.find(wanted) != std::string::npos, text + " -> " + all + " lacks " + wanted);
    };
    says("The API returned an error, so I opened a PR.", "ˌApˌiˈI ");
    says("The API returned an error, so I opened a PR.", "ə pˌiˈɑɹ.");
    says("Check the URL.", "jˌuˌɑɹˈɛl.");
    says("The IDs match.", "ˌIdˈiz ");
    says("Can I QA this?", " I kjˌuˈA ");
    says("I ID the user.", "I ˌIdˈi ");
    says("AWS is up.", "ˈɛs ");
    says("Merge the APIs, please.", "ˌApˌiˈIz,");
    const auto two = phonemizer.sentences("Ready? Go");
    expect(two.size() == 2 && two[0].boundary == trv::BoundaryTone::Question &&
               two[1].boundary == trv::BoundaryTone::Neutral,
           "sentence boundaries");
    expect(phonemizer.sentences("...").empty(), "punctuation alone has no phonemes");
}

void test_resample() {
    for (const auto& [from, to] : {std::pair{16000, 24000}, {24000, 16000}, {30240, 24000}}) {
        std::vector<float> input(static_cast<std::size_t>(from));
        for (std::size_t i = 0; i < input.size(); ++i) {
            input[i] = static_cast<float>(std::sin(2 * 3.14159265358979 * 1000.0 * i / from));
        }
        const auto output = trv::resample(input, from, to);
        expect(output.size() == static_cast<std::size_t>(to), "resampled length");
        double worst = 0;
        for (std::size_t i = 200; i + 200 < output.size(); ++i) {
            worst = std::max(worst, std::abs(output[i] - std::sin(2 * 3.14159265358979 * 1000.0 * i / to)));
        }
        expect(worst < 0.002, "a 1 kHz tone survives resampling, error " + std::to_string(worst));
    }
    std::vector<float> high(24000);
    for (std::size_t i = 0; i < high.size(); ++i) {
        high[i] = static_cast<float>(std::sin(2 * 3.14159265358979 * 10000.0 * i / 24000));
    }
    double peak = 0;
    const auto low = trv::resample(high, 24000, 16000);
    for (std::size_t i = 200; i + 200 < low.size(); ++i) peak = std::max(peak, double(std::abs(low[i])));
    expect(peak < 0.01, "sound above the new range is removed, peak " + std::to_string(peak));
}

void test_checksum(const fs::path& work) {
    write(work / "abc", "abc");
    expect(trv::sha256_file(work / "abc") ==
               "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 of abc");
    write(work / "long", std::string(1000000, 'a'));
    expect(trv::sha256_file(work / "long") ==
               "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "sha256 of 1M a");
    write(work / "empty", "");
    expect(trv::sha256_file(work / "empty") ==
               "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 of nothing");
}

// Each stand-in curl must leave no voice behind, and no leftovers.
void test_failed_installs(const fs::path& work) {
    const std::string path = std::getenv("PATH");
    fs::create_directories(work / "bin");
    const fs::path home = work / "home with space";
    ::setenv("TRV_HOME", home.c_str(), 1);
    const auto* voice = trv::find_neural_voice("heart");
    const std::pair<const char*, const char*> cases[] = {
        {"exit 6", "exit code 6"},
        {"while [ $# -gt 1 ]; do [ \"$1\" = -o ] && echo tampered > \"$2\"; shift; done", "checksum"},
        {"exit 0", ""},
    };
    for (const auto& [script, message] : cases) {
        write(work / "bin" / "curl", std::string("#!/bin/sh\n") + script + "\n");
        fs::permissions(work / "bin" / "curl", fs::perms::owner_all);
        ::setenv("PATH", ((work / "bin").string() + ":" + path).c_str(), 1);
        std::ostringstream progress;
        std::string error;
        expect(!trv::install_voice(*voice, progress, error), std::string("rejects: ") + script);
        expect(!error.empty() && error.find(message) != std::string::npos, "explains: " + error);
        expect(!trv::voice_installed(*voice) && nothing_in(home), "leaves nothing behind");
    }
    ::setenv("PATH", (work / "nowhere").c_str(), 1);
    std::ostringstream progress;
    std::string error;
    expect(!trv::install_voice(*voice, progress, error) &&
               error.find("needs curl") != std::string::npos, "names a missing curl: " + error);
    ::setenv("PATH", path.c_str(), 1);
}

void test_settings_and_stand_in(const fs::path& work) {
    ::setenv("TRV_HOME", (work / "broken").c_str(), 1);
    trv::VoiceSettings settings;
    trv::VoiceSettingsPatch patch;
    patch.model = "eleanor";
    std::string error;
    expect(!trv::apply_voice_settings_patch(settings, patch, error) &&
               error.find("trv voices install eleanor") != std::string::npos,
           "an absent voice says how to install it: " + error);

    // Files that exist but cannot load: sessions must still get a voice.
    const auto* voice = trv::find_neural_voice("eleanor");
    if (!trv::runtime_download()) return;
    fs::create_directories(trv::voice_folder(*voice));
    fs::create_directories(trv::runtime_library().parent_path());
    write(trv::runtime_library(), "not a library");
    for (const auto& file : voice->files) write(trv::voice_folder(*voice) / file.name, "x");
    expect(trv::apply_voice_settings_patch(settings, patch, error), "a present voice is accepted");
    auto engine = trv::make_speech_engine();
    const std::string stand_in = trv::has_voice_model("rms") ? "rms" : trv::kVoiceModels[0];
    for (int i = 0; i < 3; ++i) {
        expect(engine->ready_model("eleanor") == stand_in, "a broken voice falls back");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    settings.model = stand_in;
    const auto audio = engine->synthesize("Still talking.", settings);
    expect(engine->sample_rate() == 24000 && audio.sample_rate == 24000 && audio.samples.size() > 12000,
           "the stand-in speaks at the shared rate");
}

void test_installed_voices() {
    auto engine = trv::make_speech_engine();
    for (const auto& voice : trv::neural_voices()) {
        const std::string id = voice.id;
        if (!trv::voice_installed(voice)) {
            expect(false, id + " is not installed");
            continue;
        }
        expect(engine->ready_model(id) != id, id + " does not make a session wait");
        trv::VoiceSettings normal;
        normal.model = id;
        const std::string text = "The tests passed. Ready for the next step?";
        const auto base = engine->synthesize(text, normal);
        expect(engine->ready_model(id) == id, id + " takes over once loaded");
        auto fast = normal, high = normal;
        fast.speed = 1.5;
        high.pitch_semitones = 4;
        const auto quick = engine->synthesize(text, fast);
        const auto raised = engine->synthesize(text, high);
        const double seconds = double(base.samples.size()) / base.sample_rate;
        const double pitch_length = double(raised.samples.size()) / double(base.samples.size());
        expect(seconds > 1.5 && seconds < 5, id + " length " + std::to_string(seconds));
        expect(quick.samples.size() < base.samples.size() * 0.85, id + " speeds up");
        expect(pitch_length > 0.85 && pitch_length < 1.15,
               id + " keeps its timing at a new pitch: " + std::to_string(pitch_length));
        expect(!engine->synthesize("Done!", normal).samples.empty(), id + " says one word");
        expect(!engine->synthesize("...", normal).samples.empty(), id + " survives punctuation");
        const auto digits = engine->synthesize(std::string(170, '7'), normal);
        expect(digits.samples.size() > 24000 * 20, id + " reads a very long number");
        for (const char* opening : {"The tests passed.", "Four files changed.", "Done!"}) {
            const auto clip = engine->synthesize(opening, normal);
            std::size_t start = 0;
            while (start < clip.samples.size() && std::abs(clip.samples[start]) < 1000) ++start;
            expect(start < 24000 * 0.16, id + " starts promptly: " + opening + " " +
                                             std::to_string(start * 1000 / 24000) + " ms");
        }
        std::cout << id << ": " << seconds << " s\n";
    }
}
}  // namespace

int main() {
    if (std::getenv("TRV_TEST_VOICES")) {
        test_installed_voices();
    } else {
        const fs::path work = fs::temp_directory_path() / ("trv-test-" + std::to_string(::getpid()));
        fs::create_directories(work);
        test_pronunciation();
        test_resample();
        test_checksum(work);
        test_failed_installs(work);
        test_settings_and_stand_in(work);
        fs::remove_all(work);
    }
    if (failures) return 1;
    std::cout << "voice tests passed\n";
    return 0;
}
