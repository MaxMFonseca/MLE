#pragma once

#include <gtest/gtest.h>
#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "UITest.h"
#include "mle/math/Types.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

/// Shows a random tree, see tests/Unit/res/game/test/random.lua, and changes it again and again.
class RandomTrees : public GameUITest {
  protected:
    void SetUp() override {
        GameUITest::SetUp();
        write("icons/wide.png", png(200, 100));
        write("test/page.lua", R"(local random = require("test/random")
return ui.component(function() return { modal = true, at = "fill", width = live.version >= 0 and 1000, height = 600, random.describe() } end)
)");
    }

    void begin(u32 seed) {
        start();
        eval(fmt::format("live.version = 0 require(\"test/random\").start({})", seed));
        test_->open("test/page");
    }
    void change() {
        eval("require(\"test/random\").change() live.version = live.version + 1");
        UI::i().update(0.0F);
    }

    /// Everything that the layout writes into the elements, in the order of the tree
    struct Picture {
        std::vector<f32> numbers;
        std::vector<std::pair<usize, u32>> begins;  // Where the numbers of each element begin
    };
    static Picture picture(bool with_scrolling = true) {
        Picture all;
        const auto& tree = UI::i().tree_;
        const auto add = [&](auto... numbers) { (all.numbers.push_back(as<f32>(numbers)), ...); };
        const auto visit = [&](this const auto& self, u32 n) -> void {
            const auto& node = tree[n];
            all.begins.emplace_back(all.numbers.size(), n);
            add(node.pos.x, node.pos.y, node.size.x, node.size.y, node.font, node.bold, node.font_size, node.text.shrink());
            add(node.content_begin.x, node.content_begin.y, node.content_end.x, node.content_end.y);
            if (with_scrolling) {
                add(node.scrolled.x, node.scrolled.y);
            }
            for (const auto& line : node.text.lines()) {
                add(line.begin, line.end, line.width, line.tail);
            }
            for (u32 child = node.first; child != ui::NONE; child = tree[child].next) {
                self(child);
            }
        };
        visit(ui::Tree::ROOT);
        return all;
    }
    /// The first element of the screen that has other numbers than before, or nothing when all are the same
    static std::string difference(const Picture& before, const Picture& now) {
        const auto [a, b] = std::ranges::mismatch(before.numbers, now.numbers);
        if (a == before.numbers.end() && b == now.numbers.end()) {
            return "";
        }
        const usize place = as<usize>(b - now.numbers.begin());
        const auto next = std::ranges::upper_bound(now.begins, place, {}, &std::pair<usize, u32>::first);
        const auto [begin, node] = *std::prev(next);
        const usize count = (next == now.begins.end() ? now.numbers.size() : next->first) - begin;
        const auto part = [&](const Picture& picture) {
            return fmt::join(std::span{picture.numbers}.subspan(std::min(begin, picture.numbers.size())) | std::views::take(count), " ");
        };
        return fmt::format("{}: {} and {}", UI::i().core_->call<std::string>("path", node).value_or(""), part(before), part(now));
    }
    /// Lays out everything from nothing.
    static void layOutAll() {
        UI::i().layout_.forgetTexts();
        UI::i().update(0.0F);
    }

    /// Makes so many changes. The layout always has to be the same as that of everything, and as that of a screen that is new.
    void tryChanges(u32 seed, int count) {
        begin(seed);
        for (int i = 0; i < count; ++i) {
            change();
            const auto changed = picture();
            layOutAll();
            ASSERT_EQ(difference(changed, picture()), "") << "change " << i << " of seed " << seed << ": something was not laid out again";
            if (i % 5 != 0) {
                continue;  // This takes longer.
            }
            const auto without_scrolling = picture(false);
            test_->screens_.clear();
            test_->open("test/page");
            ASSERT_EQ(difference(without_scrolling, picture(false)), "")
                << "change " << i << " of seed " << seed << ": it is different when it is opened again";
        }
        EXPECT_EQ(messages(), "");
    }
};
