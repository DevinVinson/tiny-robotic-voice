#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace trv {

struct DownloadFile {
    const char* name;  // file name once installed
    const char* url;   // pinned to one revision
    std::size_t bytes;
    const char* sha256;
};

enum class VoiceFamily { Kitten, Mesm, Paradee };

// A neural voice that `trv voices install` can add. Every file is pinned by checksum.
struct NeuralVoice {
    const char* id;
    const char* name;
    const char* description;
    const char* gender;
    const char* accent;
    const char* license;
    const char* source;
    VoiceFamily family;
    std::vector<DownloadFile> files;

    [[nodiscard]] std::size_t download_bytes() const;
};

// ONNX Runtime, shared by every neural voice and downloaded once.
struct RuntimeDownload {
    DownloadFile archive;
    const char* library;  // file name inside the archive's lib folder
};

[[nodiscard]] const std::vector<NeuralVoice>& neural_voices();
[[nodiscard]] const NeuralVoice* find_neural_voice(std::string_view id);
// Null when this platform has no pinned runtime.
[[nodiscard]] const RuntimeDownload* runtime_download();

// $TRV_HOME, or ~/.local/share/trv. Empty when neither it nor HOME is set.
[[nodiscard]] std::filesystem::path voice_home();
[[nodiscard]] std::filesystem::path voice_folder(const NeuralVoice& voice);
[[nodiscard]] std::filesystem::path runtime_library();
// Written beside the library when it is installed: its size and SHA-256.
[[nodiscard]] std::filesystem::path runtime_receipt();
// Quick checks that every file exists at its expected size. `trv voices install` also compares
// checksums, and replaces anything damaged.
[[nodiscard]] bool runtime_installed();
[[nodiscard]] bool voice_installed(const NeuralVoice& voice);

}  // namespace trv
