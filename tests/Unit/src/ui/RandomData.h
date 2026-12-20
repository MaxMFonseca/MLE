#pragma once

#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "UITest.h"
#include "mle/ui/Spec.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

/// Shows tests/Unit/res/game/test/components.lua while the data, the state of the components, the language, the files and the patches of mods
/// change. After each change it has to look like the same screen when it is opened anew.
class RandomData : public GameUITest {
  protected:
    static constexpr std::string_view PAGE = "test/components";
    static constexpr std::string_view TWIN = "test/twin";

    std::mt19937 random_{0};  // NOLINT(bugprone-random-generator-seed) Every test begins with its own number.

    void SetUp() override {
        GameUITest::SetUp();
        std::ifstream file{MLE_TEST_RES "/game/test/components.lua", std::ios::binary};
        code_.assign(std::istreambuf_iterator<char>{file}, {});
        write("test/twin.lua", code_);
        write("languages/test.lua", "Data.de = Data.de or {} Data.en[\"test.row\"] = \"{n} in English\" Data.de[\"test.row\"] = \"{n} auf Deutsch\"");
    }

    void begin(u32 seed) {
        random_.seed(seed);
        start();
        std::ignore = UI::i().check_.set(seed % 2 == 0);
        eval(fmt::format("require(\"test/random_data\").start({})", seed));
        test_->open(std::string{PAGE});
    }

    void change() {
        const u32 what = random_() % 100;
        const bool everything = what < 5 || UI::i().check_.get();
        eval(fmt::format("require(\"test/random_data\").everything = {}", everything));
        if (what < 2) {
            changeFiles();
        } else if (what < 5) {
            UI::i().runAll();
        } else if (what < 40) {
            click();
        } else {
            eval("require(\"test/random_data\").change()");
        }
        test_->wait(0.01F);
        EXPECT_EQ(eval("local data = require(\"test/random_data\") local all = table.concat(data.unneeded, \" \") data.unneeded = {} return all"), "\"\"");
        eval(fmt::format("require(\"test/random_data\").everything = {}", UI::i().check_.get()));
    }
    void changeFiles() {
        if (random_() % 3 == 0) {
            code_ += "\n-- changed";
            write("test/components.lua", code_);
            write("test/twin.lua", code_);
        }
        for (const auto* mod : {"a", "b", "c"}) {
            const std::string_view patch = PATCHES[random_() % std::size(PATCHES)];
            for (const auto page : {PAGE, TWIN}) {
                world_.mod(mod, fmt::format("{}.patch.lua", page), fmt::format("local page, mod = require(\"{}\"), \"{}\"\n{}", page, mod, patch));
            }
        }
        reload();
    }
    void click() {
        const auto& tree = UI::i().tree_;
        std::vector<u32> buttons;
        for (u32 n = 1; n < tree.size(); ++n) {
            if (tree[n].birth != 0 && tree[n].spec.handlers.any(ui::HandlerFlagBits::ON_CLICK)) {
                buttons.push_back(n);
            }
        }
        if (!buttons.empty()) {
            send(buttons[random_() % buttons.size()], "on_click");
        }
    }

    /// Opens the same screen anew, brings it into the same state and compares.
    void check() {
        test_->open(std::string{TWIN});
        std::vector<u32> clicks;
        std::string difference;
        for (int i = 0; i < 100; ++i) {
            clicks.clear();
            difference = compare(TestUI::find("test/components/page"), TestUI::find("test/twin/page"), clicks);
            if (clicks.empty()) {
                break;
            }
            for (const u32 node : clicks) {
                send(node, "on_click");
            }
            test_->wait(0.01F);
        }
        EXPECT_EQ(difference, "");
        test_->screens_.erase(std::string{TWIN});
        test_->wait(0.01F);
    }

    /// Makes so many changes, and compares after each one.
    void tryChanges(u32 seed, int count) {
        begin(seed);
        for (int i = 0; i < count && !HasFailure(); ++i) {
            SCOPED_TRACE(fmt::format("change {} of seed {}", i, seed));
            change();
            check();
            EXPECT_EQ(messages(), "");
        }
    }

  private:
    static constexpr std::string_view PATCHES[] = {
        "",
        "ui.patch(page, \"top\", function(top, around, index) table.insert(around, index + 1, { name = \"of \" .. mod, text = live.title }) end)",
        "ui.patch(page, function(e) e.gap = (e.gap or 0) + 1 end)",
        "ui.patch(page, \"plain\", function(plain) plain.border = (plain.border or 0) + 2 end)",
        "ui.patch(page, function(e) e[7 + mod:byte() % 5] = live.order == 1 and { name = \"last of \" .. mod, text = live.title } end)",
        "page.heading = page.heading .. mod",
    };

    std::string code_;

    static std::string nameOf(u32 node) {
        const auto path = UI::i().core_->call<std::string>("path", node).value_or("");
        return path.substr(std::min(path.size(), path.find(" > ")));
    }
    /// The first difference between two elements and everything in them. Where only the state is another one, the second one needs a click.
    std::string compare(u32 a, u32 b, std::vector<u32>& clicks) {
        const auto& tree = UI::i().tree_;
        if (a == ui::NONE || b == ui::NONE) {
            return a == b ? "" : fmt::format("{} is only on one of them", nameOf(a == ui::NONE ? b : a));
        }
        if (nameOf(a) != nameOf(b)) {
            return fmt::format("{} and {}", nameOf(a), nameOf(b));
        }
        if (tree[a].spec.handlers.any(ui::HandlerFlagBits::ON_CLICK) && tree[b].spec.handlers.any(ui::HandlerFlagBits::ON_CLICK) &&
            tree[a].spec.look.border != tree[b].spec.look.border) {
            clicks.push_back(b);
            return "";
        }
        if (!(tree[a].spec == tree[b].spec)) {
            return fmt::format("{} has other keys: {} and {}", nameOf(a), tree[a].spec.letters.size(), tree[b].spec.letters.size());
        }
        u32 n = tree[a].first;
        u32 m = tree[b].first;
        for (; n != ui::NONE || m != ui::NONE; n = tree[n].next, m = tree[m].next) {
            if (auto difference = compare(n, m, clicks); !difference.empty() || n == ui::NONE || m == ui::NONE) {
                return difference;
            }
        }
        return "";
    }
};
