#include "trv/text_normalizer.h"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace trv {
namespace {

bool is_ascii_alpha(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0;
}

bool is_ascii_alnum(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0;
}

bool is_ascii_lower(char c) {
    return std::islower(static_cast<unsigned char>(c)) != 0;
}

bool is_ascii_upper(char c) {
    return std::isupper(static_cast<unsigned char>(c)) != 0;
}

bool is_ascii_space(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

std::string to_lower_ascii(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (char c : input) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

bool matches_at(const std::string& text, std::size_t pos, std::string_view needle) {
    return pos + needle.size() <= text.size() &&
           std::string_view(text.data() + pos, needle.size()) == needle;
}

bool word_boundary_before(const std::string& text, std::size_t pos) {
    return pos == 0 || !is_ascii_alnum(text[pos - 1]);
}

bool word_boundary_after(const std::string& text, std::size_t end) {
    return end >= text.size() || !is_ascii_alnum(text[end]);
}

bool matches_word_ci(const std::string& text, std::size_t pos, std::string_view needle) {
    if (!word_boundary_before(text, pos) || pos + needle.size() > text.size()) {
        return false;
    }
    for (std::size_t i = 0; i < needle.size(); ++i) {
        const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(text[pos + i])));
        const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(needle[i])));
        if (a != b) {
            return false;
        }
    }
    return word_boundary_after(text, pos + needle.size());
}

std::string first_word_lower(const std::string& text) {
    std::size_t i = 0;
    while (i < text.size() && !is_ascii_alpha(text[i])) {
        ++i;
    }
    std::size_t start = i;
    while (i < text.size() && (is_ascii_alpha(text[i]) || text[i] == '\'')) {
        ++i;
    }
    return to_lower_ascii(std::string_view(text.data() + start, i - start));
}

std::string last_word_lower(const std::string& text) {
    std::size_t end = text.size();
    while (end > 0 && !is_ascii_alpha(text[end - 1])) {
        --end;
    }
    std::size_t start = end;
    while (start > 0 && (is_ascii_alpha(text[start - 1]) || text[start - 1] == '\'')) {
        --start;
    }
    return to_lower_ascii(std::string_view(text.data() + start, end - start));
}

bool is_wh_word(std::string_view word) {
    return word == "what" || word == "what's" || word == "where" || word == "where's" ||
           word == "when" || word == "when's" || word == "why" || word == "why's" ||
           word == "who" || word == "who's" || word == "whom" || word == "whose" ||
           word == "which" || word == "how" || word == "how's";
}

bool is_yes_no_opener(std::string_view word) {
    return word == "is" || word == "isn't" || word == "are" || word == "aren't" ||
           word == "am" || word == "was" || word == "wasn't" || word == "were" ||
           word == "weren't" || word == "do" || word == "don't" || word == "does" ||
           word == "doesn't" || word == "did" || word == "didn't" || word == "can" ||
           word == "can't" || word == "could" || word == "couldn't" || word == "will" ||
           word == "won't" || word == "would" || word == "wouldn't" || word == "should" ||
           word == "shouldn't" || word == "shall" || word == "have" || word == "haven't" ||
           word == "has" || word == "hasn't" || word == "had" || word == "hadn't" ||
           word == "may" || word == "might" || word == "want" || word == "need" ||
           word == "ready" || word == "right" || word == "okay" || word == "ok" ||
           word == "sure" || word == "any" || word == "anyone" || word == "anything";
}

bool is_question_tag(std::string_view word) {
    return word == "right" || word == "okay" || word == "ok" || word == "yes" ||
           word == "no" || word == "correct" || word == "yeah" || word == "huh";
}

BoundaryTone detect_boundary_tone(const std::string& text) {
    std::size_t i = text.size();
    while (i > 0) {
        const char c = text[i - 1];
        if (is_ascii_space(c) || c == '"' || c == '\'' || c == ')' || c == ']' ||
            c == '}' || c == '*' || c == '`' || c == '_') {
            --i;
            continue;
        }
        if (c == '?') return BoundaryTone::Question;
        if (c == '!') return BoundaryTone::Exclamation;
        if (c == '.') return BoundaryTone::Declarative;
        if (c == ',' || c == ';' || c == ':') return BoundaryTone::Continuation;
        break;
    }
    return BoundaryTone::Neutral;
}

std::string replace_utf8_and_markdown(const std::string& raw) {
    std::string out;
    out.reserve(raw.size() + 16);

    bool at_line_start = true;
    for (std::size_t i = 0; i < raw.size();) {
        const unsigned char b = static_cast<unsigned char>(raw[i]);

        // Handle common UTF-8 punctuation so Flite's ASCII tokenizer stays accurate.
        if (b == 0xE2 && i + 2 < raw.size()) {
            const unsigned char b1 = static_cast<unsigned char>(raw[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(raw[i + 2]);
            if (b1 == 0x80) {
                if (b2 == 0x98 || b2 == 0x99) {  // ‘ ’
                    out.push_back('\'');
                    at_line_start = false;
                    i += 3;
                    continue;
                }
                if (b2 == 0x9C || b2 == 0x9D) {  // “ ”
                    out.push_back('"');
                    at_line_start = false;
                    i += 3;
                    continue;
                }
                if (b2 == 0x93 || b2 == 0x94) {  // – —
                    out += ", ";
                    at_line_start = false;
                    i += 3;
                    continue;
                }
                if (b2 == 0xA6) {  // …
                    out += ", ";
                    at_line_start = false;
                    i += 3;
                    continue;
                }
                if (b2 == 0xA2) {  // • bullet
                    out.push_back(' ');
                    i += 3;
                    continue;
                }
            } else if (b1 == 0x86 && b2 == 0x92) {  // →
                out += " to ";
                at_line_start = false;
                i += 3;
                continue;
            }
        }
        if (b == 0xC2 && i + 1 < raw.size() &&
            static_cast<unsigned char>(raw[i + 1]) == 0xA0) {  // NBSP
            out.push_back(' ');
            i += 2;
            continue;
        }
        // Skip other multi-byte UTF-8 sequences cleanly so Flite never reads raw bytes.
        if (b >= 0x80) {
            std::size_t skip = 1;
            if ((b & 0xE0) == 0xC0) skip = 2;
            else if ((b & 0xF0) == 0xE0) skip = 3;
            else if ((b & 0xF8) == 0xF0) skip = 4;
            out.push_back(' ');
            i += std::min(skip, raw.size() - i);
            continue;
        }

        const char c = raw[i];
        if (c == '\n' || c == '\r') {
            if (!out.empty() && out.back() != ' ' && out.back() != '.' &&
                out.back() != '!' && out.back() != '?' && out.back() != ',' &&
                out.back() != ';' && out.back() != ':') {
                out.push_back(',');
            }
            out.push_back(' ');
            at_line_start = true;
            ++i;
            continue;
        }

        if (at_line_start) {
            if (c == ' ' || c == '\t') {
                ++i;
                continue;
            }
            // Strip markdown heading prefixes ("# ", "## ", ...) and list bullets ("- ", "* ").
            if (c == '#') {
                std::size_t j = i;
                while (j < raw.size() && raw[j] == '#') ++j;
                if (j < raw.size() && raw[j] == ' ') {
                    i = j + 1;
                    continue;
                }
            }
            if ((c == '-' || c == '*') && i + 1 < raw.size() && raw[i + 1] == ' ') {
                i += 2;
                continue;
            }
        }

        // Strip markdown emphasis/code delimiters without losing the words inside.
        if (c == '`' || c == '*') {
            ++i;
            continue;
        }
        if (c == '_' && i + 1 < raw.size() && raw[i + 1] == '_') {
            i += 2;
            continue;
        }

        // Convert ASCII ellipsis "..." or em-dash "--" to a brief comma pause.
        if (matches_at(raw, i, "...")) {
            out += ", ";
            at_line_start = false;
            i += 3;
            continue;
        }
        if (matches_at(raw, i, "--")) {
            out += ", ";
            at_line_start = false;
            i += 2;
            continue;
        }

        // Operator / arrow speech expansions common in AI agent updates.
        if (matches_at(raw, i, "->") || matches_at(raw, i, "=>")) {
            out += " to ";
            at_line_start = false;
            i += 2;
            continue;
        }
        if (matches_at(raw, i, "!=")) {
            out += " not equal to ";
            at_line_start = false;
            i += 2;
            continue;
        }
        if (matches_at(raw, i, ">=")) {
            out += " greater than or equal to ";
            at_line_start = false;
            i += 2;
            continue;
        }
        if (matches_at(raw, i, "<=")) {
            out += " less than or equal to ";
            at_line_start = false;
            i += 2;
            continue;
        }
        if (c == '&' && word_boundary_before(raw, i) && word_boundary_after(raw, i + 1)) {
            out += " and ";
            at_line_start = false;
            ++i;
            continue;
        }

        // Expand snake_case identifiers into speakable words.
        if (c == '_') {
            out.push_back(' ');
            at_line_start = false;
            ++i;
            continue;
        }

        out.push_back(c);
        if (!is_ascii_space(c)) {
            at_line_start = false;
        }
        ++i;
    }
    return out;
}

struct SpokenWord {
    std::string_view word;  // lowercase
    std::string_view spoken;
};

// Developer words Flite misreads: "API" as "oppy", "PR" as "Puerto Rico", "ID." as "Idaho".
// Only listed words change, so emphasis such as "DO NOT" is never spelled out. "IT" and "US"
// are left out because they are also ordinary words. "ay" keeps the letter A from becoming "uh".
constexpr SpokenWord kSpokenWords[] = {
    // Spelled out
    {"ai", "ay I"}, {"api", "ay P I"}, {"apis", "ay P I's"}, {"aws", "ay W S"},
    {"ci", "C I"}, {"cli", "C L I"}, {"ec2", "E C 2"}, {"eof", "E O F"}, {"eta", "E T ay"},
    {"iam", "I ay M"}, {"id", "I D"}, {"ide", "I D E"}, {"ids", "I D's"}, {"ip", "I P"},
    {"orm", "O R M"}, {"os", "O S"}, {"pii", "P I I"}, {"pr", "P R"}, {"prs", "P R's"},
    {"qa", "Q ay"}, {"seo", "S E O"}, {"sla", "S L ay"}, {"sre", "S R E"}, {"tui", "T U I"},
    {"ui", "U I"}, {"url", "U R L"}, {"urls", "U R L's"}, {"uuid", "U U I D"}, {"ux", "U X"},
    {"vscode", "V S Code"},
    // Said as words
    {"async", "ay sink"}, {"django", "jango"}, {"enum", "ee numb"}, {"env", "enve"},
    {"gui", "gooey"}, {"jpeg", "jay peg"}, {"json", "jason"}, {"kubectl", "cube control"},
    {"kubernetes", "koober netties"}, {"localhost", "local host"}, {"nginx", "engine X"},
    {"numpy", "num pie"}, {"postgres", "post gress"}, {"postgresql", "post gress"},
    {"pypi", "pie P I"}, {"pytest", "pie test"}, {"readme", "reed me"}, {"redis", "reddus"},
    {"saas", "sass"}, {"schema", "skeema"}, {"schemas", "skeemas"}, {"sqlite", "S Q lite"},
    {"src", "source"}, {"stderr", "standard error"}, {"stdin", "standard in"},
    {"stdout", "standard out"}, {"tmp", "temp"}, {"vite", "veet"},
};

// Returns the spoken form of a whole word, or an empty string to leave it alone.
std::string spoken_form(std::string_view word) {
    const std::string lower = to_lower_ascii(word);
    for (const auto& entry : kSpokenWords) {
        if (entry.word == lower) return std::string(entry.spoken);
    }
    // "CLIs", "UUIDs": a capitalized abbreviation with a lowercase plural.
    if (word.size() > 2 && word.back() == 's' && is_ascii_upper(word[word.size() - 2])) {
        for (const auto& entry : kSpokenWords) {
            if (entry.word == std::string_view(lower).substr(0, lower.size() - 1)) {
                return std::string(entry.spoken) + "'s";
            }
        }
    }
    return {};
}

// "40 ms" and "40ms". Flite says "miz".
std::string expand_milliseconds(const std::string& input, std::size_t start, std::size_t end) {
    const std::string_view word(input.data() + start, end - start);
    if (word.size() < 2 || word.substr(word.size() - 2) != "ms") return {};
    std::string digits(word.substr(0, word.size() - 2));
    if (digits.empty()) {
        std::size_t number_end = start;
        while (number_end > 0 && input[number_end - 1] == ' ') --number_end;
        std::size_t number_start = number_end;
        while (number_start > 0 && std::isdigit(static_cast<unsigned char>(input[number_start - 1]))) {
            --number_start;
        }
        if (number_start == number_end) return {};
        const bool one = number_end - number_start == 1 && input[number_start] == '1' &&
                         (number_start == 0 || input[number_start - 1] == ' ');
        return one ? "millisecond" : "milliseconds";
    }
    for (char c : digits) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return {};
    }
    const bool one = digits == "1" && (start == 0 || input[start - 1] == ' ');
    return digits + (one ? " millisecond" : " milliseconds");
}

std::string expand_identifiers_and_abbreviations(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 16);

    for (std::size_t i = 0; i < input.size();) {
        if (matches_word_ci(input, i, "e.g.")) {
            out += "for example,";
            i += 4;
            continue;
        }
        if (matches_word_ci(input, i, "i.e.")) {
            out += "that is,";
            i += 4;
            continue;
        }
        if (matches_word_ci(input, i, "etc.")) {
            out += "et cetera";
            i += 4;
            continue;
        }
        if (matches_word_ci(input, i, "vs.")) {
            out += "versus";
            i += 3;
            continue;
        }

        const char c = input[i];
        // Split camelCase boundaries (e.g., "streamingRuntime" -> "streaming Runtime").
        const bool camel = i > 0 && is_ascii_lower(input[i - 1]) && is_ascii_upper(c);
        if (camel) {
            out.push_back(' ');
        }
        if (is_ascii_alnum(c) && (camel || word_boundary_before(input, i))) {
            std::size_t word_end = i + 1;
            while (word_end < input.size() && is_ascii_alnum(input[word_end])) ++word_end;
            // Try the whole word first ("PostgreSQL"), then its first camelCase part ("apiKey").
            std::size_t part_end = i + 1;
            while (part_end < word_end &&
                   !(is_ascii_lower(input[part_end - 1]) && is_ascii_upper(input[part_end]))) {
                ++part_end;
            }
            std::string spoken = expand_milliseconds(input, i, word_end);
            std::size_t spoken_end = word_end;
            if (spoken.empty()) spoken = spoken_form({input.data() + i, word_end - i});
            if (spoken.empty() && part_end != word_end) {
                spoken = spoken_form({input.data() + i, part_end - i});
                spoken_end = part_end;
            }
            if (!spoken.empty()) {
                out += spoken;
                i = spoken_end;
                // The next camelCase part needs its own space when the case change is hidden.
                if (i < word_end && !is_ascii_lower(input[i - 1])) out.push_back(' ');
                continue;
            }
        }
        // Make spaced hyphens act as brief pauses instead of swallowed dashes.
        if (c == '-' && i > 0 && i + 1 < input.size() &&
            is_ascii_space(input[i - 1]) && is_ascii_space(input[i + 1])) {
            out.push_back(',');
            ++i;
            continue;
        }

        out.push_back(c);
        ++i;
    }
    return out;
}

std::string collapse_whitespace(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    bool last_space = true;
    for (char c : input) {
        if (is_ascii_space(c)) {
            if (!last_space) {
                out.push_back(' ');
                last_space = true;
            }
        } else {
            // Avoid space immediately before standard punctuation.
            if ((c == ',' || c == '.' || c == '!' || c == '?' || c == ';' || c == ':') &&
                !out.empty() && out.back() == ' ') {
                out.pop_back();
            }
            // Avoid doubled commas from em-dash/newline normalization.
            if (c == ',' && !out.empty() &&
                (out.back() == ',' || out.back() == '.' || out.back() == '!' ||
                 out.back() == '?' || out.back() == ';' || out.back() == ':')) {
                continue;
            }
            out.push_back(c);
            last_space = false;
        }
    }
    while (!out.empty() && is_ascii_space(out.back())) {
        out.pop_back();
    }
    return out;
}

}  // namespace

NormalizedSpeech normalize_for_speech(const std::string& raw_text) {
    NormalizedSpeech result;
    const std::string cleaned = replace_utf8_and_markdown(raw_text);
    const std::string expanded = expand_identifiers_and_abbreviations(cleaned);
    result.text = collapse_whitespace(expanded);
    result.boundary = detect_boundary_tone(result.text);

    if (result.boundary == BoundaryTone::Question) {
        const std::string first = first_word_lower(result.text);
        const std::string last = last_word_lower(result.text);
        if (is_wh_word(first)) {
            result.is_wh_question = true;
        } else if (is_yes_no_opener(first) || is_question_tag(last)) {
            result.is_yes_no_question = true;
        } else {
            // Declarative questions like "Ready to deploy?" or "Still running?" rise smoothly.
            result.is_yes_no_question = true;
        }
    }

    return result;
}

}  // namespace trv
