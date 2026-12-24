#include "phonemizer.h"

#include <cctype>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

extern "C" {
#include "flite.h"
void usenglish_init(cst_voice* v);
cst_lexicon* cmu_lex_init(void);
cst_utterance* utt_synth_text2segs(cst_utterance* u);  // not in the public header
}

namespace trv {
namespace {

struct Phone {
    std::string name;
    bool stressed = false;    // syllable carries stress
    bool secondary = false;   // ... but not the main one in its word
    bool first = false;       // starts a word
    std::string punctuation;  // follows this phone
    bool sentence_end = false;
    bool letter = false;        // the word is one spelled-out letter
    bool letter_vowel = false;  // the vowel that names it
};

using Table = std::map<std::string, const char*>;

const Table kConsonants = {
    {"b", "b"}, {"d", "d"}, {"dh", "ð"}, {"f", "f"}, {"g", "ɡ"}, {"hh", "h"}, {"hv", "h"},
    {"k", "k"}, {"l", "l"}, {"m", "m"}, {"n", "n"}, {"nx", "n"}, {"ng", "ŋ"}, {"p", "p"},
    {"r", "ɹ"}, {"s", "s"}, {"sh", "ʃ"}, {"t", "t"}, {"th", "θ"}, {"v", "v"}, {"w", "w"},
    {"y", "j"}, {"z", "z"}, {"zh", "ʒ"}, {"em", "əm"}, {"en", "ən"}};
const Table kVowels = {
    {"aa", "ɑ"}, {"ae", "æ"}, {"ah", "ʌ"}, {"ao", "ɔ"}, {"aw", "W"}, {"ax", "ə"}, {"ay", "I"},
    {"eh", "ɛ"}, {"ey", "A"}, {"ih", "ɪ"}, {"iy", "i"}, {"ow", "O"}, {"oy", "Y"}, {"uh", "ʊ"},
    {"uw", "u"}, {"ch", "ʧ"}, {"jh", "ʤ"}, {"dx", "T"}, {"el", "ᵊl"}};
bool is_vowel(const std::string& p) {
    return std::strchr("aeiou", p[0]) != nullptr && p != "el" && p != "em" && p != "en";
}

// Flite's lexicon merges primary and secondary stress. Pick one primary per word: late in
// "configuration" and "automatic", early in "backup" and "verify".
void choose_primary(std::vector<Phone>& phones, std::size_t begin) {
    std::vector<std::size_t> stressed;  // vowels
    std::size_t vowels_after = 0;
    for (std::size_t i = begin; i < phones.size(); ++i) {
        const bool vowel = is_vowel(phones[i].name) || phones[i].name == "el";
        if (!vowel) continue;
        ++vowels_after;
        if (phones[i].stressed) {
            stressed.push_back(i);
            vowels_after = 0;
        }
    }
    if (stressed.size() < 2) return;
    const std::string& last = phones[stressed.back()].name;
    const bool late = vowels_after > 0 || last == "iy";
    const std::size_t primary = late ? stressed.back() : stressed.front();
    for (auto i : stressed) phones[i].secondary = i != primary;
}

// Words the voices were trained to hear unstressed that Flite's word classes call content.
bool is_weak_word(const std::string& word) {
    static const std::set<std::string> kWeak = {
        "i", "me", "my", "you", "your", "he", "him", "his", "she", "her", "it", "its", "we", "us",
        "our", "they", "them", "their", "do", "does", "did", "have", "has", "had", "to", "than",
        "as", "so", "if", "there", "that", "this", "which", "been", "be", "am", "is", "are",
        "was", "were", "will", "would", "can", "could", "should", "from", "with", "for", "of"};
    return kWeak.count(word) != 0;
}

std::vector<Phone> read_phones(cst_utterance* u) {
    std::vector<Phone> out;
    for (const cst_item* w = relation_head(utt_relation(u, "Word")); w; w = item_next(w)) {
        const std::string word = item_feat_string(w, "name");
        const cst_item* structure = item_as(w, "SylStructure");
        int syllables = 0;
        for (const cst_item* s = item_daughter(structure); s; s = item_next(s)) ++syllables;
        // The voices were trained with short function words unstressed.
        const bool function = syllables == 1 && (std::strcmp(ffeature_string(w, "gpos"), "content") || is_weak_word(word));
        const bool letter = word == "ay" || (word.size() == 1 && word != "a" &&
                                             std::isalpha(static_cast<unsigned char>(word[0])));
        bool first = true;
        const std::size_t begin = out.size();
        for (const cst_item* s = item_daughter(structure); s; s = item_next(s)) {
            const bool stressed = !function && item_feat_present(s, "stress") &&
                                  !std::strcmp(item_feat_string(s, "stress"), "1");
            for (const cst_item* p = item_daughter(s); p; p = item_next(p)) {
                const std::string name = item_feat_string(p, "name");
                // Flite makes 's and n't separate words. Attach them to the word before.
                out.push_back({name, stressed, false, first && word[0] != '\'', "", false, letter,
                               letter && is_vowel(name) &&
                                   (syllables == 1 ||
                                    !std::strcmp(ffeature_string(s, "stress"), "1"))});
                first = false;
            }
        }
        if (first) continue;
        choose_primary(out, begin);
        const cst_item* token_word = item_as(w, "Token");
        if (item_next(token_word)) continue;  // punctuation belongs to the last word of a token
        const cst_item* token = item_parent(token_word);
        const std::string punc = item_feat_string(token, "punc");
        for (char c : punc) {
            if (std::strchr(".!?", c)) {
                out.back().punctuation = c;
                out.back().sentence_end = true;
                break;
            }
            if (std::strchr(",;:", c)) out.back().punctuation = c;
        }
    }
    return out;
}

// The normalizer spells abbreviations as separate letters: "ay P I". The voices were trained to
// hear one word with its main stress on the last letter: "ˌApˌiˈI".
void join_letters(std::vector<Phone>& phones) {
    for (std::size_t begin = 0; begin < phones.size();) {
        if (!phones[begin].letter || !phones[begin].first) {
            ++begin;
            continue;
        }
        std::vector<std::size_t> starts;
        std::size_t end = begin;
        while (end < phones.size() && phones[end].letter) {
            if (phones[end].first) starts.push_back(end);
            const bool pause = !phones[end].punctuation.empty();
            ++end;
            if (pause) break;
        }
        // "Can I QA this": a leading I is a word unless it begins a known abbreviation.
        if (starts.size() > 1 && phones[begin].name == "ay") {
            std::string rest;
            for (std::size_t i = starts[1]; i < end; ++i) rest += phones[i].name;
            if (rest != "diy" && rest != "piy" && rest != "diyiy" && rest != "eyehm") {
                begin = starts[1];
                continue;
            }
        }
        if (starts.size() > 1) {
            std::size_t last = begin;
            for (std::size_t i = begin; i < end; ++i) {
                if (i != begin) phones[i].first = false;
                if (!phones[i].letter_vowel) continue;
                phones[i].stressed = phones[i].secondary = true;
                last = i;
            }
            phones[last].secondary = false;
        }
        begin = end;
    }
}

std::string render(const std::vector<Phone>& phones, std::size_t begin, std::size_t end) {
    std::string out;
    auto vowel_at = [&](std::size_t i) {
        return i < end && (is_vowel(phones[i].name) || phones[i].name == "el");
    };
    for (std::size_t i = begin; i < end; ++i) {
        const Phone& p = phones[i];
        const std::string& n = p.name;
        const bool word_final = i + 1 == end || phones[i + 1].first;
        const std::string before = i > begin && !p.first ? phones[i - 1].name : "";
        const std::string after = word_final ? "" : phones[i + 1].name;
        const bool closes_word = !word_final && (i + 2 == end || phones[i + 2].first);
        const bool reduced = !p.stressed && (n == "ax" || n == "ih");
        static const std::set<std::string> kSibilants = {"s", "z", "sh", "zh", "ch", "jh"};
        if (p.first && i != begin) out += ' ';
        if (p.stressed && (is_vowel(n) || n == "el")) out += p.secondary ? "ˌ" : "ˈ";

        if (reduced && closes_word && ((after == "d" && (before == "t" || before == "d")) ||
                                       (after == "z" && kSibilants.count(before)))) {
            out += "ᵻ";  // "loaded", "voices"
        } else if (n == "ax" && after == "l" && !before.empty() && !vowel_at(i + 2)) {
            out += "ᵊ";  // "local"
        } else if (n == "er" || n == "axr") {
            out += p.stressed ? "ɜɹ" : "əɹ";
        } else if (after == "r" && (n == "iy" || n == "ih") && !p.letter) {
            out += "ɪ";
        } else if (n == "t" && !p.first && !p.letter && i > begin && vowel_at(i + 1) &&
                   !phones[i + 1].first && !phones[i + 1].stressed &&
                   (is_vowel(phones[i - 1].name) || phones[i - 1].name == "r") &&
                   !(phones[i + 1].name == "ax" && i + 2 < end && phones[i + 2].name == "n")) {
            out += "T";  // "better"
        } else {
            auto hit = kVowels.find(n);
            if (hit == kVowels.end()) hit = kConsonants.find(n);
            if (hit == kConsonants.end()) continue;  // pause or breath
            out += hit->second;
        }
        out += p.punctuation;
    }
    return out;
}

BoundaryTone tone_of(const std::string& punctuation) {
    if (punctuation == ".") return BoundaryTone::Declarative;
    if (punctuation == "?") return BoundaryTone::Question;
    if (punctuation == "!") return BoundaryTone::Exclamation;
    return punctuation.empty() ? BoundaryTone::Neutral : BoundaryTone::Continuation;
}

}  // namespace

Phonemizer::Phonemizer() {
    flite_init();
    // A Flite voice with a front end and no audio data.
    cst_voice* v = new_voice();
    usenglish_init(v);
    cst_lexicon* lex = cmu_lex_init();
    feat_set(v->features, "lexicon", lexicon_val(lex));
    voice_ = v;
}

Phonemizer::~Phonemizer() { delete_voice(static_cast<cst_voice*>(voice_)); }

std::vector<PhonemeSentence> Phonemizer::sentences(const std::string& text) const {
    const auto normalized = normalize_for_speech(text);
    const std::string& input = normalized.text.empty() ? text : normalized.text;
    cst_utterance* u = new_utterance();
    utt_init(u, static_cast<cst_voice*>(voice_));
    utt_set_input_text(u, input.c_str());
    u = utt_synth_text2segs(u);
    if (!u) throw std::runtime_error("Flite could not analyze the text.");
    cmu_lex_init()->postlex(u);
    auto phones = read_phones(u);
    delete_utterance(u);
    join_letters(phones);

    std::vector<PhonemeSentence> out;
    for (std::size_t begin = 0, i = 0; i < phones.size(); ++i) {
        if (!phones[i].sentence_end && i + 1 != phones.size()) continue;
        std::string s = render(phones, begin, i + 1);
        if (phones[i].punctuation.empty()) s += '.';
        out.push_back({std::move(s), tone_of(phones[i].punctuation)});
        begin = i + 1;
    }
    return out;
}

}  // namespace trv
