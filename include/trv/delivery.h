#pragma once

#include "trv/audio_processing.h"
#include "trv/chunker.h"
#include "trv/speech_engine.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace trv {

// A short phrase can expand beyond the entire playback queue. Submit bounded
// slices, notifying stream clients as soon as the first slice is accepted.
template <typename OnFirstBlock>
bool deliver_pcm(AudioSink& audio, std::uint64_t generation, PcmAudio pcm,
                 const VoiceSettings& voice, OnFirstBlock first_block) {
    if (pcm.channels != 1 || pcm.sample_rate <= 0 || pcm.samples.empty()) {
        return false;
    }
    const auto limit = std::min(audio.maximum_block_frames(),
                                std::max<std::size_t>(1, pcm.sample_rate / 25));
    if (!limit) {
        return false;
    }
    apply_output_gain(pcm, voice);
    for (std::size_t offset = 0; offset < pcm.samples.size();) {
        const auto count = std::min(limit, pcm.samples.size() - offset);
        PcmAudio block;
        block.sample_rate = pcm.sample_rate;
        const auto start = pcm.samples.begin() + offset;
        block.samples.assign(start, start + count);
        if (!audio.enqueue(generation, std::move(block))) {
            return false;
        }
        if (offset == 0) {
            first_block();
        }
        offset += count;
    }
    return true;
}

// Keep short one-shot readings intact. For longer input, only synthesize one
// bounded phrase at a time so playback can start before rendering completes.
inline bool queue_say(SpeechEngine& speech, AudioSink& audio, std::uint64_t generation,
                      std::string_view text, const VoiceSettings& voice) {
    bool submitted = false;
    while (!text.empty()) {
        const auto count = text.size() <= PhraseChunker::kHardMaximum
                               ? text.size()
                               : PhraseChunker::next_chunk_bytes(text, true);
        if (count == 0) {
            return false;
        }
        const auto phrase = text.substr(0, count);
        text.remove_prefix(count);
        if (!PhraseChunker::has_speakable_text(phrase)) {
            continue;
        }
        if (!deliver_pcm(audio, generation, speech.synthesize(std::string(phrase), voice),
                         voice, [] {})) {
            return false;
        }
        submitted = true;
    }
    return submitted;
}

}  // namespace trv
