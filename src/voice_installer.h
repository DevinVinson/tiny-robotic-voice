#pragma once

#include "trv/voice_catalog.h"

#include <filesystem>
#include <iosfwd>
#include <string>

namespace trv {

[[nodiscard]] std::string sha256_file(const std::filesystem::path& path);

// Makes sure a voice and the shared runtime are present and undamaged. Whatever is missing or
// fails its checksum is downloaded with the system's curl and tar, and nothing appears in the
// voice folder until its checksum matches. One install runs at a time; others wait for it.
bool install_voice(const NeuralVoice& voice, std::ostream& progress, std::string& error);

}  // namespace trv
