#include "trv/voice_catalog.h"

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <system_error>

namespace trv {
namespace {

#define TRV_KITTEN_PICO \
    "https://huggingface.co/KittenML/kitten-tts-2-pico/resolve/" \
    "a5632deac7d92f6178db814d933eba746a97f2dc/"
#define TRV_MESM \
    "https://huggingface.co/mesmertech/mesm-tts/resolve/40a3b2aa25ac9f1eea64b7ecb1da39891590820e/"
#define TRV_PARADEE \
    "https://huggingface.co/sahilmahendrakar/Paradee-8M-v1.3/resolve/" \
    "b569f5efb789af5ba643a44af348427242ceb784/"
#define TRV_ORT "https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/"

bool has_file(const std::filesystem::path& path, std::uintmax_t bytes) {
    std::error_code error;
    return bytes > 0 && std::filesystem::is_regular_file(path, error) &&
           std::filesystem::file_size(path, error) == bytes && !error;
}

}  // namespace

std::size_t NeuralVoice::download_bytes() const {
    std::size_t total = 0;
    for (const auto& file : files) total += file.bytes;
    return total;
}

const std::vector<NeuralVoice>& neural_voices() {
    static const std::vector<NeuralVoice> voices = {
        {"eleanor", "Eleanor (Kitten TTS 2 Pico)", "Natural and expressive. The best-liked voice.",
         "female", "en-US", "Apache-2.0", "https://huggingface.co/KittenML/kitten-tts-2-pico",
         VoiceFamily::Kitten,
         {{"model.onnx", TRV_KITTEN_PICO "kitten_tts_2_pico_en.onnx", 7953526,
           "1968e082b71154a1e0e64ebea01d659b75683729b23869d021e183364dcd338a"},
          {"voices.npz", TRV_KITTEN_PICO "voices_en.npz", 2089952,
           "48496124eef320b70ccf741d871e401889597d5e14e15e6b2116bdc6100f1a0c"}}},
        {"heart", "Heart (mesm-tts)", "Natural. The smallest and quickest neural voice.",
         "female", "en-US", "Apache-2.0", "https://huggingface.co/mesmertech/mesm-tts",
         VoiceFamily::Mesm,
         {{"model.onnx", TRV_MESM "onnx/heart/v2f_lite.onnx", 2642629,
           "35a9dd81e2ac0d52e14786a35935f6e4183dc9dd3b63b168831be2eefba5121d"}}},
        {"paradee-heart", "Heart (Paradee 8M)", "Natural and quick. Modeled on Kokoro's Heart.",
         "female", "en-US", "Apache-2.0", "https://huggingface.co/sahilmahendrakar/Paradee-8M-v1.3",
         VoiceFamily::Paradee,
         {{"model.onnx", TRV_PARADEE "onnx/paradee_int8.onnx", 8462503,
           "f68ed87562d040693dd0dd34e99c11b35ca24294e2149b840503bd1f25a2199f"}}},
    };
    return voices;
}

const NeuralVoice* find_neural_voice(std::string_view id) {
    for (const auto& voice : neural_voices()) {
        if (id == voice.id) return &voice;
    }
    return nullptr;
}

const RuntimeDownload* runtime_download() {
#if defined(__APPLE__) && defined(__aarch64__)
    static const RuntimeDownload runtime = {
        {"runtime.tgz", TRV_ORT "onnxruntime-osx-arm64-1.32.0.tgz", 38721388,
         "8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043"},
        "libonnxruntime.1.32.0.dylib"};
    return &runtime;
#elif defined(__linux__) && defined(__x86_64__)
    static const RuntimeDownload runtime = {
        {"runtime.tgz", TRV_ORT "onnxruntime-linux-x64-1.32.0.tgz", 13425244,
         "bb169b7e374731730d2ae406fb39de7be4b315f413a9132efe896261c31bb503"},
        "libonnxruntime.so.1.32.0"};
    return &runtime;
#elif defined(__linux__) && defined(__aarch64__)
    static const RuntimeDownload runtime = {
        {"runtime.tgz", TRV_ORT "onnxruntime-linux-aarch64-1.32.0.tgz", 11167120,
         "81a46251dd90da4122f4b9ceb4433f836fbc79ee1eddffca7c09033af81a1939"},
        "libonnxruntime.so.1.32.0"};
    return &runtime;
#else
    return nullptr;
#endif
}

std::filesystem::path voice_home() {
    if (const char* home = std::getenv("TRV_HOME"); home && *home) return home;
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".local" / "share" / "trv";
    }
    return {};
}

// The checksum in the name keeps a later release from loading an older download.
std::filesystem::path voice_folder(const NeuralVoice& voice) {
    return voice_home() / "voices" /
           (std::string(voice.id) + "-" + std::string(voice.files.front().sha256, 8));
}

std::filesystem::path runtime_library() {
    const auto* runtime = runtime_download();
    if (!runtime) return {};
    return voice_home() / "runtime" / std::string(runtime->archive.sha256, 8) / runtime->library;
}

std::filesystem::path runtime_receipt() { return runtime_library().parent_path() / "receipt"; }

bool runtime_installed() {
    if (!runtime_download() || voice_home().empty()) return false;
    std::uintmax_t bytes = 0;
    std::ifstream(runtime_receipt()) >> bytes;
    return has_file(runtime_library(), bytes);
}

bool voice_installed(const NeuralVoice& voice) {
    if (!runtime_installed()) return false;
    for (const auto& file : voice.files) {
        if (!has_file(voice_folder(voice) / file.name, file.bytes)) return false;
    }
    return true;
}

}  // namespace trv
