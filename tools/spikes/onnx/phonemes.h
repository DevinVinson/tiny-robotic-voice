#pragma once
#include <string>
#include <vector>

// Turns text into model phonemes with Flite's lexicon and letter-to-sound rules.
// No eSpeak and no model-specific dictionary.
enum class Style {
    Misaki,    // Kitten, Kokoro
    EspeakGb,  // Piper voices trained with eSpeak voice "en", which is British
    EspeakUs,  // Piper voices trained with eSpeak voice "en-us"
};

class Phonemizer {
public:
    Phonemizer();
    ~Phonemizer();
    Phonemizer(const Phonemizer&) = delete;
    Phonemizer& operator=(const Phonemizer&) = delete;
    // One phoneme string per sentence.
    std::vector<std::string> sentences(const std::string& text, Style style) const;

private:
    void* voice_;
};
