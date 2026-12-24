#pragma once

#include "trv/voice_catalog.h"

#include <filesystem>
#include <iosfwd>
#include <string>

namespace trv {

[[nodiscard]] std::string sha256_file(const std::filesystem::path& path);

// Downloads a voice, and the shared runtime if it is missing, with the system's curl and tar.
// Nothing appears in the voice folder until its size and checksum match.
bool install_voice(const NeuralVoice& voice, std::ostream& progress, std::string& error);

}  // namespace trv
