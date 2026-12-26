#include "Anim.h"

#include <algorithm>
#include <cmath>
#include <ranges>

#include "Moving.h"
#include "mle/core/Logger.h"

namespace mle {
namespace {
bool isLoading(const ClipHnd& clip) {
    return clip && clip.state() == AssetState::LOADING;
}
}  // namespace

void AnimPlayer::removeOldest(usize count) {
    std::ranges::rotate(layers_, layers_.begin() + as<isize>(count));
    count_ -= as<u32>(count);
    std::ranges::fill(layers_ | std::views::drop(count_), Layer{});
}

void AnimPlayer::play(const ClipHnd& clip, const AnimPlay& how) {
    if (playing(clip) && !how.restart) {
        setSpeed(how.speed);
        return;
    }
    ++plays_;
    if (count_ > 1 && newest().weight <= 0.0F) {  // Nobody has seen it.
        --count_;
    }
    if (count_ == layers_.size()) {
        removeOldest(1);
    }
    const f32 fade = std::max(0.0F, how.fade);
    const f32 weight = count_ == 0 || (fade <= 0.0F && !isLoading(clip)) ? 1.0F : 0.0F;
    layers_.at(count_++) = {.clip = clip, .fade = fade, .weight = weight, .weight_before = weight};
    setSpeed(how.speed);
}

void AnimPlayer::setSpeed(f32 speed) {
    if (count_ > 0) {
        layers_.at(count_ - 1).speed = std::max(0.0F, speed);  // In this order, because it can be no number.
    }
}

bool AnimPlayer::done() const {
    return count_ > 0 && !newest().clip->loops() && newest().time >= newest().clip->duration();
}

void AnimPlayer::advance(f32 seconds, const OnEvent& on_event) {
    for (usize i = count_; i-- > 1;) {
        if (layers_.at(i).weight >= 1.0F) {  // Nobody sees what is below.
            removeOldest(i);
            break;
        }
    }
    if (count_ == 0) {
        return;
    }
    const f32 from = newest().time;
    f32 loops = 0.0F;
    for (Layer& layer : layers_ | std::views::take(count_)) {
        const f32 duration = layer.clip->duration();
        const f32 before = std::min(layer.time, duration);
        const f32 to = before + (std::max(0.0F, seconds) * layer.speed);
        const bool again = layer.clip->loops() && duration > 0.0F && std::isfinite(to);
        loops = again ? std::floor(to / duration) : 0.0F;
        layer.time = again ? std::max(0.0F, to - (loops * duration)) : std::min(to, duration);
        layer.moved = again ? to - before : layer.time - before;
        layer.weight_before = layer.weight;
        if (layer.weight < 1.0F && !isLoading(layer.clip)) {
            layer.weight = layer.fade > 0.0F ? std::min(1.0F, layer.weight + (std::max(0.0F, seconds) / layer.fade)) : 1.0F;
        }
    }

    const Layer now = newest();  // An event may start something else.
    const f32 duration = now.clip->duration();
    const bool goes_on = now.clip->loops() && duration > 0.0F;  // A pose without a length does not.
    const bool is_at_end = !goes_on && now.time >= duration;
    layers_.at(count_ - 1).ended = is_at_end;
    if (!on_event || (now.ended && is_at_end)) {
        return;
    }
    const auto ends = as<u32>(std::min(loops, 1000.0F));  // With more of them, somebody has lost control of the time.
    for (u32 i = 0; i <= ends; ++i) {
        const f32 begin = i > 0 ? 0.0F : std::min(from, duration);
        const bool to_the_end = i < ends || is_at_end;
        for (const auto& event : now.clip->events()) {
            if (event.time >= begin && (to_the_end || event.time < now.time)) {
                const u32 plays = plays_;
                on_event(event);
                if (plays_ != plays) {
                    return;
                }
            }
        }
    }
}

void AnimPlayer::sample(f32 alpha, const cook::SkeletonInfo& skeleton, std::span<cook::Transform> out) const {
    std::ranges::transform(skeleton.joints | std::views::take(out.size()), out.begin(), &cook::SkeletonInfo::Joint::rest);
    std::array<cook::Transform, cook::SkeletonInfo::MAX_JOINTS> memory;
    const auto pose = std::span{memory}.first(std::min(out.size(), skeleton.joints.size()));
    for (const Layer& layer : layers_ | std::views::take(count_)) {
        if (isLoading(layer.clip)) {
            continue;
        }
        const Clip& clip = *layer.clip;
        const bool fits = layer.clip && clip.skeleton().joints_hash == skeleton.joints_hash;
        if (layer.clip.ready() && !fits) {
            MLE_E_EVERY(10s, "{} moves other joints than those of the model that plays it", layer.clip.name());
        }
        const f32 weight = &layer == layers_.data() ? 1.0F : glm::mix(layer.weight_before, layer.weight, alpha);
        f32 time = layer.time - ((1.0F - alpha) * layer.moved);
        if (time < 0.0F) {  // Before the end of the loop
            time = std::max(0.0F, time - (std::floor(time / clip.duration()) * clip.duration()));
        }
        const auto to = weight < 1.0F ? pose : out.first(pose.size());
        if (fits) {
            clip.sample(time, to);
        } else {
            std::ranges::transform(skeleton.joints | std::views::take(to.size()), to.begin(), &cook::SkeletonInfo::Joint::rest);
        }
        if (weight >= 1.0F) {
            continue;
        }
        std::ranges::transform(out.first(pose.size()), pose, out.begin(), [&](const auto& below, const auto& above) { return between(below, above, weight); });
    }
}
}  // namespace mle
