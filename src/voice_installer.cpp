#include "voice_installer.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <ostream>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace trv {
namespace {

namespace fs = std::filesystem;

class Sha256 {
public:
    void add(const unsigned char* data, std::size_t size) {
        bytes_ += size;
        while (size) {
            const std::size_t count = std::min(size, block_.size() - used_);
            std::memcpy(block_.data() + used_, data, count);
            used_ += count;
            data += count;
            size -= count;
            if (used_ == block_.size()) transform();
        }
    }

    std::string finish() {
        const std::uint64_t bits = bytes_ * 8;
        const unsigned char end = 0x80, zero = 0;
        add(&end, 1);
        while (used_ != 56) add(&zero, 1);
        for (int shift = 56; shift >= 0; shift -= 8) {
            const auto byte = static_cast<unsigned char>(bits >> shift);
            add(&byte, 1);
        }
        std::string hex;
        for (auto word : state_) {
            char text[9];
            std::snprintf(text, sizeof text, "%08x", static_cast<unsigned>(word));
            hex += text;
        }
        return hex;
    }

private:
    static std::uint32_t rotate(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

    void transform() {
        static constexpr std::uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
            0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
            0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
            0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
            0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
            0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
            0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
            0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
            0xc67178f2};
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = static_cast<std::uint32_t>(block_[i * 4]) << 24 |
                   static_cast<std::uint32_t>(block_[i * 4 + 1]) << 16 |
                   static_cast<std::uint32_t>(block_[i * 4 + 2]) << 8 | block_[i * 4 + 3];
        }
        for (int i = 16; i < 64; ++i) {
            const auto a = rotate(w[i - 15], 7) ^ rotate(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const auto b = rotate(w[i - 2], 17) ^ rotate(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + a + w[i - 7] + b;
        }
        auto s = state_;
        for (int i = 0; i < 64; ++i) {
            const auto a = s[7] + (rotate(s[4], 6) ^ rotate(s[4], 11) ^ rotate(s[4], 25)) +
                           ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i];
            const auto b = (rotate(s[0], 2) ^ rotate(s[0], 13) ^ rotate(s[0], 22)) +
                           ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
            s = {a + b, s[0], s[1], s[2], s[3] + a, s[4], s[5], s[6]};
        }
        for (std::size_t i = 0; i < s.size(); ++i) state_[i] += s[i];
        used_ = 0;
    }

    std::array<std::uint32_t, 8> state_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<unsigned char, 64> block_{};
    std::size_t used_ = 0;
    std::uint64_t bytes_ = 0;
};

// Starts a program without a shell. Its output goes to `output` when given, else to stderr.
pid_t start(const std::vector<std::string>& arguments, const fs::path& output = {}) {
    std::vector<char*> argv;
    for (const auto& argument : arguments) argv.push_back(const_cast<char*>(argument.c_str()));
    argv.push_back(nullptr);
    const pid_t child = ::fork();
    if (child == 0) {
        const int target = output.empty()
                               ? ::dup(STDERR_FILENO)
                               : ::open(output.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (target < 0 || ::dup2(target, STDOUT_FILENO) < 0) ::_exit(126);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }
    if (child < 0) throw std::runtime_error("Could not start " + arguments[0] + ".");
    return child;
}

int wait_for(pid_t child) {
    int status = 0;
    while (::waitpid(child, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

void require_success(int status, const std::string& program, const std::string& purpose) {
    if (status == 127) throw std::runtime_error("Installing voices needs " + program + ".");
    if (status != 0) {
        throw std::runtime_error(purpose + " failed (" + program + " exit code " +
                                 std::to_string(status) + ").");
    }
}

void verify(const fs::path& path, const DownloadFile& file) {
    if (fs::file_size(path) != file.bytes || sha256_file(path) != file.sha256) {
        throw std::runtime_error(std::string("The download did not match its checksum: ") +
                                 file.url);
    }
}

bool ends_with(const std::string& text, const std::string& end) {
    return text.size() >= end.size() && !text.compare(text.size() - end.size(), end.size(), end);
}

// Unpacks only the library and its licence files: the archive also holds large debug symbols.
void unpack_runtime(const fs::path& archive, const fs::path& folder, const std::string& library) {
    const fs::path listing = folder / "files.txt";
    require_success(wait_for(start({"tar", "-tzf", archive.string()}, listing)), "tar",
                    "Reading the speech runtime archive");
    std::vector<std::string> command{"tar", "-xzf", archive.string(), "-C", folder.string()};
    std::vector<std::string> names;
    std::ifstream lines(listing);
    for (std::string line; std::getline(lines, line);) {
        if (ends_with(line, "/lib/" + library) || ends_with(line, "/LICENSE") ||
            ends_with(line, "/ThirdPartyNotices.txt")) {
            names.push_back(line);
        }
    }
    lines.close();
    command.insert(command.end(), names.begin(), names.end());
    if (names.empty()) throw std::runtime_error("The speech runtime archive is not as expected.");
    require_success(wait_for(start(command)), "tar", "Unpacking the speech runtime");
    for (const auto& name : names) {
        fs::rename(folder / name, folder / fs::path(name).filename());
    }
    if (!fs::is_regular_file(folder / library)) {
        throw std::runtime_error("The speech runtime archive is not as expected.");
    }
    fs::remove(listing);
    fs::remove_all(folder / *fs::path(names.front()).begin());
}

bool voice_intact(const NeuralVoice& voice) {
    for (const auto& file : voice.files) {
        const fs::path path = voice_folder(voice) / file.name;
        if (!fs::is_regular_file(path) || sha256_file(path) != file.sha256) return false;
    }
    return true;
}

bool runtime_intact() {
    if (!runtime_installed()) return false;
    std::uintmax_t bytes = 0;
    std::string checksum;
    std::ifstream(runtime_receipt()) >> bytes >> checksum;
    return sha256_file(runtime_library()) == checksum;
}

// Swaps a checked folder into place. A damaged one is set aside, not deleted, until that works.
void publish(const fs::path& from, const fs::path& to, const fs::path& aside) {
    fs::create_directories(to.parent_path());
    const bool replacing = fs::exists(to);
    if (replacing) fs::rename(to, aside);
    std::error_code error;
    fs::rename(from, to, error);
    if (!error) return;
    std::error_code ignored;
    if (replacing) fs::rename(aside, to, ignored);
    throw fs::filesystem_error("Could not install", to, error);
}

// Held for the whole install. The system releases it if the process dies.
class InstallLock {
public:
    InstallLock(const fs::path& path, std::ostream& progress)
        : file_(::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600)) {
        if (file_ < 0) throw std::runtime_error("Could not open " + path.string() + ".");
        if (::flock(file_, LOCK_EX | LOCK_NB) == 0) return;
        if (errno == EWOULDBLOCK) {
            progress << "Waiting for another install to finish..." << std::endl;
            int result = 0;
            do {
                result = ::flock(file_, LOCK_EX);
            } while (result != 0 && errno == EINTR);
            if (result == 0) return;
        }
        ::close(file_);
        throw std::runtime_error("Could not lock " + path.string() + ".");
    }
    ~InstallLock() { ::close(file_); }
    InstallLock(const InstallLock&) = delete;
    InstallLock& operator=(const InstallLock&) = delete;

private:
    int file_;
};

struct TemporaryFolder {
    fs::path path;
    ~TemporaryFolder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

}  // namespace

std::string sha256_file(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Could not read " + path.string() + ".");
    Sha256 hash;
    std::vector<char> buffer(1 << 16);
    while (file.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) ||
           file.gcount() > 0) {
        hash.add(reinterpret_cast<const unsigned char*>(buffer.data()),
                 static_cast<std::size_t>(file.gcount()));
    }
    return hash.finish();
}

bool install_voice(const NeuralVoice& voice, std::ostream& progress, std::string& error) {
    try {
        const auto* runtime = runtime_download();
        if (!runtime) throw std::runtime_error("Neural voices do not support this platform.");
        const fs::path home = voice_home();
        if (home.empty()) throw std::runtime_error("Set HOME or TRV_HOME first.");
        fs::create_directories(home);
        const InstallLock lock(home / ".install-lock", progress);
        // Holding the lock, so a leftover folder belongs to an install that was stopped.
        const TemporaryFolder work{home / ".installing"};
        fs::remove_all(work.path);

        const bool needs_voice = !voice_intact(voice);
        const bool needs_runtime = !runtime_intact();
        if (!needs_voice && !needs_runtime) return true;
        fs::create_directories(work.path / "voice");
        fs::create_directories(work.path / "runtime");

        struct Download {
            const DownloadFile* file;
            fs::path path;
            pid_t child;
        };
        std::vector<Download> downloads;
        if (needs_voice) {
            for (const auto& file : voice.files) {
                downloads.push_back({&file, work.path / "voice" / file.name, 0});
            }
        }
        const fs::path archive = work.path / runtime->archive.name;
        if (needs_runtime) downloads.push_back({&runtime->archive, archive, 0});
        std::size_t bytes = 0;
        for (const auto& download : downloads) bytes += download.file->bytes;
        progress << "Downloading " << (needs_voice ? voice.name : "")
                 << (needs_voice && needs_runtime ? " and " : "")
                 << (needs_runtime ? "ONNX Runtime" : "")
                 << ", " << (bytes + 500000) / 1000000 << " MB..." << std::endl;

        for (auto& download : downloads) {
            download.child = start({"curl", "-fsSL", "--proto", "=https", "--proto-redir", "=https",
                                    "--retry", "3", "--connect-timeout", "20", "--speed-limit",
                                    "1000", "--speed-time", "30", "-o", download.path.string(),
                                    download.file->url});
        }
        int failed = 0;
        for (const auto& download : downloads) {
            const int status = wait_for(download.child);
            if (status) failed = status;
        }
        require_success(failed, "curl", "The download");
        for (const auto& download : downloads) verify(download.path, *download.file);

        if (needs_runtime) {
            unpack_runtime(archive, work.path / "runtime", runtime->library);
            const fs::path library = work.path / "runtime" / runtime->library;
            std::ofstream receipt(work.path / "runtime" / runtime_receipt().filename());
            receipt << fs::file_size(library) << ' ' << sha256_file(library) << '\n';
            receipt.close();
            if (!receipt) throw std::runtime_error("Could not record the speech runtime.");
            publish(work.path / "runtime", runtime_library().parent_path(),
                    work.path / "old-runtime");
        }
        if (needs_voice) {
            publish(work.path / "voice", voice_folder(voice), work.path / "old-voice");
        }
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}

}  // namespace trv
