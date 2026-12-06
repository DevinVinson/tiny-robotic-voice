#include "trv/chunker.h"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace trv {
namespace {

bool ascii_space(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

bool is_non_sentence_period(const std::string& text, std::size_t dot_index) {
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

std::size_t include_following_space(const std::string& text, std::size_t end) {
    while (end < text.size() && ascii_space(text[end])) {
        ++end;
    }
    return end;
}

}  // namespace

bool PhraseChunker::has_speakable_text(const std::string& text) {
    return std::any_of(text.begin(), text.end(), [](char c) { return !ascii_space(c); });
}

std::size_t PhraseChunker::next_chunk_bytes(const std::string& buffer, bool force) {
    if (buffer.empty()) {
        return 0;
    }

    // Strong sentence boundaries are committed as soon as the phrase is useful.
    for (std::size_t i = kMinimumChunk - 1; i < buffer.size(); ++i) {
        const char c = buffer[i];
        if ((c == '.' || c == '!' || c == '?') &&
            (c != '.' || !is_non_sentence_period(buffer, i)) &&
            (i + 1 == buffer.size() || ascii_space(buffer[i + 1]))) {
            return include_following_space(buffer, i + 1);
        }
    }

    const auto newline = buffer.find('\n');
    if (newline != std::string::npos && newline + 1 >= kMinimumChunk) {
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
        return kHardMaximum;
    }

    return force ? buffer.size() : 0;
}

}  // namespace trv
