#pragma once

#include <cstddef>
#include <string_view>

namespace trv {

class PhraseChunker {
public:
    static constexpr std::size_t kMinimumChunk = 24;
    static constexpr std::size_t kPreferredChunk = 100;
    static constexpr std::size_t kHardMaximum = 180;

    [[nodiscard]] static bool valid_utf8(std::string_view text);

    // Returns the number of bytes forming the next phrase, or zero when more
    // producer input should be collected. Force flushes one bounded prefix at a time.
    // Inputs must be valid UTF-8.
    [[nodiscard]] static std::size_t next_chunk_bytes(std::string_view buffer,
                                                      bool force);
    [[nodiscard]] static bool has_speakable_text(std::string_view text);
};

}  // namespace trv
