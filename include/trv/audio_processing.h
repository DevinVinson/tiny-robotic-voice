#pragma once

#include "trv/audio.h"
#include "trv/text_normalizer.h"
#include "trv/voice_settings.h"

namespace trv {

// Applies model-aware tone shaping, de-buzzing EQ, punctuation-aware breath pauses,
// gentle loudness leveling, soft limiting, and click-free edge fades to synthesized speech.
void shape_speech_audio(PcmAudio& audio, const VoiceSettings& settings,
                        BoundaryTone boundary = BoundaryTone::Declarative);

// Applies explicit user output gain in dB with saturating 16-bit PCM clipping.
void apply_output_gain(PcmAudio& audio, const VoiceSettings& settings);

}  // namespace trv
