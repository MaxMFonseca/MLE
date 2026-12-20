#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <set>
#include <string>
#include <string_view>

#include "UITest.h"
#include "mle/core/Files.h"
#include "mle/ui/Keys.h"
#include "mle/ui/Spec.h"
#include "mle/utils/Enum.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"

/// mle/types.lua describes the UI for editors. It has to be the same.

namespace {
class TypesTest : public UITest {
  protected:
    std::string code_;

    void SetUp() override {
        start();
        code_ = Files::i().readText("mle/types.lua").value_or("");
    }

    /// The words behind this beginning, in all lines
    static std::multiset<std::string> wordsBehind(std::string_view beginning, std::string_view text) {
        std::multiset<std::string> words;
        for (const auto line : split(text, '\n')) {
            if (line.starts_with(beginning)) {
                const auto rest = line.substr(beginning.size());
                words.emplace(rest.substr(0, rest.find_first_not_of("abcdefghijklmnopqrstuvwxyz_")));
            }
        }
        words.erase("");
        return words;
    }
    [[nodiscard]] std::string_view classWith(std::string_view name) const {
        const auto begin = std::string_view{code_}.substr(std::min(code_.size(), code_.find(fmt::format("---@class {}", name))));
        return begin.substr(0, begin.find("\n\n"));
    }
};
}  // namespace

TEST_F(TypesTest, HaveEveryKey) {
    auto keys = wordsBehind("---@field ", classWith("ui.Element"));
    keys.merge(wordsBehind("---@field ", classWith("ui.Look")));
    const auto names = ui::Keys::names();
    EXPECT_EQ(keys, (std::multiset<std::string>{names.begin(), names.end()}));
}

TEST_F(TypesTest, KnowWhatStatesCanChange) {
    const auto names = wordsBehind("---@field ", classWith("ui.Look"));
    std::string look;
    for (const auto& name : names) {
        const bool is_color = name.ends_with("color") || name == "tint" || name == "background";
        look += fmt::format("{} = {}, ", name, is_color ? "\"red500\"" : "0.5");
    }
    screen(fmt::format("return ui.component(function() return {{ name = \"x\", hover = {{ {} }} }} end)", look));
    EXPECT_EQ(messages(), "");
    const auto given = UI::i().tree_[TestUI::find("x")].spec.changes.at(0).look.given;
    EXPECT_EQ(given, ui::LookKeyFlags{as<u16>((1U << names.size()) - 1)});
    EXPECT_EQ(enumName(as<ui::LookKeyFlagBits>(1U << names.size())), "?") << "there are more";
}

TEST_F(TypesTest, HaveEveryFunction) {
    auto functions = wordsBehind("function ui.", code_);
    functions.merge(wordsBehind("ui.", code_));
    std::string names;
    for (const auto& name : functions) {
        names += (names.empty() ? "" : ", ") + name;
    }
    EXPECT_EQ(eval("ui.xyz()"), "error");
    EXPECT_EQ(messages(), "console:1: there is no ui.xyz, only: " + names + "\n");
    for (const auto* function : {"ui.component", "tr", "cvars.info", "cvars.reset"}) {
        EXPECT_EQ(eval(fmt::format("(type({}))", function)), "\"function\"") << function;
        EXPECT_TRUE(code_.contains(fmt::format("\nfunction {}(", function))) << function;
    }
    EXPECT_EQ(eval("(type(live) .. type(cvars))"), "\"tabletable\"");
    EXPECT_TRUE(code_.contains("\nlive = {}\n"));
}
