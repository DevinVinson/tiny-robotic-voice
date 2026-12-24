#include "phonemes.h"

#include "trv/text_normalizer.h"

#include <cctype>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>

extern "C" {
#include "flite.h"
void usenglish_init(cst_voice* v);
cst_lexicon* cmu_lex_init(void);
cst_utterance* utt_synth_text2segs(cst_utterance* u);  // not in the public header
}

namespace {

struct Phone {
    std::string name;
    bool stressed = false;    // syllable carries stress
    bool secondary = false;   // ... but not the main one in its word
    bool first = false;       // starts a word
    std::string punctuation;  // follows this phone
    bool sentence_end = false;
};

using Table = std::map<std::string, const char*>;

const Table kConsonants = {
    {"b", "b"}, {"d", "d"}, {"dh", "ð"}, {"f", "f"}, {"g", "ɡ"}, {"hh", "h"}, {"hv", "h"},
    {"k", "k"}, {"l", "l"}, {"m", "m"}, {"n", "n"}, {"nx", "n"}, {"ng", "ŋ"}, {"p", "p"},
    {"r", "ɹ"}, {"s", "s"}, {"sh", "ʃ"}, {"t", "t"}, {"th", "θ"}, {"v", "v"}, {"w", "w"},
    {"y", "j"}, {"z", "z"}, {"zh", "ʒ"}, {"em", "əm"}, {"en", "ən"}};
const Table kMisaki = {
    {"aa", "ɑ"}, {"ae", "æ"}, {"ah", "ʌ"}, {"ao", "ɔ"}, {"aw", "W"}, {"ax", "ə"}, {"ay", "I"},
    {"eh", "ɛ"}, {"ey", "A"}, {"ih", "ɪ"}, {"iy", "i"}, {"ow", "O"}, {"oy", "Y"}, {"uh", "ʊ"},
    {"uw", "u"}, {"ch", "ʧ"}, {"jh", "ʤ"}, {"dx", "T"}, {"el", "ᵊl"}};
const Table kGb = {
    {"aa", "ɒ"}, {"ae", "a"}, {"ah", "ʌ"}, {"ao", "ɔː"}, {"aw", "aʊ"}, {"ax", "ə"}, {"ay", "aɪ"},
    {"eh", "ɛ"}, {"ey", "eɪ"}, {"ih", "ɪ"}, {"iy", "iː"}, {"ow", "əʊ"}, {"oy", "ɔɪ"}, {"uh", "ʊ"},
    {"uw", "uː"}, {"ch", "tʃ"}, {"jh", "dʒ"}, {"dx", "t"}, {"el", "əl"}};
const Table kUs = {
    {"aa", "ɑː"}, {"ae", "æ"}, {"ah", "ʌ"}, {"ao", "ɔː"}, {"aw", "aʊ"}, {"ax", "ə"}, {"ay", "aɪ"},
    {"eh", "ɛ"}, {"ey", "eɪ"}, {"ih", "ɪ"}, {"iy", "iː"}, {"ow", "oʊ"}, {"oy", "ɔɪ"}, {"uh", "ʊ"},
    {"uw", "uː"}, {"ch", "tʃ"}, {"jh", "dʒ"}, {"dx", "ɾ"}, {"el", "əl"}};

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

// Words both target phonemizers leave unstressed that Flite's word classes call content.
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
        // Both target phonemizers leave short function words unstressed.
        const bool function = syllables == 1 && (std::strcmp(ffeature_string(w, "gpos"), "content") || is_weak_word(word));
        bool first = true;
        const std::size_t begin = out.size();
        for (const cst_item* s = item_daughter(structure); s; s = item_next(s)) {
            const bool stressed = !function && item_feat_present(s, "stress") &&
                                  !std::strcmp(item_feat_string(s, "stress"), "1");
            for (const cst_item* p = item_daughter(s); p; p = item_next(p)) {
                const std::string name = item_feat_string(p, "name");
                // Flite makes 's and n't separate words. Attach them to the word before.
                out.push_back({name, stressed, false, first && word[0] != '\'', "", false});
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

std::string render(const std::vector<Phone>& phones, std::size_t begin, std::size_t end,
                   Style style) {
    const Table& vowels = style == Style::Misaki ? kMisaki : style == Style::EspeakGb ? kGb : kUs;
    const bool misaki = style == Style::Misaki;
    std::string out;
    auto vowel_at = [&](std::size_t i) {
        return i < end && (is_vowel(phones[i].name) || phones[i].name == "el");
    };
    for (std::size_t i = begin; i < end; ++i) {
        const Phone& p = phones[i];
        const std::string& n = p.name;
        const bool vowel = is_vowel(n);
        const bool word_final = i + 1 == end || phones[i + 1].first;
        const bool r_next = !word_final && phones[i + 1].name == "r";
        // Would an r after this phone be heard in a non-rhotic accent?
        const bool r_linked = r_next && vowel_at(i + 2) && phones[i + 1].punctuation.empty();
        if (p.first && i != begin) out += ' ';
        if (p.stressed && (vowel || n == "el")) out += p.secondary ? "ˌ" : "ˈ";

        const std::string before = i > begin && !p.first ? phones[i - 1].name : "";
        const std::string after = word_final ? "" : phones[i + 1].name;
        const bool closes_word = !word_final && (i + 2 == end || phones[i + 2].first);
        const bool reduced = !p.stressed && (n == "ax" || n == "ih");
        static const std::set<std::string> kSibilants = {"s", "z", "sh", "zh", "ch", "jh"};

        std::string s;
        if (reduced && closes_word && ((after == "d" && (before == "t" || before == "d")) ||
                                       (after == "z" && kSibilants.count(before)))) {
            s = "ᵻ";  // "loaded", "voices"
        } else if (misaki && n == "ax" && after == "l" && !before.empty() && !vowel_at(i + 2)) {
            s = "ᵊ";  // "local"
        } else if (n == "er" || n == "axr") {
            const bool link = vowel_at(i + 1) && p.punctuation.empty();
            if (misaki) s = p.stressed ? "ɜɹ" : "əɹ";
            else if (style == Style::EspeakUs) s = p.stressed ? "ɜː" : "ɚ";
            else s = p.stressed ? "ɜː" : "ə";
            if (link && !misaki) s += "ɹ";
        } else if (style == Style::EspeakGb && vowel && r_next) {
            if (n == "aa") s = "ɑː";
            else if (n == "ao" || n == "ow" || n == "uh" || n == "uw") s = "ɔː";
            else if (n == "eh" || n == "ae" || n == "ey") s = r_linked && !phones[i + 2].first ? "ɛ" : "eə";
            else if (n == "ih" || n == "iy") s = "iə";
            else if (n == "ay") s = "aɪə";
            else if (n == "aw") s = "aʊə";
            else s = kGb.at(n);
        } else if (style == Style::EspeakGb && n == "r" && !vowel_at(i + 1)) {
            s = "";  // non-rhotic
        } else if (misaki && r_next && (n == "iy" || n == "ih")) {
            s = "ɪ";
        } else if (style != Style::Misaki && n == "iy" && !p.stressed) {
            s = "i";
        } else if (n == "t" && style != Style::EspeakGb && !p.first &&
                   i > begin && vowel_at(i + 1) && !phones[i + 1].first &&
                   !phones[i + 1].stressed &&
                   (is_vowel(phones[i - 1].name) || phones[i - 1].name == "r") &&
                   !(phones[i + 1].name == "ax" && i + 2 < end && phones[i + 2].name == "n")) {
            s = misaki ? "T" : "ɾ";
        } else {
            auto hit = vowels.find(n);
            if (hit == vowels.end()) {
                hit = kConsonants.find(n);
                if (hit == kConsonants.end()) continue;  // pause or breath
            }
            s = hit->second;
        }
        out += s;
        out += p.punctuation;
    }
    return out;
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

std::vector<std::string> Phonemizer::sentences(const std::string& text, Style style) const {
    const auto normalized = trv::normalize_for_speech(text);
    const std::string& input = normalized.text.empty() ? text : normalized.text;
    cst_utterance* u = new_utterance();
    utt_init(u, static_cast<cst_voice*>(voice_));
    utt_set_input_text(u, input.c_str());
    u = utt_synth_text2segs(u);
    if (!u) throw std::runtime_error("Flite could not analyze the text.");
    cmu_lex_init()->postlex(u);
    const auto phones = read_phones(u);
    delete_utterance(u);

    std::vector<std::string> out;
    for (std::size_t begin = 0, i = 0; i < phones.size(); ++i) {
        if (!phones[i].sentence_end && i + 1 != phones.size()) continue;
        std::string s = render(phones, begin, i + 1, style);
        if (phones[i].punctuation.empty()) s += '.';
        out.push_back(std::move(s));
        begin = i + 1;
    }
    return out;
}
