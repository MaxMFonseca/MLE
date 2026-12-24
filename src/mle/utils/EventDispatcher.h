#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <tuple>
#include <vector>

#include "mle/utils/Utils.h"

namespace mle {
/// Calls everybody who listens to an event. One thread only.
///
/// using ED = EventDispatcher<ev::Close, ev::Resize>;
/// ED::ListenerHnd<ev::Close> close_l_ = ed.makeListener<ev::Close>([](const ev::Close&) { ... });
///
/// A listener stops listening when it is destroyed. A callback may create and destroy any listener, itself included,
/// and the listeners must not live longer than the dispatcher.
template <typename... EventTypes>
class EventDispatcher final {
  public:
    MLE_NO_COPY_MOVE(EventDispatcher)

    EventDispatcher() = default;
    ~EventDispatcher() = default;

    template <typename EventType>
    using Callback = std::move_only_function<void(const EventType&)>;

    template <typename EventType>
    class Listener final {
      public:
        MLE_NO_COPY_MOVE(Listener)

        ~Listener() { dispatcher_.remove(this); }

      private:
        friend class EventDispatcher;
        Listener(EventDispatcher& dispatcher, Callback<EventType>&& cb) :
            dispatcher_(dispatcher),
            cb_(std::make_shared<Callback<EventType>>(std::move(cb))) {}

        EventDispatcher& dispatcher_;
        std::shared_ptr<Callback<EventType>> cb_;  // Shared with a running dispatch, so a callback can destroy its own listener.
    };

    template <typename EventType>
    using ListenerHnd = std::unique_ptr<Listener<EventType>>;

    template <typename EventType>
    [[nodiscard]] ListenerHnd<EventType> makeListener(Callback<EventType>&& cb) {
        ListenerHnd<EventType> hnd{new Listener<EventType>(*this, std::move(cb))};  // The constructor is private
        list<EventType>().items.push_back(hnd.get());
        return hnd;
    }

    /// Calls the listeners in the order they were created. Those created by a callback hear the next event, not this one.
    template <typename EventType>
    void dispatch(const EventType& event) {
        auto& l = list<EventType>();
        ++l.depth;
        const usize count = l.items.size();
        for (usize i = 0; i < count; ++i) {
            if (l.items[i] != nullptr) {
                const auto cb = l.items[i]->cb_;
                (*cb)(event);
            }
        }
        --l.depth;
        if (l.depth == 0) {
            std::erase(l.items, nullptr);
        }
    }

  private:
    template <typename EventType>
    struct List {
        std::vector<Listener<EventType>*> items;  // nullptr: destroyed while dispatching
        u32 depth{};                              // Callbacks can dispatch again
    };

    template <typename EventType>
    List<EventType>& list() {
        return std::get<List<EventType>>(lists_);
    }

    template <typename EventType>
    void remove(Listener<EventType>* listener) {
        auto& l = list<EventType>();
        const auto it = std::ranges::find(l.items, listener);
        if (it == l.items.end()) {
            return;
        }
        if (l.depth > 0) {
            *it = nullptr;
        } else {
            l.items.erase(it);
        }
    }

    std::tuple<List<EventTypes>...> lists_;
};
}  // namespace mle
