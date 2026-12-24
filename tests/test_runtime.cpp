#include "trv/streaming_runtime.h"
#include "trv/delivery.h"
#include "../src/playback_queue.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;

class BlockingSpeech final : public trv::SpeechEngine {
public:
    int sample_rate() const override { return 8000; }

    trv::PcmAudio synthesize(const std::string& text,
                             const trv::VoiceSettings& settings) override {
        std::unique_lock<std::mutex> lock(mutex);
        synthesized.push_back(text);
        voices.push_back(settings);
        entered = true;
        condition.notify_all();
        if (block_first && synthesized.size() == 1) {
            condition.wait(lock, [this] { return released; });
        }
        trv::PcmAudio result;
        result.sample_rate = 8000;
        result.channels = 1;
        result.samples.assign(80, static_cast<int16_t>(100));
        return result;
    }

    void wait_until_entered() {
        std::unique_lock<std::mutex> lock(mutex);
        condition.wait_for(lock, 2s, [this] { return entered; });
    }

    void release() {
        std::lock_guard<std::mutex> lock(mutex);
        released = true;
        condition.notify_all();
    }

    std::mutex mutex;
    std::condition_variable condition;
    std::vector<std::string> synthesized;
    std::vector<trv::VoiceSettings> voices;
    bool block_first = true;
    bool entered = false;
    bool released = false;
};

class RecordingAudio final : public trv::AudioSink {
public:
    bool enqueue(std::uint64_t generation, trv::PcmAudio) override {
        std::lock_guard<std::mutex> lock(mutex);
        if (generation != valid) {
            return false;
        }
        played.push_back(generation);
        return true;
    }

    void set_valid_generation(std::uint64_t generation) override {
        std::lock_guard<std::mutex> lock(mutex);
        valid = generation;
    }

    void interrupt() override {
        std::lock_guard<std::mutex> lock(mutex);
        played.clear();
    }

    bool is_drained(std::uint64_t) const override { return true; }

    mutable std::mutex mutex;
    std::uint64_t valid = 0;
    std::vector<std::uint64_t> played;
};

trv::Command command(trv::CommandType type, std::string session,
                     std::string text = {}) {
    return {type, std::move(session), std::move(text), std::nullopt, {}};
}

bool wait_for_event(std::mutex& mutex, const std::vector<std::string>& events,
                    const std::string& needle) {
    for (int attempt = 0; attempt < 200; ++attempt) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (const auto& event : events) {
                if (event.find(needle) != std::string::npos) {
                    return true;
                }
            }
        }
        std::this_thread::sleep_for(10ms);
    }
    return false;
}

class NumberedSpeech final : public trv::SpeechEngine {
public:
    int sample_rate() const override { return 8000; }

    trv::PcmAudio synthesize(const std::string& text, const trv::VoiceSettings&) override {
        if (text == "throw") throw std::runtime_error("synthetic failure");
        if (text.size() > trv::PhraseChunker::kHardMaximum) {
            throw std::runtime_error("unbounded synthesis input");
        }
        received += text;
        trv::PcmAudio pcm;
        pcm.sample_rate = sample_rate();
        // Expand one very short input beyond the physical sink's 20-second limit.
        const std::size_t count = text == "123" ? 160001 : text.size() * 181;
        for (std::size_t n = 0; n < count; ++n) {
            pcm.samples.push_back(static_cast<int16_t>(1 + expected.size() % 30000));
            expected.push_back(pcm.samples.back());
        }
        return pcm;
    }

    std::string received;
    std::vector<int16_t> expected;
};

// Exercise the production queue with an immediate virtual consumer. Freezing
// generation one lets us test replacement during a blocked second slice.
class TinyAudio final : public trv::AudioSink {
public:
    std::size_t maximum_block_frames() const override { return 97; }
    bool enqueue(std::uint64_t generation, trv::PcmAudio pcm) override {
        if (reject || !queue.write(generation, pcm)) return false;
        if (!(freeze_first && generation == 1)) {
            const auto offset = played.size();
            played.resize(offset + pcm.frame_count());
            // A callback may miss the queue lock during a maintenance poll.
            // Retry that silent callback. Synthetic samples are all nonzero.
            for (int attempt = 0; attempt < 100; ++attempt) {
                queue.read(played.data() + offset, pcm.frame_count());
                if (played[offset]) return true;
                std::this_thread::yield();
            }
            return false;
        }
        return true;
    }
    void set_valid_generation(std::uint64_t gen) override { queue.set_generation(gen); }
    void interrupt() override { queue.interrupt(); }
    bool is_drained(std::uint64_t gen) const override { return queue.drained(gen); }
    bool failed() const override { return queue.failed(); }

    trv::PlaybackQueue queue{97, 8000, 500ms};
    bool freeze_first = false;
    bool reject = false;
    std::vector<int16_t> played;
};

bool test_delivery() {
    std::string long_text;
    for (int i = 0; i < 50; ++i) long_text += "one two three four ";
    long_text += "five.";
    for (const auto& text : {long_text, std::string("123")}) {
        NumberedSpeech speech;
        TinyAudio audio;
        audio.set_valid_generation(1);
        if (!trv::queue_say(speech, audio, 1, text, {}) ||
            speech.received != text || audio.played != speech.expected) return false;

        NumberedSpeech stream_speech;
        TinyAudio stream_audio;
        std::mutex mutex;
        std::vector<std::string> events;
        trv::StreamingRuntime runtime(stream_speech, stream_audio, [&](const std::string& event) {
            std::lock_guard<std::mutex> lock(mutex);
            events.push_back(event);
        });
        runtime.start_workers();
        runtime.handle(command(trv::CommandType::Start, "long"));
        runtime.handle(command(trv::CommandType::Append, "long", text));
        runtime.handle(command(trv::CommandType::Finish, "long"));
        const bool done = wait_for_event(mutex, events, "\"type\":\"finished\"");
        runtime.shutdown(false);
        if (!done || stream_speech.received != text || stream_audio.played != stream_speech.expected ||
            events.size() != 4 || events[1].find("\"accepted\"") == std::string::npos ||
            events[2].find("\"speaking\"") == std::string::npos) return false;
    }
    return true;
}

bool test_failed_turns() {
    for (std::string mode : {"interrupt", "throw", "reject", "stall"}) {
        NumberedSpeech speech;
        TinyAudio audio;
        audio.freeze_first = mode == "interrupt" || mode == "stall";
        audio.reject = mode == "reject";
        std::mutex mutex;
        std::vector<std::string> events;
        trv::StreamingRuntime runtime(speech, audio, [&](const std::string& event) {
            std::lock_guard<std::mutex> lock(mutex);
            events.push_back(event);
        });
        runtime.start_workers();
        runtime.handle(command(trv::CommandType::Start, "old"));
        runtime.handle(command(trv::CommandType::Append, "old", mode));
        runtime.handle(command(trv::CommandType::Finish, "old"));
        if (mode == "interrupt") {
            if (!wait_for_event(mutex, events, "\"speaking\"")) return false;
            runtime.handle(command(trv::CommandType::Interrupt, "old"));
            if (!wait_for_event(mutex, events, "\"interrupted\"")) return false;
        } else if (!wait_for_event(mutex, events,
                                   mode == "throw" ? "\"synthesis_failed\"" : "\"audio_unavailable\"")) {
            return false;
        }
        if (mode == "reject") audio.reject = false;
        runtime.handle(command(trv::CommandType::Start, "new"));
        runtime.handle(command(trv::CommandType::Append, "new", "Done!"));
        runtime.handle(command(trv::CommandType::Finish, "new"));
        const bool finished = wait_for_event(mutex, events, "\"finished\"");
        runtime.shutdown(false);
        if (!finished || audio.played.size() != 5 * 181) return false;
        for (const auto& event : events) {
            if (event.find("\"finished\"") != std::string::npos &&
                event.find("\"old\"") != std::string::npos) return false;
        }
    }
    return true;
}

// A voice that loads during the first session must not take over halfway through it.
bool test_stand_in() {
    class LoadingSpeech final : public trv::SpeechEngine {
    public:
        int sample_rate() const override { return 8000; }
        std::string ready_model(const std::string& model) override {
            return loaded ? model : trv::kVoiceModels[0];
        }
        trv::PcmAudio synthesize(const std::string&, const trv::VoiceSettings& voice) override {
            loaded = true;
            models.push_back(voice.model);
            return {8000, 1, std::vector<int16_t>(80, 100)};
        }
        std::atomic<bool> loaded{false};
        std::vector<std::string> models;
    } speech;
    RecordingAudio audio;
    std::mutex mutex;
    std::vector<std::string> events;
    trv::VoiceSettings voice;
    voice.model = "wanted";
    trv::StreamingRuntime runtime(speech, audio, [&](const std::string& event) {
        std::lock_guard<std::mutex> lock(mutex);
        events.push_back(event);
    }, voice);
    runtime.start_workers();
    for (const std::string session : {"one", "two"}) {
        runtime.handle(command(trv::CommandType::Start, session));
        runtime.handle(command(trv::CommandType::Append, session,
                               "This first sentence is long enough to speak by itself. "
                               "This second sentence is long enough to speak by itself too."));
        runtime.handle(command(trv::CommandType::Finish, session));
        if (!wait_for_event(mutex, events, "\"type\":\"finished\",\"session\":\"" + session)) return false;
    }
    runtime.shutdown(false);
    const std::string stand_in = trv::kVoiceModels[0];
    const std::size_t half = speech.models.size() / 2;
    if (half < 2) return false;
    for (std::size_t i = 0; i < speech.models.size(); ++i) {
        if (speech.models[i] != (i < half ? stand_in : "wanted")) return false;
    }
    return events.front().find("\"model\":\"" + stand_in + "\"") != std::string::npos;
}

}  // namespace

int main() {
    if (!test_stand_in()) {
        std::cerr << "stand-in voice test failed\n";
        return 1;
    }
    if (!test_delivery() || !test_failed_turns()) {
        std::cerr << "bounded delivery or failure recovery test failed\n";
        return 1;
    }
    {
        BlockingSpeech speech;
        RecordingAudio audio;
        std::mutex event_mutex;
        std::vector<std::string> events;
        trv::StreamingRuntime runtime(speech, audio, [&](const std::string& event) {
            std::lock_guard<std::mutex> lock(event_mutex);
            events.push_back(event);
        });
        runtime.start_workers();

        runtime.handle(command(trv::CommandType::Start, "A"));
        runtime.handle(command(
            trv::CommandType::Append, "A",
            "This obsolete sentence is long enough to synthesize immediately."));
        speech.wait_until_entered();
        runtime.handle(command(trv::CommandType::Interrupt, "A"));
        auto replacement = command(trv::CommandType::Start, "B");
        replacement.voice.model = trv::has_voice_model("rms") ? "rms" : trv::kVoiceModels[0];
        replacement.voice.preset = "deep";
        replacement.voice.speed = 1.2;
        runtime.handle(replacement);
        runtime.handle(command(trv::CommandType::Append, "B",
                               "That response was interrupted. This is the replacement."));
        runtime.handle(command(trv::CommandType::Finish, "B"));
        speech.release();

        const bool interrupted =
            wait_for_event(event_mutex, events, "\"type\":\"interrupted\"");
        const bool finished = wait_for_event(event_mutex, events, "\"type\":\"finished\"");
        bool only_replacement_played = false;
        bool replacement_voice_applied = false;
        {
            std::lock_guard<std::mutex> lock(audio.mutex);
            only_replacement_played = !audio.played.empty();
            for (const auto generation : audio.played) {
                only_replacement_played = only_replacement_played && generation == 3;
            }
        }
        {
            std::lock_guard<std::mutex> lock(speech.mutex);
            replacement_voice_applied = speech.voices.size() >= 2 &&
                speech.voices.back().model == replacement.voice.model &&
                speech.voices.back().preset == "deep" &&
                speech.voices.back().speed == 1.2;
        }
        runtime.shutdown(false);
        if (!interrupted || !finished || !only_replacement_played ||
            !replacement_voice_applied) {
            std::cerr << "runtime cancellation/replacement test failed\n";
            return 1;
        }
    }

    {
        BlockingSpeech speech;
        RecordingAudio audio;
        std::mutex event_mutex;
        std::vector<std::string> events;
        trv::StreamingRuntime runtime(speech, audio, [&](const std::string& event) {
            std::lock_guard<std::mutex> lock(event_mutex);
            events.push_back(event);
        });
        runtime.start_workers();
        runtime.handle(command(trv::CommandType::Start, "saturated"));
        runtime.handle(command(trv::CommandType::Append, "saturated",
                               std::string(trv::StreamingRuntime::kMaximumPendingTextBytes, 'a')));
        speech.wait_until_entered();
        runtime.handle(command(trv::CommandType::Append, "saturated", "x"));
        const bool backpressure = wait_for_event(event_mutex, events, "\"code\":\"backpressure\"");
        runtime.handle(command(trv::CommandType::Interrupt, "saturated"));
        const bool interrupt_while_full =
            wait_for_event(event_mutex, events, "\"type\":\"interrupted\"");
        speech.release();
        runtime.shutdown(false);
        if (!backpressure || !interrupt_while_full) {
            std::cerr << "runtime bounded-queue test failed\n";
            return 1;
        }
    }

    {
        BlockingSpeech speech;
        speech.block_first = false;
        RecordingAudio audio;
        std::mutex event_mutex;
        std::vector<std::string> events;
        trv::StreamingRuntime runtime(speech, audio, [&](const std::string& event) {
            std::lock_guard<std::mutex> lock(event_mutex);
            events.push_back(event);
        });
        runtime.start_workers();
        runtime.handle(command(trv::CommandType::Start, "idle"));
        runtime.handle(command(trv::CommandType::Append, "idle", "short idle fragment"));
        const bool idle_spoke = wait_for_event(event_mutex, events, "\"type\":\"speaking\"");
        runtime.handle(command(trv::CommandType::Finish, "idle"));
        const bool idle_finished = wait_for_event(event_mutex, events, "\"type\":\"finished\"");
        runtime.shutdown(false);
        if (!idle_spoke || !idle_finished) {
            std::cerr << "runtime idle-flush test failed\n";
            return 1;
        }
    }

    std::cout << "runtime tests passed\n";
    return 0;
}
