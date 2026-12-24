#pragma once

#include "trv/text_normalizer.h"

#include <string>
#include <vector>

namespace trv {

struct PhonemeSentence {
    std::string phonemes;
    BoundaryTone boundary;
};

// Turns text into the neural voices' phonemes with Flite's lexicon and letter-to-sound rules.
// Flite keeps global state, so use it from the thread that also runs Flite's voices.
class Phonemizer {
public:
    Phonemizer();
    ~Phonemizer();
    Phonemizer(const Phonemizer&) = delete;
    Phonemizer& operator=(const Phonemizer&) = delete;
    [[nodiscard]] std::vector<PhonemeSentence> sentences(const std::string& text) const;

private:
    void* voice_;
};

}  // namespace trv
