#pragma once

#include <chrono>
#include <memory>
#include <utility>
#include <vector>

#include "GamePass.h"
#include "mle/client/GameClock.h"
#include "mle/utils/Utils.h"
#include "mle/window/Window.h"

namespace mle {
/// Everything that the render thread needs for a picture. It never asks anybody for more, so there are no pointers to things of the game in it.
/// A layer may name what it has on the graphics card, and its own GamePass: the layer stays until its last picture is done.
///
/// void World::draw(FramePacket& packet) {
///     packet.add(FogData{.height = fog_height_});
///     packet.reuse<GrassData>().blades = blades_;  // A copy that needs no new memory in every frame
/// }
///
/// On the render thread: if (const auto* fog = packet.find<FogData>()) { ... }
struct FramePacket {
    using Clock = GameClock::Clock;

    u64 number = 0;  ///< From 1
    GameTime time{};
    Clock::duration step_length{};  ///< See StepLength.
    Window::State window{};

    /// For draw(): things are on their way between the last two steps, see alpha. While the game goes on, there is a picture for each one of the screen
    /// and not only one for each packet.
    bool moving = false;
    /// For the render thread: how far the picture is from the step before the last one to the last one, 0 to 1. Everything that moves is shown between
    /// its places in these two.
    f32 alpha = 1.0F;

    /// This one draws too. Those of one place draw in the order of these calls.
    void draw(GamePass& pass, PassPlace place) { passes.push_back({.pass = &pass, .place = place}); }

    struct Pass {
        GamePass* pass;
        PassPlace place;
    };
    std::vector<Pass> passes{};  ///< For the render thread.

    // Values of a game, one of each type. Who puts in another one replaces the first.

    template <typename T>
    void add(T value) {
        reuse<T>() = std::move(value);
    }
    /// For a value with lists: the one from an older packet, so its memory is used again. Overwrite all of it.
    template <typename T>
    [[nodiscard]] T& reuse() {
        for (Slot& slot : slots_) {
            if (slot.type == &type_<T>) {
                slot.number = number;
                return *as<T*>(slot.value.get());
            }
        }
        slots_.push_back({.type = &type_<T>, .value = {new T{}, [](void* value) { delete as<T*>(value); }}, .number = number});
        return *as<T*>(slots_.back().value.get());
    }
    /// nullptr when nobody has put one into this packet.
    template <typename T>
    [[nodiscard]] const T* find() const {
        for (const Slot& slot : slots_) {
            if (slot.type == &type_<T> && slot.number == number) {
                return as<const T*>(slot.value.get());
            }
        }
        return nullptr;
    }

    /// For the renderer: the same packet again, but empty. Values that nobody has used for a while are destroyed, because a layer that is gone may have
    /// large ones.
    void begin(u64 next_number) {
        constexpr u64 KEPT = 60;
        number = next_number;
        moving = false;
        passes.clear();
        std::erase_if(slots_, [this](const Slot& slot) { return slot.number + KEPT < number; });
    }

  private:
    struct Slot {
        const char* type;
        std::unique_ptr<void, void (*)(void*)> value;
        u64 number;  // Of the last packet that had it
    };

    template <typename T>
    static inline char type_ = 0;  // Only its address counts. It is no constant, because linkers may give all equal constants the same one.

    std::vector<Slot> slots_;
};
}  // namespace mle
