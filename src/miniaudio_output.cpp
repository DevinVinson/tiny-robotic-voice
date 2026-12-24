#include "trv/miniaudio_output.h"
#include "playback_queue.h"

#include "miniaudio.h"

namespace trv {

struct MiniaudioOutput::Impl {
    ma_device device{};
    std::unique_ptr<PlaybackQueue> queue;
    bool initialized = false;

    static void callback(ma_device* device, void* output, const void*, ma_uint32 frame_count) {
        auto* self = static_cast<Impl*>(device->pUserData);
        self->queue->read(static_cast<int16_t*>(output), frame_count);
    }
};

MiniaudioOutput::MiniaudioOutput() : impl_(std::make_unique<Impl>()) {}

MiniaudioOutput::~MiniaudioOutput() { stop(); }

bool MiniaudioOutput::initialize(int sample_rate, std::string& error) {
    if (sample_rate <= 0) {
        error = "Invalid speech sample rate.";
        return false;
    }
    impl_->queue = std::make_unique<PlaybackQueue>(
        static_cast<std::size_t>(sample_rate) * kMaximumQueuedSeconds, sample_rate);
    auto config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_s16;
    config.playback.channels = 1;
    config.sampleRate = static_cast<ma_uint32>(sample_rate);
    config.dataCallback = &Impl::callback;
    config.pUserData = impl_.get();

    ma_result result = ma_device_init(nullptr, &config, &impl_->device);
    if (result != MA_SUCCESS) {
        error = std::string("Unable to open the default playback device: ") +
                ma_result_description(result);
        return false;
    }
    if (impl_->device.pContext->backend == ma_backend_null) {
        error = "No playback backend is available.";
        ma_device_uninit(&impl_->device);
        return false;
    }
    result = ma_device_start(&impl_->device);
    if (result != MA_SUCCESS) {
        error = std::string("Unable to start the default playback device: ") +
                ma_result_description(result);
        ma_device_uninit(&impl_->device);
        return false;
    }
    impl_->initialized = true;
    return true;
}

const char* MiniaudioOutput::backend_name() const {
    return impl_->initialized ? ma_get_backend_name(impl_->device.pContext->backend) : "unavailable";
}

void MiniaudioOutput::stop() {
    if (!impl_ || !impl_->initialized) {
        return;
    }
    impl_->queue->stop();
    ma_device_stop(&impl_->device);
    ma_device_uninit(&impl_->device);
    impl_->initialized = false;
}

bool MiniaudioOutput::enqueue(std::uint64_t generation, PcmAudio audio) {
    return impl_->queue && impl_->queue->write(generation, audio);
}

void MiniaudioOutput::set_valid_generation(std::uint64_t generation) {
    impl_->queue->set_generation(generation);
}

void MiniaudioOutput::interrupt() {
    impl_->queue->interrupt();
}

bool MiniaudioOutput::is_drained(std::uint64_t generation) const {
    return impl_->queue->drained(generation);
}

bool MiniaudioOutput::failed() const {
    return !impl_->queue || impl_->queue->failed();
}

}  // namespace trv
