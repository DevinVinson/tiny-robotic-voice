#include "trv/chunker.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace trv {
namespace {

bool ascii_space(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

bool is_non_sentence_period(std::string_view text, std::size_t dot_index) {
    // Decimal numbers like 3.14 or v1.2
    if (dot_index > 0 && dot_index + 1 < text.size() &&
        std::isdigit(static_cast<unsigned char>(text[dot_index - 1])) &&
        std::isdigit(static_cast<unsigned char>(text[dot_index + 1]))) {
        return true;
    }
    // Ellipsis "..."
    if ((dot_index + 1 < text.size() && text[dot_index + 1] == '.') ||
        (dot_index > 0 && text[dot_index - 1] == '.')) {
        return true;
    }
    std::size_t start = dot_index;
    while (start > 0 &&
           (std::isalpha(static_cast<unsigned char>(text[start - 1])) || text[start - 1] == '.')) {
        --start;
    }
    std::string token;
    token.reserve(dot_index - start);
    for (std::size_t i = start; i < dot_index; ++i) {
        token.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(text[i]))));
    }
    return token == "mr" || token == "mrs" || token == "ms" || token == "dr" ||
           token == "prof" || token == "sr" || token == "jr" || token == "st" ||
           token == "vs" || token == "etc" || token == "e.g" || token == "i.e" ||
           token == "u.s" || token == "fig" || token == "no" || token == "inc" ||
           token == "ltd";
}

std::size_t include_following_space(std::string_view text, std::size_t end) {
    while (end < PhraseChunker::kHardMaximum && end < text.size() && ascii_space(text[end])) {
        ++end;
    }
    return end;
}

}  // namespace

bool PhraseChunker::valid_utf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i++]);
        if (lead < 0x80) {
            continue;
        }
        if (lead < 0xc2 || lead > 0xf4) {
            return false;
        }
        const std::size_t trailing = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
        if (text.size() - i < trailing) {
            return false;
        }
        // Exclude overlong encodings, surrogates and values beyond U+10FFFF.
        const auto second = static_cast<unsigned char>(text[i]);
        if ((lead == 0xe0 && second < 0xa0) || (lead == 0xed && second >= 0xa0) ||
            (lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second >= 0x90)) {
            return false;
        }
        for (std::size_t j = 0; j < trailing; ++j) {
            if ((text[i++] & 0xc0) != 0x80) {
                return false;
            }
        }
    }
    return true;
}

bool PhraseChunker::has_speakable_text(std::string_view text) {
    return std::any_of(text.begin(), text.end(), [](char c) { return !ascii_space(c); });
}

std::size_t PhraseChunker::next_chunk_bytes(std::string_view buffer, bool force) {
    if (buffer.empty()) {
        return 0;
    }

    const auto bounded = buffer.substr(0, kHardMaximum);
    // Short acknowledgements such as "Done!" need no minimum length.
    // A trailing digit and period may still grow into a decimal or version.
    for (std::size_t i = 0; i < bounded.size(); ++i) {
        const char c = buffer[i];
        if (i + 1 < kMinimumChunk &&
            (c == '.' || i == 0 || !std::isalnum(static_cast<unsigned char>(buffer[i - 1])))) {
            continue;
        }
        if (!force && c == '.' && i + 1 == buffer.size() && i > 0 &&
            std::isdigit(static_cast<unsigned char>(buffer[i - 1]))) {
            continue;
        }
        if ((c == '.' || c == '!' || c == '?') &&
            (c != '.' || !is_non_sentence_period(buffer, i)) &&
            (i + 1 == buffer.size() || ascii_space(buffer[i + 1]))) {
            return include_following_space(buffer, i + 1);
        }
    }

    const auto newline = bounded.find('\n');
    if (newline != std::string_view::npos && newline + 1 >= kMinimumChunk) {
        return newline + 1;
    }

    if (buffer.size() >= kPreferredChunk) {
        const std::size_t limit = std::min(buffer.size(), kPreferredChunk);
        for (std::size_t i = limit; i-- > kMinimumChunk;) {
            if (buffer[i] == ',' || buffer[i] == ';' || buffer[i] == ':') {
                return include_following_space(buffer, i + 1);
            }
        }
        for (std::size_t i = limit; i-- > kMinimumChunk;) {
            if (ascii_space(buffer[i])) {
                return include_following_space(buffer, i + 1);
            }
        }
    }

    if (buffer.size() >= kHardMaximum) {
        for (std::size_t i = kHardMaximum; i-- > kMinimumChunk;) {
            if (ascii_space(buffer[i])) {
                return include_following_space(buffer, i + 1);
            }
        }
        auto end = kHardMaximum;
        while (end > 0 && end < buffer.size() && (buffer[end] & 0xc0) == 0x80) {
            --end;
        }
        return end;
    }

    return force ? buffer.size() : 0;
}

}  // namespace trv
