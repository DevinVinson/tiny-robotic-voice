#pragma once

#include "trv/audio.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <vector>

namespace trv {

// One generation owns the entire ring. Invalidation and publication use the
// same lock. The device never waits for it or owns dynamically allocated blocks.
class PlaybackQueue {
    using Clock = std::chrono::steady_clock;

public:
    explicit PlaybackQueue(std::size_t capacity, int rate,
                           Clock::duration timeout = std::chrono::seconds(5))
        : ring_(capacity), rate_(rate), timeout_(timeout) {}

    bool write(std::uint64_t generation, const PcmAudio& pcm) {
        const auto n = pcm.samples.size();
        if (pcm.channels != 1 || pcm.sample_rate != rate_ || !n || n > ring_.size()) {
            return false;
        }
        std::unique_lock<std::mutex> lock(mutex_);
        while (generation == generation_ && !stopped_ && !stalled()) {
            if (n <= ring_.size() - used_) {
                const auto tail = (head_ + used_) % ring_.size();
                const auto first = std::min(n, ring_.size() - tail);
                std::copy_n(pcm.samples.data(), first, ring_.data() + tail);
                std::copy_n(pcm.samples.data() + first, n - first, ring_.data());
                if (!used_) progress_ = Clock::now();
                used_ += n;
                return true;
            }
            // Poll space off the audio thread. Cancellation wakes us immediately.
            wake_.wait_for(lock, std::chrono::milliseconds(5));
        }
        return false;
    }

    void read(int16_t* out, std::size_t count) {
        std::fill_n(out, count, 0);
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock || stopped_) return;
        while (count && fade_) {
            *out++ = static_cast<int16_t>(last_ * static_cast<double>(fade_) / ramp_length());
            --count;
            if (!--fade_) last_ = 0;
        }
        if (!count) return;
        const auto n = std::min(count, used_);
        if (n) {
            const auto first = std::min(n, ring_.size() - head_);
            std::copy_n(ring_.data() + head_, first, out);
            std::copy_n(ring_.data(), n - first, out + first);
            head_ = (head_ + n) % ring_.size();
            used_ -= n;
            progress_ = Clock::now();
        }
        last_ = out[count - 1];
    }

    void set_generation(std::uint64_t generation) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (generation != generation_) {
            clear();
            generation_ = generation;
        }
    }

    void interrupt() {
        std::lock_guard<std::mutex> lock(mutex_);
        clear();
    }

    void stop() {
        std::lock_guard<std::mutex> lock(mutex_);
        stopped_ = true;
        wake_.notify_all();
    }

    bool drained(std::uint64_t generation) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return generation != generation_ || !used_;
    }

    bool failed() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return stopped_ || stalled();
    }

private:
    bool stalled() const { return used_ && Clock::now() - progress_ >= timeout_; }
    std::size_t ramp_length() const { return std::max(16, rate_ / 250); }
    void clear() {
        if (last_ && !fade_) fade_ = ramp_length();
        head_ = used_ = 0;
        wake_.notify_all();
    }

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::vector<int16_t> ring_;
    const int rate_;
    const Clock::duration timeout_;
    Clock::time_point progress_{};
    std::uint64_t generation_ = 0;
    std::size_t head_ = 0, used_ = 0, fade_ = 0;
    int16_t last_ = 0;
    bool stopped_ = false;
};

}  // namespace trv
