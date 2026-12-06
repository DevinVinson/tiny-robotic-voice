#pragma once

#include <string>

namespace trv {

enum class BoundaryTone {
    Neutral = 0,
    Declarative = 1,
    Question = 2,
    Exclamation = 3,
    Continuation = 4,
};

struct NormalizedSpeech {
    std::string text;
    BoundaryTone boundary = BoundaryTone::Neutral;
    bool is_yes_no_question = false;
    bool is_wh_question = false;
};

[[nodiscard]] NormalizedSpeech normalize_for_speech(const std::string& raw_text);

}  // namespace trv
