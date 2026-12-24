#include <vector>

#include "TestUtils.h"
#include "mle/utils/EventDispatcher.h"

namespace {
struct Hit {
    int damage{};
};
struct Died {};

using ED = EventDispatcher<Hit, Died>;
}  // namespace

TEST(EventDispatcher, CallsListenersInOrder) {
    ED ed;
    std::vector<std::string> log;
    const auto a = ed.makeListener<Hit>([&](const Hit& h) { log.push_back(fmt::format("a{}", h.damage)); });
    const auto b = ed.makeListener<Hit>([&](const Hit& h) { log.push_back(fmt::format("b{}", h.damage)); });
    const auto died = ed.makeListener<Died>([&](const Died&) { log.emplace_back("died"); });

    ed.dispatch(Hit{3});
    ed.dispatch(Died{});
    EXPECT_EQ(log, (std::vector<std::string>{"a3", "b3", "died"}));
}

TEST(EventDispatcher, StopsWithTheListener) {
    ED ed;
    int calls = 0;
    auto l = ed.makeListener<Hit>([&](const Hit&) { ++calls; });
    ed.dispatch(Hit{});
    l.reset();
    ed.dispatch(Hit{});
    EXPECT_EQ(calls, 1);
}

TEST(EventDispatcher, CallbackMayDestroyItsOwnListener) {
    ED ed;
    std::string log;
    ED::ListenerHnd<Hit> l;
    l = ed.makeListener<Hit>([&, text = std::string(100, 'x')](const Hit&) {
        l.reset();
        log += text;  // Still there, although the listener is gone
    });
    ed.dispatch(Hit{});
    ed.dispatch(Hit{});
    EXPECT_EQ(log, std::string(100, 'x'));
}

TEST(EventDispatcher, CallbackMayDestroyTheOthers) {
    ED ed;
    std::string log;
    ED::ListenerHnd<Hit> a;
    ED::ListenerHnd<Hit> c;
    a = ed.makeListener<Hit>([&](const Hit&) { log += 'a'; });
    const auto b = ed.makeListener<Hit>([&](const Hit&) {
        log += 'b';
        a.reset();
        c.reset();
    });
    c = ed.makeListener<Hit>([&](const Hit&) { log += 'c'; });
    const auto d = ed.makeListener<Hit>([&](const Hit&) { log += 'd'; });
    ed.dispatch(Hit{});
    ed.dispatch(Hit{});
    EXPECT_EQ(log, "abdbd");
}

TEST(EventDispatcher, NewListenersHearTheNextEvent) {
    ED ed;
    std::vector<ED::ListenerHnd<Hit>> added;
    int calls = 0;
    const auto l = ed.makeListener<Hit>([&](const Hit&) {
        // Enough to move the list to another place in memory
        for (int i = 0; i < 100; ++i) {
            added.push_back(ed.makeListener<Hit>([&](const Hit&) { ++calls; }));
        }
    });
    ed.dispatch(Hit{});
    EXPECT_EQ(calls, 0);
    ed.dispatch(Hit{});
    EXPECT_EQ(calls, 100);
}

TEST(EventDispatcher, CallbackMayDispatchAgain) {
    ED ed;
    std::string log;
    ED::ListenerHnd<Hit> second;
    const auto first = ed.makeListener<Hit>([&](const Hit& h) {
        log += fmt::format("a{}", h.damage);
        if (h.damage > 0) {
            ed.dispatch(Hit{h.damage - 1});
        }
        if (h.damage == 1) {
            second.reset();
        }
    });
    second = ed.makeListener<Hit>([&](const Hit& h) { log += fmt::format("b{}", h.damage); });
    ed.dispatch(Hit{2});
    EXPECT_EQ(log, "a2a1a0b0");
}

TEST(EventDispatcher, ForgetsDestroyedListenersAfterTheOuterDispatch) {
    ED ed;
    std::string log;
    ED::ListenerHnd<Hit> first;
    first = ed.makeListener<Hit>([&](const Hit&) { log += 'a'; });
    const auto second = ed.makeListener<Hit>([&](const Hit& h) {
        log += 'b';
        first.reset();
        if (h.damage > 0) {
            ed.dispatch(Hit{h.damage - 1});
        }
    });
    const auto third = ed.makeListener<Hit>([&](const Hit&) { log += 'c'; });
    const auto fourth = ed.makeListener<Hit>([&](const Hit&) { log += 'd'; });
    ed.dispatch(Hit{1});
    EXPECT_EQ(log, "abbcdcd") << "the inner dispatch must not move the list of the outer one";
    EXPECT_EQ(std::get<0>(ed.lists_).items.size(), 3U);
}
