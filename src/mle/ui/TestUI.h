#pragma once

#include <spdlog/fmt/fmt.h>

#include <algorithm>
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
#include "mle/core/Mods.h"
#include "mle/core/Service.h"
#include "mle/input/Input.h"
#include "mle/input/LuaInput.h"
#include "mle/lua/Lua.h"
#include "mle/math/Types.h"
#include "mle/math/Types2D.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"
#include "mle/window/LuaWindow.h"

namespace mle {
/// What a player can do, and what he can see, for tests of screens. It needs no window and no graphics card. An element is called by its name:
/// "option 2/name" is the name inside of option 2, and "options/2" is the second child, when it has no name. After each step it waits until nothing moves any
/// more except a `loop`, for 5 seconds at most. Time is only a number here, so that takes none.
///
/// TestUI test;
/// test.function("play", [&] { played = true; });  // G.play
/// test.open("ui/main_menu");
/// test.press("ui.down");
/// test.press("ui.accept");
class TestUI final {
  public:
    MLE_NO_COPY_MOVE(TestUI)

    /// Runs Input and the UI with a Lua of their own, and mle::Core when nobody else does. Screens that show other CVars than those of the UI need
    /// them: a test can just have a CVar with the same name.
    explicit TestUI(vec2i window = {1920, 1080}) {
        const bool has_core = Files::running();
        if (!has_core) {
            core_.emplace(Core::CI{.name = "TestUI", .user_dir = std::filesystem::temp_directory_path() / "mle_test_ui"});
        }
        lua_.init();
        game_ = lua_.createTable();
        lua_.setGlobal("G", game_);
        auto engine = lua_.createTable();
        engine["stop"] = [] {};
        engine.raw_set("version", Mods::i().gameVersion());
        input_.emplace();
        Input::i().setLua(&lua_);
        std::ignore = Input::i().load("mle/input");
        if (Files::i().has("input.lua")) {
            std::ignore = Input::i().load("input");
        }
        input::addToLua(lua_, engine);
        window::addToLua(lua_, engine);
        lua_.setGlobal("C", engine);
        ui_.emplace(UI::CI{.lua = &lua_});
        for (const auto& name : has_core ? std::vector<std::string>{} : Console::i().search("")) {
            if (auto* const var = Console::i().find(name); var != nullptr) {
                var->reset();  // Another test has saved its settings.
            }
        }
        std::ignore = UI::i().language_.set("en");
        resize(window);
    }
    ~TestUI() {
        screens_.clear();
        ui_.reset();
        Input::i().setLua(nullptr);
    }

    [[nodiscard]] Lua& lua() { return lua_; }
    /// Lua has it as G.<name>.
    void function(const std::string& name, auto&& fn) { game_.set_function(name, std::forward<decltype(fn)>(fn)); }

    void open(const std::string& module) {
        screens_.insert_or_assign(module, UI::i().open(module));
        settle();
    }
    void close(const std::string& module) {
        screens_.erase(module);
        settle();
    }

    /// An action like "ui.right", with its button on a gamepad if it has one. Or a key like "backspace" or "ctrl+a".
    void press(std::string_view action) {
        const auto binding = bindingOf(action);
        if (!binding) {
            lua_.reportError(fmt::format("there is no action or key \"{}\"", action));
            return;
        }
        const std::string name = input::name(binding->sources[0]);
        const char32 letter = name.size() == 1 ? as<char32>(name[0]) : 0;
        Input::i().push({.type = input::EventType::PRESS, .mods = binding->mods, .source = binding->sources[0], .letter = letter});
        update();
        Input::i().push({.type = input::EventType::RELEASE, .source = binding->sources[0]});
        settle();
    }
    /// With the keyboard
    void type(std::string_view text) {
        for (usize i = 0; i < text.size();) {
            const usize begin = i;
            std::ignore = nextChar(text, i);
            Input::i().push({.type = input::EventType::TEXT, .text = std::string{text.substr(begin, i - begin)}});
            update();
        }
        settle();
    }

    /// Moves the mouse there, and scrolls when that is needed.
    void point(std::string_view element) {
        if (const u32 node = nodeOf(element); node != ui::NONE) {
            moveMouse(placeOn(node));
            settle();
        }
    }
    void click(std::string_view element) { click(element, input::Source::MOUSE_LEFT); }
    void rightClick(std::string_view element) { click(element, input::Source::MOUSE_RIGHT); }
    /// With the left mouse button
    void drag(std::string_view from, std::string_view to) {
        point(from);
        const vec2f begin = mouse_;
        pressButton(input::Source::MOUSE_LEFT, true);
        moveMouse(begin + vec2f{10.0F, 0.0F});  // So that it hangs at the mouse, and only places for it can be pointed at.
        if (const u32 node = nodeOf(to); node != ui::NONE) {
            const vec2f end = placeOn(node);
            moveMouse(glm::mix(begin, end, 0.5F));
            moveMouse(end);
        }
        pressButton(input::Source::MOUSE_LEFT, false);
        settle();
    }
    /// Turns the wheel where the mouse is. Up is positive.
    void wheel(f32 steps) {
        Input::i().push({.type = input::EventType::AXIS, .source = input::Source::WHEEL, .value = {steps, 0.0F}});
        settle();
    }

    void wait(f32 seconds) {
        for (int steps = as<int>(std::ceil(seconds / STEP - 0.01F)); steps > 0; --steps) {
            update();
        }
    }
    void resize(vec2i window) {
        UI::i().resize(vec2u{window}, 1.0F);
        settle();
    }

    [[nodiscard]] bool has(std::string_view element) const { return find(element) != ui::NONE; }
    /// The name of the element that the player points at with the mouse, or has chosen with keys. Empty when there is none.
    [[nodiscard]] std::string pointed() const {
        const ui::Id id = UI::i().pointing_->pointed();
        return UI::i().tree_.has(id) ? UI::i().core_->call<std::string>("name", id.node).value_or("") : "";
    }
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
    /// As it is seen right now, in units from the upper left corner of the screen
    [[nodiscard]] Rectf rect(std::string_view element) {
        const u32 node = nodeOf(element);
        const auto box = node != ui::NONE ? UI::i().tree_[node].box : ui::Box{};
        return {box.pos, box.size};
    }

    /// What looks wrong: it does not fit, or nothing of it is seen.
    [[nodiscard]] static std::vector<std::string> misfits() {
        UI::i().refresh();  // A tooltip can be so new that it has no size yet.
        return ui::misfits(UI::i().tree_, UI::i().screen(), [](u32 node) { return UI::i().core_->call<std::string>("path", node).value_or(""); });
    }
    /// The same for everything that players can have: four sizes of the window, the smallest and the largest ui.scale, every language of the game,
    /// and one with texts as long as in the longest translations. A game needs one line for each of its screens:
    ///
    /// EXPECT_EQ(test.misfitsEverywhere(), std::vector<std::string>{});
    [[nodiscard]] std::vector<std::string> misfitsEverywhere() {
        const std::string language = UI::i().language_.get();
        const f32 scale = UI::i().scale_.get();
        const vec2u window = UI::i().window_;
        std::vector<std::string> all;
        auto languages = UI::i().language_.info().choices;
        languages.emplace_back(LONG);
        addLongLanguage();
        for (const auto& each : languages) {
            std::ignore = UI::i().language_.set(each);
            for (const vec2i size : {vec2i{1280, 720}, {1920, 1080}, {2560, 1080}, {3840, 2160}}) {
                for (const f32 factor : {0.7F, 1.5F}) {
                    std::ignore = UI::i().scale_.set(factor);
                    resize(size);
                    for (const auto& misfit : misfits()) {
                        all.push_back(fmt::format("{} x {}, scale {}, {}: {}", size.x, size.y, factor, each, misfit));
                    }
                }
            }
        }
        std::ignore = UI::i().language_.set(language);
        std::ignore = UI::i().scale_.set(scale);
        resize(vec2i{window});
        return all;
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
    static constexpr f32 LONGEST_WAIT = 5.0F;
    static constexpr std::string_view LONG = "long";

    /// One turn of the main loop
    static void update(f32 dt = STEP) {
        Console::i().dispatchChanges();
        Input::i().begin();
        UI::i().handle(Input::i().events());
        Input::i().update(dt);
        Input::i().end();
        UI::i().update(dt);
    }
    static void settle() {
        update();
        int at_rest = 0;  // Updates. The end of a movement can call a handler, and that can begin another one.
        for (int i = 0; at_rest < 2 && as<f32>(i) * STEP < LONGEST_WAIT; ++i) {
            at_rest = UI::i().isAtRest() ? at_rest + 1 : 0;
            update();
        }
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

    [[nodiscard]] static std::optional<input::Binding> bindingOf(std::string_view action) {
        std::string text{action};
        if (action.contains('.')) {
            const auto all = Input::i().bindings(action);
            const auto pad = std::ranges::find_if(all, [](const std::string& each) { return each.starts_with("pad:"); });
            text = pad != all.end() ? *pad : all.empty() ? "none" : all.front();
        }
        const auto bindings_r = input::parseBindings(text, input::ActionType::BUTTON);
        return bindings_r && !bindings_r->front().empty() ? std::optional{bindings_r->front()} : std::nullopt;
    }

    /// A point of the element where nothing else lies over it
    [[nodiscard]] static vec2f placeOn(u32 node) {
        UI::i().scrolling_.reveal(node);
        settle();
        ui::Box seen = UI::i().tree_[node].box;
        for (const auto* const part : UI::i().stage_.parts()) {
            if (const auto* const item = part->find(node); item != nullptr) {
                seen = item->seen;
            }
        }
        constexpr int PARTS = 8;
        for (int i = 0; i < PARTS * PARTS; ++i) {  // Begins in the middle
            const vec2f part{as<f32>((i + PARTS / 2) % PARTS) + 0.5F, as<f32>((i / PARTS + PARTS / 2) % PARTS) + 0.5F};
            const vec2f place = i == 0 ? seen.middle() : seen.pos + seen.size * part / as<f32>(PARTS);
            if (UI::i().pointing_->findControl(place).node == node) {
                return place;
            }
        }
        return seen.middle();
    }
    /// To a place in units
    void moveMouse(vec2f place) {
        const vec2f way = (place - mouse_) * UI::i().pixels();
        const vec2f value = glm::length(way) < 10.0F ? vec2f{10.0F, 0.0F} : way;  // As if somebody took the mouse in his hand again
        mouse_ = place;
        Input::i().push({.type = input::EventType::CURSOR, .source = input::Source::MOUSE, .cursor = place * UI::i().pixels(), .value = value});
        update();
    }
    static void pressButton(input::Source button, bool down) {
        Input::i().push({.type = down ? input::EventType::PRESS : input::EventType::RELEASE, .source = button, .value = {1.0F, 0.0F}});
        update();
    }
    void click(std::string_view element, input::Source button) {
        point(element);
        if (UI::i().pointing_->pointed().birth == 0) {
            lua_.reportError(fmt::format("nobody can click on \"{}\": it has no size, no on_click, or something lies over it", element));
        }
        pressButton(button, true);
        pressButton(button, false);
        settle();
    }

    /// Short texts get longer than long ones when somebody translates them.
    void addLongLanguage() {
        std::ignore = lua_.run(R"(
            local function longer(text)
                local letters = #text:gsub("<[^>]*>", "")
                local missing = math.ceil(letters * (letters <= 10 and 1.5 or letters <= 20 and 1 or letters <= 50 and 0.6 or 0.4))
                local count = select(2, text:gsub("<[^>]*>", ""):gsub("[aeiouyAEIOUY]", ""))
                local each, out, i = math.ceil(missing / math.max(1, count)), {}, 1
                while i <= #text do
                    local part = text:match("^<[^>]*>", i) or text:match("^{[%w_]+}", i) or text:sub(i, i)
                    out[#out + 1] = part
                    if #part == 1 and part:match("[aeiouyAEIOUY]") then
                        out[#out + 1] = part:lower():rep(math.min(each, missing))
                        missing = missing - math.min(each, missing)
                    end
                    i = i + #part
                end
                return table.concat(out)
            end
            for _, module in ipairs({ "languages", "mle/languages" }) do
                local texts = try_require(module)
                if texts and texts.en then
                    texts.long = {}
                    texts.en["ui.language.long"] = "long"
                    for name, text in pairs(texts.en) do
                        texts.long[name] = type(text) == "function" and function(values) return longer(text(values)) end or longer(text)
                    end
                end
            end
            return 0)");
    }

  private:
    std::optional<Core> core_;
    Lua lua_;
    sol::table game_;
    std::optional<ServiceScope<Input>> input_;
    std::optional<ServiceScope<UI>> ui_;
    std::map<std::string, ui::ScreenHnd> screens_;
    vec2f mouse_{0.0F};  // In units
};
}  // namespace mle
