// Spike: one adapter, three neural voice formats, Flite's front end. Writes WAVs, never plays.
#include "phonemes.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <sys/resource.h>

namespace {
using Clock = std::chrono::steady_clock;
double ms_since(Clock::time_point t) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

// tokens.txt: "<utf8 character> <id>" per line. The character may itself be a space.
std::map<std::string, std::int64_t> read_tokens(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Cannot read " + path);
    std::map<std::string, std::int64_t> out;
    for (std::string line; std::getline(in, line);) {
        const auto cut = line.rfind(' ');
        if (cut == std::string::npos || cut == 0) continue;
        out[line.substr(0, cut)] = std::stoll(line.substr(cut + 1));
    }
    return out;
}

std::vector<std::string> characters(const std::string& s) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = s[i];
        const std::size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        out.push_back(s.substr(i, n));
        i += n;
    }
    return out;
}

class OnnxVoice {
public:
    OnnxVoice(const std::string& model, const std::string& tokens, int threads)
        : env_(ORT_LOGGING_LEVEL_WARNING, "trv-spike"), tokens_(read_tokens(tokens)) {
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(threads);
        options.SetInterOpNumThreads(1);
        // Do not burn a core between phrases.
        options.AddConfigEntry("session.intra_op.allow_spinning", "0");
        session_ = std::make_unique<Ort::Session>(env_, model.c_str(), options);
    }
    virtual ~OnnxVoice() = default;
    virtual int sample_rate() const = 0;
    virtual std::vector<float> speak(const std::string& phonemes, float speed) = 0;
    std::map<std::string, int> unknown;

protected:
    std::vector<std::int64_t> lookup(const std::string& phonemes) {
        std::vector<std::int64_t> ids;
        for (const auto& c : characters(phonemes)) {
            const auto hit = tokens_.find(c);
            if (hit == tokens_.end()) ++unknown[c];
            else ids.push_back(hit->second);
        }
        return ids;
    }
    template <typename T>
    Ort::Value tensor(std::vector<T>& data, std::vector<std::int64_t> shape) {
        return Ort::Value::CreateTensor<T>(memory_, data.data(), data.size(), shape.data(),
                                           shape.size());
    }
    Ort::Env env_;
    std::unique_ptr<Ort::Session> session_;
    Ort::MemoryInfo memory_ = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    std::map<std::string, std::int64_t> tokens_;
};

class KittenVoice final : public OnnxVoice {
public:
    KittenVoice(const std::string& dir, int threads)
        : OnnxVoice(dir + "/model.onnx", dir + "/tokens.txt", threads) {
        std::ifstream in(dir + "/style.f32", std::ios::binary);
        in.seekg(0, std::ios::end);
        style_.resize(static_cast<std::size_t>(in.tellg()) / sizeof(float));
        in.seekg(0);
        in.read(reinterpret_cast<char*>(style_.data()),
                static_cast<std::streamsize>(style_.size() * sizeof(float)));
        if (!in || style_.empty() || style_.size() % 256) throw std::runtime_error("Bad style.f32");
    }
    int sample_rate() const override { return 24000; }
    std::vector<float> speak(const std::string& phonemes, float speed) override {
        std::vector<std::int64_t> ids{0};
        for (auto id : lookup(phonemes)) ids.push_back(id);
        ids.push_back(10);
        ids.push_back(0);
        const std::size_t row = std::min(ids.size() - 1, style_.size() / 256 - 1);
        std::vector<float> style(style_.begin() + row * 256, style_.begin() + (row + 1) * 256);
        std::vector<float> rate{speed};
        const char* in[] = {"input_ids", "style", "speed"};
        std::vector<std::string> names;
        Ort::AllocatorWithDefaultOptions allocator;
        for (std::size_t i = 0; i < session_->GetOutputCount(); ++i)
            names.push_back(session_->GetOutputNameAllocated(i, allocator).get());
        const char* out[] = {names.at(0).c_str(), names.at(1).c_str()};
        std::vector<Ort::Value> values;
        values.push_back(tensor(ids, {1, static_cast<std::int64_t>(ids.size())}));
        values.push_back(tensor(style, {1, 256}));
        values.push_back(tensor(rate, {1}));
        auto result = session_->Run({}, in, values.data(), values.size(), out, 2);
        const float* x = result[0].GetTensorData<float>();
        std::size_t n = result[0].GetTensorTypeAndShapeInfo().GetElementCount();
        // Drop the padding token's audio, as the reference runtime does.
        const auto* d = result[1].GetTensorData<std::int64_t>();
        const std::size_t count = result[1].GetTensorTypeAndShapeInfo().GetElementCount();
        std::int64_t frames = 0;
        for (std::size_t i = 0; i < count; ++i) frames += d[i];
        const auto per_frame = std::max<std::int64_t>(1, std::llround(double(n) / double(frames)));
        const auto tail = static_cast<std::size_t>(std::max<std::int64_t>(0, d[count - 1] - 1) * per_frame);
        if (tail && tail + per_frame < n) n -= tail;
        return {x, x + n};
    }

private:
    std::vector<float> style_;
};

// Kokoro and the small models taught by it: phoneme ids between two pads, then optional inputs
// the graph asks for by name. style.f32 is Kokoro's voice pack, voice.txt Paradee's voice number.
class KokoroVoice final : public OnnxVoice {
public:
    KokoroVoice(const std::string& dir, int threads)
        : OnnxVoice(dir + "/model.onnx", dir + "/tokens.txt", threads) {
        Ort::AllocatorWithDefaultOptions allocator;
        for (std::size_t i = 0; i < session_->GetInputCount(); ++i)
            inputs_.push_back(session_->GetInputNameAllocated(i, allocator).get());
        output_ = session_->GetOutputNameAllocated(0, allocator).get();
        if (std::ifstream pack{dir + "/style.f32", std::ios::binary}) {
            for (float v; pack.read(reinterpret_cast<char*>(&v), sizeof v);) style_.push_back(v);
        }
        std::ifstream(dir + "/voice.txt") >> voice_;
    }
    int sample_rate() const override { return 24000; }
    std::vector<float> speak(const std::string& phonemes, float speed) override {
        std::vector<std::int64_t> ids{0};
        for (auto id : lookup(phonemes)) ids.push_back(id);
        const std::size_t row = ids.size() - 1;  // Kokoro indexes by phoneme count
        ids.push_back(0);
        std::vector<float> rate{speed}, style;
        std::vector<std::int64_t> number{voice_};
        std::vector<const char*> names;
        std::vector<Ort::Value> values;
        for (const auto& name : inputs_) {
            names.push_back(name.c_str());
            if (name == "input_ids") {
                values.push_back(tensor(ids, {1, static_cast<std::int64_t>(ids.size())}));
            } else if (name == "speed") {
                values.push_back(tensor(rate, {1}));
            } else if (name == "voice") {
                values.push_back(tensor(number, {1}));
            } else if (name == "style" && style_.size() >= 256) {
                const std::size_t at = std::min(row, style_.size() / 256 - 1) * 256;
                style.assign(style_.begin() + at, style_.begin() + at + 256);
                values.push_back(tensor(style, {1, 256}));
            } else {
                throw std::runtime_error("The model needs an input this adapter lacks: " + name);
            }
        }
        const char* out[] = {output_.c_str()};
        auto result = session_->Run({}, names.data(), values.data(), values.size(), out, 1);
        const float* x = result[0].GetTensorData<float>();
        return {x, x + result[0].GetTensorTypeAndShapeInfo().GetElementCount()};
    }

private:
    std::vector<std::string> inputs_;
    std::string output_;
    std::vector<float> style_;
    std::int64_t voice_ = 0;
};

class PiperVoice final : public OnnxVoice {
public:
    PiperVoice(const std::string& dir, int threads)
        : OnnxVoice(dir + "/model.onnx", dir + "/tokens.txt", threads) {}
    int sample_rate() const override { return 22050; }
    std::vector<float> speak(const std::string& text, float speed) override {
        std::string phonemes = text;
        // After "word." or "word!" Norman invents seconds of babble. Unpunctuated, it stops.
        if (phonemes.find(' ') == std::string::npos)
            while (!phonemes.empty() && std::string(".!?").find(phonemes.back()) != std::string::npos)
                phonemes.pop_back();
        std::vector<std::int64_t> ids{1, 0};  // ^ then a pad after every symbol
        for (auto id : lookup(phonemes)) {
            ids.push_back(id);
            ids.push_back(0);
        }
        ids.push_back(2);
        std::vector<std::int64_t> length{static_cast<std::int64_t>(ids.size())};
        std::vector<float> scales{noise_, 1.0f / speed, noise_w_};
        const char* in[] = {"input", "input_lengths", "scales"};
        const char* out[] = {"output"};
        std::vector<Ort::Value> values;
        values.push_back(tensor(ids, {1, static_cast<std::int64_t>(ids.size())}));
        values.push_back(tensor(length, {1}));
        values.push_back(tensor(scales, {3}));
        auto result = session_->Run({}, in, values.data(), values.size(), out, 1);
        const float* x = result[0].GetTensorData<float>();
        return {x, x + result[0].GetTensorTypeAndShapeInfo().GetElementCount()};
    }

private:
    static float env(const char* name, float fallback) {
        const char* v = std::getenv(name);
        return v ? std::stof(v) : fallback;
    }
    // Defaults are from the voice's config. Sound variation, then timing variation.
    float noise_ = env("SPIKE_NOISE", 0.667f);
    float noise_w_ = env("SPIKE_NOISE_W", 0.8f);
};

void write_wav(const std::string& path, const std::vector<float>& x, int rate) {
    std::ofstream out(path, std::ios::binary);
    auto u32 = [&](std::uint32_t v) { out.write(reinterpret_cast<char*>(&v), 4); };
    auto u16 = [&](std::uint16_t v) { out.write(reinterpret_cast<char*>(&v), 2); };
    const auto bytes = static_cast<std::uint32_t>(x.size() * 2);
    out << "RIFF"; u32(36 + bytes); out << "WAVEfmt "; u32(16); u16(1); u16(1);
    u32(rate); u32(rate * 2); u16(2); u16(16); out << "data"; u32(bytes);
    for (float v : x) u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(
        std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f))));
    if (!out) throw std::runtime_error("Cannot write " + path);
}

Style parse_style(const std::string& s) {
    if (s == "misaki") return Style::Misaki;
    if (s == "gb") return Style::EspeakGb;
    if (s == "us") return Style::EspeakUs;
    throw std::runtime_error("Style must be misaki, gb or us.");
}
}  // namespace

// spike phones <misaki|gb|us>                                  text lines -> phonemes
// spike speak <kitten|kokoro|piper> <dir> <style|raw> <out|-> <threads> <repeat>
//   raw reads phoneme lines instead of text, with | between sentences.
int main(int argc, char** argv) try {
    const auto process_start = Clock::now();
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "phones" && argc == 3) {
        Phonemizer front;
        const auto style = parse_style(argv[2]);
        for (std::string line; std::getline(std::cin, line);) {
            const auto s = front.sentences(line, style);
            for (std::size_t i = 0; i < s.size(); ++i) std::cout << (i ? "|" : "") << s[i];
            std::cout << '\n';
        }
        return 0;
    }
    if (mode != "speak" || argc != 8) {
        std::cerr << "See the usage comment in main.cpp.\n";
        return 2;
    }
    const std::string family = argv[2], dir = argv[3], style = argv[4], folder = argv[5];
    const int threads = std::stoi(argv[6]), repeat = std::stoi(argv[7]);
    std::unique_ptr<Phonemizer> front;
    if (style != "raw") front = std::make_unique<Phonemizer>();
    const double front_ms = ms_since(process_start);
    std::unique_ptr<OnnxVoice> voice;
    if (family == "kitten") voice = std::make_unique<KittenVoice>(dir, threads);
    else if (family == "piper") voice = std::make_unique<PiperVoice>(dir, threads);
    else if (family == "kokoro") voice = std::make_unique<KokoroVoice>(dir, threads);
    else throw std::runtime_error("Unknown voice family.");
    const double ready_ms = ms_since(process_start);

    std::vector<std::string> lines;
    for (std::string line; std::getline(std::cin, line);) lines.push_back(line);
    std::cout << "line,pass,front_ms,first_ms,total_ms,audio_s,rms,peak\n";
    for (int pass = 0; pass < repeat; ++pass) {
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const auto start = Clock::now();
            std::vector<std::string> parts;
            if (front) parts = front->sentences(lines[i], parse_style(style));
            else for (std::size_t at = 0; at <= lines[i].size();) {
                const auto cut = std::min(lines[i].find('|', at), lines[i].size());
                parts.push_back(lines[i].substr(at, cut - at));
                at = cut + 1;
            }
            const double front_line = ms_since(start);
            double first = 0;
            std::vector<float> audio;
            for (std::size_t k = 0; k < parts.size(); ++k) {
                auto x = voice->speak(parts[k], 1.0f);
                if (!k) first = ms_since(start);
                else audio.insert(audio.end(), voice->sample_rate() / 5, 0.0f);
                audio.insert(audio.end(), x.begin(), x.end());
            }
            const double total = ms_since(start);
            double sum = 0, peak = 0;
            for (float v : audio) {
                if (!std::isfinite(v)) throw std::runtime_error("Model returned non-finite audio.");
                sum += double(v) * v;
                peak = std::max(peak, std::fabs(double(v)));
            }
            if (audio.empty() || peak < 0.02) throw std::runtime_error("Model returned silence.");
            std::cout << i << ',' << pass << ',' << front_line << ',' << first << ',' << total << ','
                      << double(audio.size()) / voice->sample_rate() << ','
                      << std::sqrt(sum / audio.size()) << ',' << peak << '\n';
            if (!pass && folder != "-")
                write_wav(folder + "/" + std::to_string(i) + ".wav", audio, voice->sample_rate());
        }
    }
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    std::cerr << "front_end_ms " << front_ms << "\nready_ms " << ready_ms << "\npeak_mb "
              << usage.ru_maxrss / 1e6 << "\n";  // bytes on macOS
    for (const auto& [c, n] : voice->unknown) std::cerr << "unknown " << c << ' ' << n << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << '\n';
    return 1;
}
