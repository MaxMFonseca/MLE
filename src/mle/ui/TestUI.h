#pragma once

#include <spdlog/fmt/fmt.h>

#include <cmath>
#include <filesystem>
#include <map>
#include <optional>
#include <sol/sol.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "Box.h"
#include "Misfits.h"
#include "UI.h"
#include "mle/core/Console.h"
#include "mle/core/Core.h"
#include "mle/core/Files.h"
#include "mle/core/Service.h"
#include "mle/lua/Lua.h"
#include "mle/math/Types.h"
#include "mle/math/Types2D.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
/// What a player can do, and what he can see, for tests of screens. It needs no window and no graphics card. An element is called by its name:
/// "option 2/name" is the name inside of option 2.
///
/// TestUI test;
/// test.function("play", [&] { played = true; });  // G.play
/// test.open("ui/main_menu");
/// test.click("play");
class TestUI final {
  public:
    MLE_NO_COPY_MOVE(TestUI)

    /// Runs the UI with a Lua of its own, and mle::Core when nobody else does.
    explicit TestUI(vec2i window = {1920, 1080}) {
        const bool has_core = Files::running();
        if (!has_core) {
            core_.emplace(Core::CI{.name = "TestUI", .user_dir = std::filesystem::temp_directory_path() / "mle_test_ui"});
        }
        lua_.init();
        game_ = lua_.createTable();
        lua_.setGlobal("G", game_);
        ui_.emplace(UI::CI{.lua = &lua_});
        for (const auto& name : has_core ? std::vector<std::string>{} : Console::i().search("")) {
            if (auto* const var = Console::i().find(name); var != nullptr) {
                var->reset();  // Another test has saved its settings.
            }
        }
        std::ignore = UI::i().language_.set("en");
        resize(window);
    }
    ~TestUI() = default;

    [[nodiscard]] Lua& lua() { return lua_; }
    /// Lua has it as G.<name>.
    void function(const std::string& name, auto&& fn) { game_.set_function(name, std::forward<decltype(fn)>(fn)); }

    void open(const std::string& module) {
        screens_.insert_or_assign(module, UI::i().open(module));
        update();
    }
    void click(std::string_view element) {
        const u32 node = nodeOf(element);
        if (node != ui::NONE && !send(node, "on_click")) {
            lua_.reportError(fmt::format("\"{}\" has no on_click", element));
        }
        update();
    }
    void wait(f32 seconds) {
        for (int steps = as<int>(std::ceil(seconds / STEP)); steps > 0; --steps) {
            update();
        }
    }
    void resize(vec2i window) {
        UI::i().resize(vec2u{window}, 1.0F);
        update();
    }

    [[nodiscard]] bool has(std::string_view element) const { return find(element) != ui::NONE; }
    /// Without its marks and pictures
    [[nodiscard]] std::string text(std::string_view element) {
        std::u32string text;
        if (const u32 node = nodeOf(element); node != ui::NONE) {
            for (const auto& letter : UI::i().tree_[node].spec.letters) {
                if (letter.kind == ui::Letter::Kind::LETTER) {
                    text += letter.code;
                }
            }
        }
        return toUtf8(text);
    }
    /// In units, from the upper left corner of the screen
    [[nodiscard]] Rectf rect(std::string_view element) {
        const u32 node = nodeOf(element);
        const auto box = node != ui::NONE ? ui::boxOf(UI::i().tree_, node, UI::i().screen()) : ui::Box{};
        return {box.pos, box.size};
    }
    /// What looks wrong: it does not fit, or nothing of it is seen.
    [[nodiscard]] static std::vector<std::string> misfits() {
        return ui::misfits(UI::i().tree_, UI::i().screen(), [](u32 node) { return UI::i().core_->call<std::string>("path", node).value_or(""); });
    }
    /// All mistakes that scripts have made, word for word
    [[nodiscard]] std::vector<std::string> messages() const {
        std::vector<std::string> list = lua_.errors();
        for (auto& message : list) {
            message.resize(std::min(message.size(), message.find("\nstack traceback:")));
        }
        return list;
    }

  private:
    static constexpr f32 STEP = 1.0F / 60.0F;

    static void update() {
        Console::i().dispatchChanges();
        UI::i().update(STEP);
    }

    [[nodiscard]] static u32 find(std::string_view element) {
        const i32 node = UI::i().core_->call<i32>("find", element).value_or(-1);
        return node < 0 ? ui::NONE : as<u32>(node);
    }
    /// The same with a message when there is none
    [[nodiscard]] u32 nodeOf(std::string_view element) {
        const u32 node = find(element);
        if (node == ui::NONE) {
            lua_.reportError(fmt::format("there is no element \"{}\" on the screen", element));
        }
        return node;
    }
    static bool send(u32 node, std::string_view key, auto&&... args) {
        return UI::i().core_->call<bool>("send", node, UI::i().tree_[node].birth, key, std::forward<decltype(args)>(args)...).value_or(false);
    }

  private:
    std::optional<Core> core_;
    Lua lua_;
    sol::table game_;
    std::optional<ServiceScope<UI>> ui_;
    std::map<std::string, ui::ScreenHnd> screens_;
};
}  // namespace mle
