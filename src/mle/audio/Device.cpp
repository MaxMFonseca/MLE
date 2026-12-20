#include "Device.h"

#include <algorithm>
#include <span>
#include <string_view>

#include "mle/core/Logger.h"
#include "mle/external/Miniaudio.h"

using namespace std::chrono_literals;

namespace mle::audio {
namespace {
/// Without a sound card ALSA still has a device that throws everything away. Opening the default one then writes a page of errors to the terminal.
bool hasCard(ma_context& context) {
    ma_device_info* infos = nullptr;
    ma_uint32 count = 0;
    return context.backend != ma_backend_alsa ||
           (ma_context_get_devices(&context, &infos, &count, nullptr, nullptr) == MA_SUCCESS &&
            std::ranges::any_of(std::span{infos, count}, [](const auto& info) { return std::string_view{info.id.alsa} != "null"; }));
}
}  // namespace

void Device::Closer::operator()(ma_context* context) const {
    ma_context_uninit(context);
    delete context;
}

void Device::Closer::operator()(ma_device* device) const {
    ma_device_stop(device);  // Without this, the next line waits for ever when the sound server has died.
    ma_device_uninit(device);
    delete device;
}

Device::Device(Mixer& mixer) :
    mixer_(mixer),
    backends_{ma_backend_wasapi, ma_backend_pulseaudio, ma_backend_alsa} {
}

Device::~Device() {
    close();
}

void Device::update(Clock::time_point now) {
    const bool is_first = !device_;
    const bool was_silent = silent_;
    if (calls_.exchange(0, std::memory_order_relaxed) > 0) {
        last_call_ = now;
    }
    if (device_) {
        // A lost card stops its device. miniaudio does that for a moment too, when it moves on to another card by itself. But a sound server that has
        // died says nothing, it only never wants sound again.
        const auto patience = ma_device_get_state(device_.get()) == ma_device_state_started ? 3'000ms : 500ms;
        if (now - last_call_ >= patience) {
            close();
        }
    }

    if (silent_ && now >= next_try_) {
        next_try_ = now + 1s;
        silent_ = std::ranges::none_of(backends_, [this](i32 backend) { return open(backend); });
        last_call_ = now;
    }
    if (!device_) {
        open(ma_backend_null);
        last_call_ = now;
    }

    if (silent_ && (is_first || !was_silent)) {
        MLE_I("There is no sound card, so the game is silent until there is one");
    } else if (!silent_ && was_silent) {
        MLE_I("Sound comes from \"{}\" ({}, {} Hz)", device_->playback.name, ma_get_backend_name(context_->backend), device_->playback.internalSampleRate);
    }
}

bool Device::open(i32 backend) {
    const auto id = as<ma_backend>(backend);
    auto new_context = std::make_unique<ma_context>();
    if (ma_context_init(&id, 1, nullptr, new_context.get()) != MA_SUCCESS) {
        return false;
    }
    std::unique_ptr<ma_context, Closer> context{new_context.release()};

    auto config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = MIX_RATE;
    config.noPreSilencedOutputBuffer = MA_TRUE;
    config.noClip = MA_TRUE;
    config.noFixedSizedCallback = MA_TRUE;
    config.pUserData = this;
    config.dataCallback = [](ma_device* device, void* out, const void*, ma_uint32 frames) {
        auto& self = *as<Device*>(device->pUserData);
        self.calls_.fetch_add(1, std::memory_order_relaxed);
        self.mixer_.render({as<f32*>(out), frames * 2UZ});
    };
    auto new_device = std::make_unique<ma_device>();
    if (!hasCard(*context) || ma_device_init(context.get(), &config, new_device.get()) != MA_SUCCESS) {
        return false;
    }
    std::unique_ptr<ma_device, Closer> device{new_device.release()};

    close();  // The mixer works for one at a time.
    if (ma_device_start(device.get()) != MA_SUCCESS) {
        return false;
    }
    context_ = std::move(context);
    device_ = std::move(device);
    return true;
}

void Device::close() {
    device_.reset();
    context_.reset();
    silent_ = true;
}
}  // namespace mle::audio
