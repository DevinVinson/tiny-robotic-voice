#include "onnx_voice.h"

#include <onnxruntime_c_api.h>

#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace trv {
namespace {

constexpr std::size_t kStyleWidth = 256;
constexpr std::size_t kStyleRows = 510;
// eleanor.npy is stored uncompressed, first in the pinned voices.npz.
constexpr std::streamoff kEleanorOffset = 189;

// All families share Kokoro's symbol numbers. These are the symbols the phonemizer can produce.
struct Symbol {
    std::string_view text;
    std::int64_t id;
};
constexpr Symbol kSymbols[] = {
    {"ˈ", 156}, {"ˌ", 157}, {"ɑ", 69}, {"æ", 72}, {"ʌ", 138}, {"ɔ", 76}, {"W", 39}, {"ə", 83},
    {"I", 25}, {"ɛ", 86}, {"A", 24}, {"ɪ", 102}, {"i", 51}, {"O", 31}, {"Y", 41}, {"ʊ", 135},
    {"u", 63}, {"ʧ", 133}, {"ʤ", 82}, {"T", 36}, {"ᵊ", 42}, {"ᵻ", 177}, {"ɹ", 123}, {"ɡ", 92},
    {"ŋ", 112}, {"ð", 81}, {"θ", 119}, {"ʃ", 131}, {"ʒ", 147}, {"ɜ", 87}, {"j", 52}, {"b", 44},
    {"d", 46}, {"f", 48}, {"h", 50}, {"k", 53}, {"l", 54}, {"m", 55}, {"n", 56}, {"p", 58},
    {"s", 61}, {"t", 62}, {"v", 64}, {"w", 65}, {"z", 68}, {" ", 16}, {",", 3}, {".", 4},
    {"!", 5}, {"?", 6}, {";", 1}, {":", 2}};

std::vector<std::int64_t> symbol_ids(std::string_view phonemes) {
    std::vector<std::int64_t> ids;
    while (!phonemes.empty()) {
        const auto lead = static_cast<unsigned char>(phonemes[0]);
        const std::size_t size = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
        const auto text = phonemes.substr(0, size);
        phonemes.remove_prefix(text.size());
        for (const auto& symbol : kSymbols) {
            if (symbol.text == text) {
                ids.push_back(symbol.id);
                break;
            }
        }
    }
    return ids;
}

const OrtApi& open_runtime() {
    // Kept open for the life of the process.
    void* library = dlopen(runtime_library().c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        const char* reason = dlerror();
        throw std::runtime_error(std::string("The speech runtime could not be opened: ") +
                                 (reason ? reason : "unknown error"));
    }
    const auto base = reinterpret_cast<const OrtApiBase* (*)()>(dlsym(library, "OrtGetApiBase"));
    const OrtApi* api = base ? base()->GetApi(ORT_API_VERSION) : nullptr;
    if (!api) throw std::runtime_error("The speech runtime is the wrong version.");
    return *api;
}

class OrtVoice final : public OnnxVoice {
public:
    explicit OrtVoice(const NeuralVoice& voice)
        : ort_(open_runtime()), env_(nullptr, ort_.ReleaseEnv),
          memory_(nullptr, ort_.ReleaseMemoryInfo), session_(nullptr, ort_.ReleaseSession),
          family_(voice.family) {
        const auto folder = voice_folder(voice);
        if (family_ == VoiceFamily::Kitten) load_style(folder / "voices.npz");

        OrtEnv* env = nullptr;
        check(ort_.CreateEnv(ORT_LOGGING_LEVEL_ERROR, "trv", &env));
        env_.reset(env);
        OrtSessionOptions* made = nullptr;
        check(ort_.CreateSessionOptions(&made));
        const Handle<OrtSessionOptions> options(made, ort_.ReleaseSessionOptions);
        check(ort_.SetIntraOpNumThreads(made, 2));
        check(ort_.SetInterOpNumThreads(made, 1));
        // Do not burn a core between phrases.
        check(ort_.AddSessionConfigEntry(made, "session.intra_op.allow_spinning", "0"));
        OrtSession* session = nullptr;
        check(ort_.CreateSession(env, (folder / "model.onnx").c_str(), made, &session));
        session_.reset(session);
        OrtMemoryInfo* memory = nullptr;
        check(ort_.CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memory));
        memory_.reset(memory);

        OrtAllocator* allocator = nullptr;
        check(ort_.GetAllocatorWithDefaultOptions(&allocator));
        for (std::size_t i = 0; i < output_count(); ++i) {
            char* name = nullptr;
            check(ort_.SessionGetOutputName(session, i, allocator, &name));
            outputs_.emplace_back(name);
            ort_.ReleaseStatus(ort_.AllocatorFree(allocator, name));
        }
    }

    std::vector<float> speak(const std::string& phonemes, float speed) override {
        const bool kitten = family_ == VoiceFamily::Kitten;
        std::vector<std::int64_t> ids{0};
        for (auto id : symbol_ids(phonemes)) ids.push_back(id);
        if (kitten) ids.push_back(10);
        ids.push_back(0);
        const std::array<std::int64_t, 2> ids_shape{1, static_cast<std::int64_t>(ids.size())};
        const std::array<std::int64_t, 2> style_shape{1, static_cast<std::int64_t>(kStyleWidth)};
        const std::array<std::int64_t, 1> speed_shape{1};

        std::vector<const char*> names{"input_ids", "speed"};
        std::vector<Handle<OrtValue>> inputs;
        inputs.push_back(tensor(ids.data(), ids.size() * sizeof(ids[0]), ids_shape.data(), 2,
                                ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64));
        inputs.push_back(tensor(&speed, sizeof speed, speed_shape.data(), 1,
                                ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT));
        if (kitten) {
            const std::size_t row = std::min(ids.size() - 1, kStyleRows - 1);
            names.push_back("style");
            inputs.push_back(tensor(style_.data() + row * kStyleWidth, kStyleWidth * sizeof(float),
                                    style_shape.data(), 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT));
        }
        std::int64_t speaker = 0;  // Paradee holds several voices. Heart is the first.
        if (family_ == VoiceFamily::Paradee) {
            names.push_back("voice");
            inputs.push_back(tensor(&speaker, sizeof speaker, speed_shape.data(), 1,
                                    ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64));
        }
        std::vector<const OrtValue*> values;
        for (const auto& input : inputs) values.push_back(input.get());
        const std::size_t wanted = kitten ? 2 : 1;
        std::vector<const char*> output_names;
        for (std::size_t i = 0; i < wanted; ++i) output_names.push_back(outputs_.at(i).c_str());
        std::vector<OrtValue*> raw(wanted, nullptr);
        check(ort_.Run(session_.get(), nullptr, names.data(), values.data(), values.size(),
                       output_names.data(), wanted, raw.data()));
        std::vector<Handle<OrtValue>> results;
        for (auto* value : raw) results.emplace_back(value, ort_.ReleaseValue);

        void* data = nullptr;
        check(ort_.GetTensorMutableData(raw[0], &data));
        const auto* samples = static_cast<const float*>(data);
        std::size_t count = element_count(raw[0]);
        if (kitten) count -= std::min(count, padding_samples(raw[1], count));
        // Kitten opens every clip with a click under 10 ms long, then a third of a second of
        // silence. The click would stop that silence from being trimmed.
        const std::size_t click = kitten ? std::min<std::size_t>(count, kNeuralSampleRate / 100) : 0;
        std::vector<float> audio(samples + click, samples + count);
        if (audio.empty() || !std::all_of(audio.begin(), audio.end(),
                                          [](float x) { return std::isfinite(x); })) {
            throw std::runtime_error("The neural voice produced invalid audio.");
        }
        return audio;
    }

private:
    template <typename T>
    using Handle = std::unique_ptr<T, void(ORT_API_CALL*)(T*)>;

    void check(OrtStatus* status) const {
        if (!status) return;
        const std::string message = ort_.GetErrorMessage(status);
        ort_.ReleaseStatus(status);
        throw std::runtime_error("The neural voice failed: " + message);
    }

    std::size_t output_count() const {
        std::size_t count = 0;
        check(ort_.SessionGetOutputCount(session_.get(), &count));
        return count;
    }

    Handle<OrtValue> tensor(void* data, std::size_t bytes, const std::int64_t* shape,
                            std::size_t dimensions, ONNXTensorElementDataType type) const {
        OrtValue* value = nullptr;
        check(ort_.CreateTensorWithDataAsOrtValue(memory_.get(), data, bytes, shape, dimensions,
                                                  type, &value));
        return {value, ort_.ReleaseValue};
    }

    std::size_t element_count(const OrtValue* value) const {
        OrtTensorTypeAndShapeInfo* info = nullptr;
        check(ort_.GetTensorTypeAndShape(value, &info));
        const Handle<OrtTensorTypeAndShapeInfo> owner(info, ort_.ReleaseTensorTypeAndShapeInfo);
        std::size_t count = 0;
        check(ort_.GetTensorShapeElementCount(info, &count));
        return count;
    }

    // Kitten voices the closing pad. Its reference runtime cuts that sound off.
    std::size_t padding_samples(OrtValue* value, std::size_t samples) const {
        void* data = nullptr;
        check(ort_.GetTensorMutableData(value, &data));
        const auto* durations = static_cast<const std::int64_t*>(data);
        const std::size_t count = element_count(value);
        std::int64_t frames = 0;
        for (std::size_t i = 0; i < count; ++i) frames += durations[i];
        if (frames <= 0 || durations[count - 1] <= 1) return 0;
        const auto per_frame = static_cast<std::size_t>(
            std::max(1.0, std::round(static_cast<double>(samples) / static_cast<double>(frames))));
        const auto tail = static_cast<std::size_t>(durations[count - 1] - 1) * per_frame;
        return tail + per_frame < samples ? tail : 0;
    }

    void load_style(const std::filesystem::path& path) {
        style_.resize(kStyleRows * kStyleWidth);
        std::ifstream file(path, std::ios::binary);
        file.seekg(kEleanorOffset);
        file.read(reinterpret_cast<char*>(style_.data()),
                  static_cast<std::streamsize>(style_.size() * sizeof(float)));
        if (!file) throw std::runtime_error("The voice file voices.npz is incomplete.");
    }

    const OrtApi& ort_;
    Handle<OrtEnv> env_;
    Handle<OrtMemoryInfo> memory_;
    Handle<OrtSession> session_;
    VoiceFamily family_;
    std::vector<std::string> outputs_;
    std::vector<float> style_;
};

}  // namespace

std::unique_ptr<OnnxVoice> load_onnx_voice(const NeuralVoice& voice) {
    try {
        return std::make_unique<OrtVoice>(voice);
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string(error.what()) + " To repair it, run: trv voices install " +
                                 voice.id);
    }
}

}  // namespace trv
