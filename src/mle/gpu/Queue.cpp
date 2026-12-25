#include "Queue.h"

#include <algorithm>

#include "Gpu.h"

namespace mle {
GpuQueue::GpuQueue(vk::Device device, QueueId id, u32 family) :
    device_(device),
    id_(id),
    family_(family),
    queue_(device.getQueue(family, 0)) {
    const vk::SemaphoreTypeCreateInfo type{.semaphoreType = vk::SemaphoreType::eTimeline};
    timeline_ = unwrap(device.createSemaphore({.pNext = &type}));
}

GpuQueue::~GpuQueue() {
    for (const auto& recorder : recorders_) {
        device_.destroyCommandPool(recorder.pool);
    }
    device_.destroySemaphore(timeline_);
}

vk::CommandBuffer GpuQueue::begin(const std::string& name) {
    Recorder recorder;
    {
        std::scoped_lock lock(mutex_);
        auto it = std::ranges::find_if(recorders_, [this](const Recorder& r) { return r.value != RECORDING && done(r.value); });
        if (it == recorders_.end()) {
            const auto pool = unwrap(device_.createCommandPool({.flags = vk::CommandPoolCreateFlagBits::eTransient, .queueFamilyIndex = family_}));
            const auto cmds = unwrap(device_.allocateCommandBuffers({.commandPool = pool, .commandBufferCount = 1}));
            it = recorders_.insert(recorders_.end(), {.pool = pool, .cmd = cmds.front()});
        }
        it->value = RECORDING;
        recorder = *it;
    }
    check(device_.resetCommandPool(recorder.pool));
    check(recorder.cmd.begin({.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit}));
    Gpu::i().setName(recorder.cmd, name);
    return recorder.cmd;
}

Expected<GpuPoint> GpuQueue::submit(const Work& work) {
    for (const auto cmd : work.cmds) {
        check(cmd.end());
    }

    std::scoped_lock lock(mutex_);
    cmds_.clear();
    for (const auto cmd : work.cmds) {
        cmds_.push_back({.commandBuffer = cmd});
    }
    waits_.assign(work.wait.begin(), work.wait.end());
    for (const auto& point : work.after) {
        if (point.value > 0) {
            waits_.push_back({
                .semaphore = Gpu::i().queue(point.queue).timeline_,
                .value = point.value,
                .stageMask = vk::PipelineStageFlagBits2::eAllCommands,
            });
        }
    }
    signals_.assign(work.signal.begin(), work.signal.end());
    signals_.push_back({.semaphore = timeline_, .value = last_ + 1, .stageMask = vk::PipelineStageFlagBits2::eAllCommands});

    const vk::SubmitInfo2 info{
        .waitSemaphoreInfoCount = as<u32>(waits_.size()),
        .pWaitSemaphoreInfos = waits_.data(),
        .commandBufferInfoCount = as<u32>(cmds_.size()),
        .pCommandBufferInfos = cmds_.data(),
        .signalSemaphoreInfoCount = as<u32>(signals_.size()),
        .pSignalSemaphoreInfos = signals_.data(),
    };
    const auto res = Gpu::i().lost() ? vk::Result::eErrorDeviceLost : queue_.submit2(info);
    if (res != vk::Result::eSuccess) {
        return std::unexpected(Gpu::i().lose(res));  // Also when there was no memory for it: everything after it needs what it does.
    }
    ++last_;
    for (auto& recorder : recorders_) {
        if (std::ranges::contains(work.cmds, recorder.cmd)) {
            recorder.value = last_;
        }
    }
    return GpuPoint{.queue = id_, .value = last_};
}

bool GpuQueue::done(u64 value) {
    // Never with getSemaphoreCounterValue(). When it says the same as the last time, the validation layer believes that the next submit is
    // over too, and no longer finds a missing barrier after it.
    return wait(value, 0ns) == Result::OK;
}

Result GpuQueue::wait(u64 value, std::chrono::nanoseconds timeout) {
    u64 known = done_.load(std::memory_order_acquire);
    if (value <= known) {
        return Result::OK;
    }
    const vk::SemaphoreWaitInfo info{.semaphoreCount = 1, .pSemaphores = &timeline_, .pValues = &value};
    const auto res = Gpu::i().lost() ? vk::Result::eErrorDeviceLost : device_.waitSemaphores(info, as<u64>(std::max(timeout, 0ns).count()));
    if (res != vk::Result::eSuccess) {
        return res == vk::Result::eTimeout ? Result::TIMEOUT : Gpu::i().lose(res);
    }
    while (known < value && !done_.compare_exchange_weak(known, value, std::memory_order_acq_rel)) {
    }
    return Result::OK;
}
}  // namespace mle
