#include "Times.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>

#include "mle/gpu/Gpu.h"

namespace mle {
namespace {
constexpr auto WHEN_ALL_IS_OVER = vk::PipelineStageFlagBits2::eAllCommands;

/// Some cards have only 36 bits, and begin again at 0 after an hour. 0: no clock.
u32 clockBits() {
    const auto& card = Gpu::i().card();
    return card.families.at(card.graphics_family.value_or(0)).timestampValidBits;
}
}  // namespace

GraphTimes::~GraphTimes() {
    if (Gpu::running()) {
        for (const auto* shots : {&free_, &running_}) {
            for (const auto& shot : *shots) {
                Gpu::i().retire([device = Gpu::i().device(), pool = shot.pool] { device.destroyQueryPool(pool); });
            }
        }
    }
}

void GraphTimes::begin(const GpuFrame& frame, usize passes) {
    while (!running_.empty() && running_.front().frame + FRAMES_IN_FLIGHT <= frame.number()) {
        read(running_.front());
        free_.push_back(std::move(running_.front()));
        running_.erase(running_.begin());
    }
    open_ = {};
    if (passes == 0) {
        return;
    }
    if (!free_.empty()) {
        open_ = std::move(free_.back());
        free_.pop_back();
    }
    auto& gpu = Gpu::i();
    if (open_.size < passes) {
        gpu.device().destroyQueryPool(open_.pool);  // The card has finished it.
        open_.size = std::bit_ceil(passes);
        if (clockBits() > 0) {
            open_.pool = unwrap(gpu.device().createQueryPool({.queryType = vk::QueryType::eTimestamp, .queryCount = as<u32>(2 * open_.size)}));
        }
        if (gpu.extras().buffer_marker) {
            open_.marks = unwrap(gpu.create(BufferCI{.name = "Finished passes", .size = open_.size * sizeof(u32), .readback = true}));
        }
    }
    if (open_.pool) {
        gpu.device().resetQueryPool(open_.pool, 0, as<u32>(2 * open_.size));
    }
    open_.frame = frame.number();
    open_.passes.clear();
    cmd_ = frame.cmd();
}

void GraphTimes::beginPass(const GraphDesc::PassDesc& pass) {
    if (open_.pool) {
        cmd_.writeTimestamp2(WHEN_ALL_IS_OVER, open_.pool, as<u32>(2 * open_.passes.size()));
    }
    open_.passes.push_back({.name = pass.name, .number = pass.number});
}

void GraphTimes::endPass() {
    const usize pass = open_.passes.size() - 1;
    if (open_.pool) {
        cmd_.writeTimestamp2(WHEN_ALL_IS_OVER, open_.pool, as<u32>((2 * pass) + 1));
    }
    if (open_.marks) {
        cmd_.writeBufferMarkerAMD(vk::PipelineStageFlagBits::eBottomOfPipe, open_.marks->vk(), pass * sizeof(u32), as<u32>(open_.frame));
    }
}

void GraphTimes::end() {
    if (open_.frame > 0) {
        open_.submitted = PerfClock::now();
        running_.push_back(std::exchange(open_, {}));
    }
}

std::string GraphTimes::lastWork() const {
    std::string ret = "The card has not finished any pass of the last frames";
    bool had_passes = false;
    for (const auto& shot : running_) {
        if (shot.frame > Gpu::i().lastSubmittedFrame()) {
            break;  // Something else has ended the work of the card before it got this one.
        }
        had_passes = true;
        for (usize i = 0; i < shot.passes.size(); ++i) {
            if (!shot.marks) {
                return "This driver does not tell which passes the card has finished.";
            }
            const auto name = GraphDesc::nameOf({.name = shot.passes[i].name, .number = shot.passes[i].number});
            u32 mark = 0;
            std::memcpy(&mark, shot.marks->data() + (i * sizeof(mark)), sizeof(mark));
            if (mark != as<u32>(shot.frame)) {
                return fmt::format("{}, and it stopped in '{}' of frame {}.", ret, name, shot.frame);
            }
            ret = fmt::format("The last pass that the card has finished is '{}'", name);
        }
    }
    return had_passes ? ret + ", and it had no other one." : "The card had no passes to work on.";
}

void GraphTimes::read(Shot& shot) {
    if (!shot.pool) {
        return;
    }
    const auto& gpu = Gpu::i();
    ticks_.resize(2 * shot.passes.size());
    const auto count = as<u32>(ticks_.size());
    const auto res = gpu.device().getQueryPoolResults(shot.pool, 0, count, count * sizeof(u64), ticks_.data(), sizeof(u64), vk::QueryResultFlagBits::e64);
    if (res != vk::Result::eSuccess) {
        return;  // The card has never got it.
    }
    const auto between = [&, unused = 64 - clockBits()](u64 from, u64 to) {
        const f64 ns = as<f64>(((to - from) << unused) >> unused) * as<f64>(gpu.card().props.limits.timestampPeriod);
        return std::chrono::nanoseconds{as<i64>(ns)};
    };
    ns_.clear();
    for (const u64 ticks : ticks_) {
        ns_.push_back(between(ticks_.front(), ticks));
    }
    last_.swap(shot.passes);
    for (usize i = 0; i < last_.size(); ++i) {
        last_[i].ms = std::chrono::duration<f32, std::milli>{ns_[2 * i + 1] - ns_[2 * i]}.count();
    }

    auto start = shot.submitted;
    if (gpu.extras().calibrated_timestamps) {
        // The card says what time it is, somewhere between these two moments of ours.
        const vk::CalibratedTimestampInfoEXT clock{.timeDomain = vk::TimeDomainEXT::eDevice};
        u64 now = 0;
        u64 deviation = 0;
        const auto before = PerfClock::now();
        if (gpu.device().getCalibratedTimestampsEXT(1, &clock, &now, &deviation) == vk::Result::eSuccess) {
            start = before + ((PerfClock::now() - before) / 2) - between(ticks_.front(), now);
        }
    }
    tellProfiler(std::max(start, end_));
}

void GraphTimes::tellProfiler(PerfClock::time_point start) {
    if (!track_) {
        track_ = PerfTrack::create(ThreadRole::RENDER, "GPU");
    }
    const auto begin = [&](auto& ids, auto key, usize time) {
        const auto [it, added] = ids.try_emplace(key, 0);
        if (added) {
            it->second = Profiler::scopeId(fmt::format("{}", key));
        }
        track_->begin(it->second, start + ns_[time]);
    };
    track_->begin(MLE_PERF_ID("Frame"), start);
    for (usize i = 0; i < last_.size(); ++i) {
        const auto end = start + ns_[2 * i + 1];
        begin(name_ids_, last_[i].name.text, 2 * i);
        if (last_[i].number != NO_INDEX) {
            begin(number_ids_, last_[i].number, 2 * i);
            track_->end(end);
        }
        track_->end(end);
    }
    end_ = start + ns_.back();
    track_->end(end_);
}
}  // namespace mle
