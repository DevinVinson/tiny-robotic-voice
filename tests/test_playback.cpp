#include "../src/playback_queue.h"

#include <array>
#include <cassert>
#include <chrono>
#include <future>
#include <iostream>

using namespace std::chrono_literals;

int main() {
    trv::PlaybackQueue queue(4, 16000);
    queue.set_generation(1);
    const trv::PcmAudio full{16000, 1, {1, 2, 3, 4}};
    assert(!queue.write(1, {16000, 1, {1, 2, 3, 4, 5}}));
    assert(!queue.write(1, {8000, 1, {1}}));
    assert(!queue.write(1, {16000, 2, {1, 2}}));
    assert(queue.write(1, full));
    std::array<int16_t, 6> out{};
    queue.read(out.data(), 3);
    assert((out == std::array<int16_t, 6>{1, 2, 3}));
    assert(queue.write(1, {16000, 1, {5, 6, 7}}));
    queue.read(out.data(), out.size());
    assert((out == std::array<int16_t, 6>{4, 5, 6, 7, 0, 0}));
    assert(queue.drained(1));

    assert(queue.write(1, full));
    auto writer = std::async(std::launch::async, [&] { return queue.write(1, full); });
    assert(writer.wait_for(20ms) == std::future_status::timeout);
    queue.set_generation(2);
    queue.interrupt();
    assert(writer.wait_for(1s) == std::future_status::ready && !writer.get());
    assert(queue.drained(1) && !queue.write(1, full));
    assert(queue.write(2, {16000, 1, {1024, 3000}}));
    queue.read(out.data(), 1);
    queue.set_generation(3);
    queue.interrupt();
    queue.set_generation(4);
    assert(queue.write(4, full));
    std::array<int16_t, 68> ramp{};
    queue.read(ramp.data(), ramp.size());
    for (int i = 0; i < 64; ++i) assert(ramp[i] == 1024 - i * 16);
    assert(std::equal(full.samples.begin(), full.samples.end(), ramp.begin() + 64));
    assert(queue.drained(4));
    assert(queue.write(4, full));
    auto blocked = std::async(std::launch::async, [&] { return queue.write(4, full); });
    assert(blocked.wait_for(20ms) == std::future_status::timeout);
    queue.stop();
    assert(blocked.wait_for(1s) == std::future_status::ready && !blocked.get());

    trv::PlaybackQueue stalled(4, 16000, 10ms);
    stalled.set_generation(1);
    assert(stalled.write(1, full));
    assert(!stalled.write(1, full));
    assert(stalled.failed());
    std::cout << "playback queue tests passed\n";
}
