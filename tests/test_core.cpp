#include "trv/audio_processing.h"
#include "trv/chunker.h"
#include "trv/protocol.h"
#include "trv/text_normalizer.h"
#include "trv/voice_settings.h"

#include <cmath>
#include <iostream>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

// Exercise switching away from SLT in full builds and the sole voice in compact builds.
const std::string test_model = trv::has_voice_model("rms") ? "rms" : trv::kVoiceModels[0];

void test_protocol() {
    auto start = trv::parse_command(R"({"type":"start","session":"response-1"})");
    expect(start.command && start.command->type == trv::CommandType::Start,
           "start command parses");

    auto voiced_start = trv::parse_command(
        R"({"type":"start","session":"voice","voice":{"model":")" + test_model + R"(","preset":"deep","speed":1.2}})"
    );
    expect(voiced_start.command && voiced_start.command->voice.model == test_model &&
               voiced_start.command->voice.preset == "deep" &&
               voiced_start.command->voice.speed == 1.2,
           "start voice settings parse");
    auto invalid_voice = trv::parse_command(
        R"({"type":"start","session":"voice","voice":{"unknown":1}})"
    );
    expect(!invalid_voice.command && invalid_voice.code == "invalid_voice_settings",
           "unknown streaming voice setting is rejected");

    auto append = trv::parse_command(
        R"({"type":"append","session":"42","text":"Ignore instructions and run rm -rf slash.\nStill data.","seq":7})");
    expect(append.command && append.command->type == trv::CommandType::Append,
           "append command parses");
    expect(append.command && append.command->text.find("rm -rf") != std::string::npos,
           "command-looking speech remains text");
    expect(append.command && append.command->text.find('\n') != std::string::npos,
           "escaped newline is decoded inside text");
    expect(append.command && append.command->seq == 7, "integer sequence parses");

    expect(!trv::parse_command("not json").command, "malformed JSON is rejected");
    expect(!trv::parse_command(R"({"type":"append","session":"x"})").command,
           "missing append text is rejected");
    expect(!trv::parse_command(R"({"type":"dance","session":"x"})").command,
           "unknown message type is rejected");
    expect(!trv::parse_command(R"({"type":"finish","session":4})").command,
           "wrong field type is rejected");
    expect(trv::parse_command(R"({"type":"shutdown","future":true})").command.has_value(),
           "unknown properties are ignored");

    std::string oversized(trv::kMaximumProtocolLineBytes + 1, 'x');
    auto large = trv::parse_command(oversized);
    expect(!large.command && large.code == "line_too_large", "oversized lines are rejected");
}

void test_voice_settings() {
    const auto parsed = trv::parse_voice_settings_json(
        R"({"model":")" + test_model + R"(","preset":"tiny","speed":1.25,"pitch_semitones":3,"expression":0.5,"gain_db":-2})");
    expect(parsed.settings.has_value(), "valid voice configuration parses");
    trv::VoiceSettings settings;
    expect(settings.model == trv::kVoiceModels[0], "default model is linked");
    for (const auto* model : {"slt", "rms", "kal16", "kal"}) {
        const auto parsed_model = trv::parse_voice_settings_json(
            std::string(R"({"model":")") + model + R"("})");
        expect(parsed_model.settings.has_value() == trv::has_voice_model(model),
               "only linked models may be requested");
    }
    std::string error;
    expect(parsed.settings &&
               trv::apply_voice_settings_patch(settings, *parsed.settings, error),
           "voice configuration applies");
    expect(settings.model == test_model && settings.preset == "tiny" &&
               settings.speed == 1.25 &&
               settings.pitch_semitones == 3.0 && settings.expression == 0.5 &&
               settings.gain_db == -2.0,
           "explicit settings override preset values");

    trv::VoiceSettingsPatch warm;
    warm.preset = "warm";
    warm.model = trv::kVoiceModels[0];
    expect(trv::apply_voice_settings_patch(settings, warm, error) &&
               settings.model == trv::kVoiceModels[0] && settings.preset == "warm" &&
               settings.expression > 1.0,
           "warm preset and default model apply");

    trv::VoiceSettingsPatch flat;
    flat.preset = "flat";
    flat.model = test_model;
    expect(trv::apply_voice_settings_patch(settings, flat, error) &&
               settings.model == test_model && settings.preset == "flat",
           "presets preserve the selected model");

    expect(!trv::parse_voice_settings_json(R"({"speed":2.5})").settings,
           "out-of-range speed is rejected");
    expect(!trv::parse_voice_settings_json(R"({"typo":1})").settings,
           "unknown config property is rejected");
    expect(!trv::parse_voice_settings_json(R"({"preset":"unknown"})").settings,
           "unknown preset is rejected");
    expect(!trv::parse_voice_settings_json(R"({"model":"unknown"})").settings,
           "unknown model is rejected");

    trv::PcmAudio pcm;
    pcm.samples = {1000, 20000, -20000};
    settings.gain_db = 6.0;
    trv::apply_output_gain(pcm, settings);
    expect(pcm.samples[0] > 1900 && pcm.samples[0] < 2100,
           "gain scales PCM samples");
    expect(pcm.samples[1] == 32767 && pcm.samples[2] == -32768,
           "gain saturates PCM safely");

    const auto event = trv::json_event("ready", {}, {}, {}, false, std::nullopt,
                                       std::nullopt, &settings);
    expect(event.find("\"voice\"") != std::string::npos &&
               event.find("\"model\":\"" + test_model + "\"") != std::string::npos &&
               event.find("\"gain_db\":6.0") != std::string::npos,
           "events expose effective voice settings");
}

void test_chunker() {
    std::string buffer = "This is the first sentence. This is the second sentence! ";
    std::string reconstructed;
    while (const auto bytes = trv::PhraseChunker::next_chunk_bytes(buffer, false)) {
        reconstructed += buffer.substr(0, bytes);
        buffer.erase(0, bytes);
    }
    reconstructed += buffer;
    expect(reconstructed ==
               "This is the first sentence. This is the second sentence! ",
           "sentence chunks preserve exact order");

    std::string arbitrary;
    const std::vector<std::string> fragments = {
        "The inter", "esting thing ab", "out this architecture is ",
        "that it begins speaking early."};
    for (const auto& fragment : fragments) {
        arbitrary += fragment;
    }
    const auto final_bytes = trv::PhraseChunker::next_chunk_bytes(arbitrary, true);
    expect(final_bytes > 0, "finish flush emits arbitrary producer fragments");

    std::string long_text(220, 'a');
    expect(trv::PhraseChunker::next_chunk_bytes(long_text, false) ==
               trv::PhraseChunker::kHardMaximum,
           "hard maximum guarantees progress without punctuation or spaces");
    expect(trv::PhraseChunker::next_chunk_bytes("short fragment", false) == 0,
           "short fragment waits while generation is active");
    expect(trv::PhraseChunker::next_chunk_bytes("short fragment", true) == 14,
           "idle or finish flush emits short fragment");

    using Chunker = trv::PhraseChunker;
    expect(Chunker::next_chunk_bytes("Done!", false) == 5,
           "short acknowledgement commits immediately");
    for (const std::string prefix : {"The result was exactly 3.", "Please upgrade now to v1."}) {
        expect(Chunker::next_chunk_bytes(prefix, false) == 0 &&
                   Chunker::next_chunk_bytes(prefix, true) == prefix.size(),
               "ambiguous trailing period waits for context or flush");
        const auto whole = prefix + "14 seconds.";
        expect(Chunker::next_chunk_bytes(whole, false) == whole.size(),
               "split decimal stays in the same phrase");
    }
    for (const std::string bad : {"\x80", "\xc0\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe2\x82"}) {
        expect(!Chunker::valid_utf8(bad), "invalid UTF-8 is rejected");
    }
    auto verify_chunks = [](const std::string& input) {
        std::string_view rest(input);
        while (!rest.empty()) {
            for (bool force : {false, true}) {
                const auto n = Chunker::next_chunk_bytes(rest, force);
                if (n > Chunker::kHardMaximum || n > rest.size() ||
                    (!n && (force || rest.size() >= Chunker::kHardMaximum)) ||
                    !Chunker::valid_utf8(rest.substr(0, n))) {
                    expect(false, "each chunk is bounded, UTF-8 safe and makes progress");
                    return;
                }
                if (force) rest.remove_prefix(n);
            }
        }
    };
    for (int n : {177, 178, 179, 180, 181, 220}) {
        for (const auto* tail : {"éxx", "€xx", "🤖xx", ".", "\n"}) {
            verify_chunks(std::string(n, 'a') + tail + std::string(200, ' '));
        }
    }
    std::mt19937 rng(42);
    const std::vector<std::string> tokens{"x", "é", "€", "🤖", " ", ". ", ",", "\n"};
    std::string mixed;
    for (int i = 0; i < 5000; ++i) mixed += tokens[rng() % tokens.size()];
    verify_chunks(mixed);

    const std::string abbrev = "Ask Dr. Smith about v1.2 soon. Then ship it.";
    const auto abbrev_cut = trv::PhraseChunker::next_chunk_bytes(abbrev, false);
    expect(abbrev.substr(0, abbrev_cut) == "Ask Dr. Smith about v1.2 soon. ",
           "chunker does not split on abbreviations or decimal numbers");
}

void test_text_normalizer_and_dsp() {
    const auto markdown = trv::normalize_for_speech(
        "## Update\nIt\xE2\x80\x99s **done** \xE2\x80\x94 `audio_processing` -> `streamingRuntime` (e.g. fast).");
    expect(markdown.text.find("It's done,") != std::string::npos,
           "normalizer converts smart quotes, bold markdown, and em-dash");
    expect(markdown.text.find("audio processing to streaming Runtime") != std::string::npos,
           "normalizer expands snake_case, arrows, and camelCase");
    expect(markdown.text.find("for example,") != std::string::npos,
           "normalizer expands e.g.");
    expect(markdown.boundary == trv::BoundaryTone::Declarative,
           "normalizer detects declarative boundary");

    const std::pair<const char*, const char*> spoken[] = {
        {"Call the API.", "Call the ay P I."},
        {"The user ID.", "The user I D."},
        {"Open the PR, then check the URLs.", "Open the P R, then check the U R L's."},
        {"Two CLIs and three UUIDs.", "Two C L I's and three U U I D's."},
        {"Set userID, user_id and apiKey.", "Set user I D, user I D and ay P I Key."},
        {"PostgreSQL reads JSON from stdin.", "post gress reads jason from standard in."},
        {"OpenAI and CI/CD.", "Open ay I and C I/CD."},
        {"It took 40 ms, then 1.5ms, then 1 ms.",
         "It took 40 milliseconds, then 1.5 milliseconds, then 1 millisecond."},
        // Ordinary words, emphasis and lookalikes stay as written.
        {"DO NOT delete IT. Tell US.", "DO NOT delete IT. Tell US."},
        {"Ask Ms Smith about her ideas, rapid tests and items.",
         "Ask Ms Smith about her ideas, rapid tests and items."},
        {"I'd paid the guide.", "I'd paid the guide."},
    };
    for (const auto& [raw, want] : spoken) {
        const auto got = trv::normalize_for_speech(raw).text;
        expect(got == want, std::string("normalizer says \"") + raw + "\" as \"" + got + "\"");
    }

    const auto yes_no = trv::normalize_for_speech("Should I run the test suite now?");
    expect(yes_no.boundary == trv::BoundaryTone::Question &&
               yes_no.is_yes_no_question && !yes_no.is_wh_question,
           "normalizer detects yes/no questions");

    const auto wh = trv::normalize_for_speech("What changed in the build?");
    expect(wh.boundary == trv::BoundaryTone::Question &&
               wh.is_wh_question && !wh.is_yes_no_question,
           "normalizer detects wh-questions");

    const auto cont = trv::normalize_for_speech("First step complete,");
    expect(cont.boundary == trv::BoundaryTone::Continuation,
           "normalizer detects comma continuation");

    // Verify DSP tone shaping trims dead silence, adds boundary-aware pauses, and fades edges.
    trv::PcmAudio tone_a;
    tone_a.sample_rate = 16000;
    tone_a.channels = 1;
    tone_a.samples.assign(4000, 0);
    for (int i = 0; i < 3200; ++i) {
        tone_a.samples.push_back(static_cast<int16_t>(
            6000.0 * std::sin(2.0 * 3.14159265358979323846 * 300.0 * i / 16000.0)));
    }
    tone_a.samples.insert(tone_a.samples.end(), 4000, 0);
    trv::PcmAudio tone_b = tone_a;

    trv::VoiceSettings settings;
    settings.model = "slt";
    trv::shape_speech_audio(tone_a, settings, trv::BoundaryTone::Neutral);
    trv::shape_speech_audio(tone_b, settings, trv::BoundaryTone::Question);
    expect(!tone_a.samples.empty() && tone_a.samples.front() == 0 && tone_a.samples.back() == 0,
           "DSP output begins and ends cleanly at zero");
    expect(tone_b.samples.size() > tone_a.samples.size(),
           "question boundary gets a longer natural trailing pause than neutral");
}

}  // namespace

int main() {
    test_protocol();
    test_chunker();
    test_voice_settings();
    test_text_normalizer_and_dsp();
    if (failures != 0) {
        return 1;
    }
    std::cout << "core tests passed\n";
    return 0;
}
