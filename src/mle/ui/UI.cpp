#include "UI.h"

#include <SDL3/SDL_locale.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <expected>
#include <memory>
#include <sol/sol.hpp>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "mle/assets/Assets.h"
#include "mle/core/Assert.h"
#include "mle/core/Console.h"
#include "mle/core/Files.h"
#include "mle/core/Logger.h"
#include "mle/core/Profiler.h"
#include "mle/core/Threads.h"
#include "mle/gpu/Gpu.h"
#include "mle/input/Input.h"
#include "mle/lua/Convert.h"
#include "mle/lua/Lua.h"
#include "mle/lua/ToString.h"
#include "mle/utils/String.h"
#include "mle/window/Window.h"

namespace mle {
namespace {
constexpr f32 CHECK_SECONDS = 1.0F;
constexpr const char* THEME = "mle/ui/theme";
constexpr const char* LANGUAGES = "languages";  // The module of the game
constexpr const char* ENGLISH = "en";

/// Pixels in one unit, before the player has his say
f32 pixelsPerUnit(vec2u window) {
    return std::min(as<f32>(window.x) / 1920.0F, as<f32>(window.y) / 1080.0F);
}

/// The first language of the system that there are texts for: "pt_br" or "pt" for the Portuguese of Brazil
std::string systemLanguage(const std::vector<std::string>& languages) {
    int count = 0;
    const std::unique_ptr<SDL_Locale*, decltype(&SDL_free)> locales{SDL_GetPreferredLocales(&count), &SDL_free};
    for (int i = 0; i < count; ++i) {
        const SDL_Locale& locale = *locales.get()[i];
        const auto name = toLower(locale.language);
        const auto whole = locale.country != nullptr ? fmt::format("{}_{}", name, toLower(locale.country)) : name;
        for (const auto& each : {whole, name}) {
            if (std::ranges::contains(languages, each)) {
                return each;
            }
        }
    }
    return ENGLISH;
}
}  // namespace

void ui::ScreenHnd::close() {
    if (!module_.empty() && UI::running()) {
        UI::i().close(module_, opened_);
    }
    module_.clear();
}

void UI::init(const CI& ci) {
    MLE_ASSERT_THREAD(MAIN);
    lua_ = ci.lua;
    keys_ = std::make_unique<ui::Keys>(ui::Keys::CI{
        .L = lua_->state(),
        .fonts = &fonts_,
        .images = &images_,
        .key_name = [](std::string_view action) -> std::expected<std::string, std::string> {
            auto why = Input::i().whyMissing(action);
            return why.empty() ? std::expected<std::string, std::string>{Input::i().label(action)} : std::unexpected{std::move(why)};
        },
    });
    core_ = std::make_unique<ui::LuaCore>(ui::LuaCore::CI{.lua = lua_, .tree = &tree_, .keys = keys_.get()});
    if (Gpu::running() && Assets::running()) {
        drawing_ = std::make_unique<ui::Drawing>(ui::Painting::CI{.tree = &tree_, .fonts = &fonts_, .images = &images_});
    }
    field_ = std::make_unique<ui::Field>(ui::Field::CI{.tree = &tree_, .fonts = &fonts_, .core = core_.get()});
    if (drawing_) {
        drawing_->painting().setField(field_.get());
    }
    painter_ = std::make_unique<ui::Painter>(fonts_, drawing_ ? &drawing_->painting().letters() : nullptr);
    pointing_ = std::make_unique<ui::Pointing>(ui::Pointing::CI{
        .tree = &tree_,
        .stage = &stage_,
        .core = core_.get(),
        .scrolling = &scrolling_,
        .field = field_.get(),
        .views = &views_,
        .refresh = [this] { refresh(); },
    });
    tooltip_ = std::make_unique<ui::Tooltip>(tree_, *core_);
    Console::i().onAnyChange([this](const std::string& name) { std::ignore = core_->call("cvar_changed", name); });
    labels_version_ = Input::i().labelsVersion();
    updateTrial(0.0F);
    readTheme();
    readLanguages();
}

void UI::shutdown() {
    Console::i().onAnyChange({});
    if (Window::running()) {
        Window::i().hideCursor(false);
    }
    records_.clear();
    painter_.reset();
    drawing_.reset();
    tooltip_.reset();
    pointing_.reset();
    field_.reset();
    core_.reset();
    keys_.reset();
}

ui::ScreenHnd UI::open(const std::string& module) {
    MLE_ASSERT_THREAD(MAIN);
    const auto opened_r = core_->call<u32>("open", module);
    return opened_r ? ui::ScreenHnd{module, *opened_r} : ui::ScreenHnd{};
}

void UI::close(const std::string& module, u32 opened) {
    std::ignore = core_->call("close", module, opened);
}

lua::Record& UI::recordOf(std::string_view name) {
    MLE_ASSERT_THREAD(MAIN);
    const auto it = records_.find(name);
    if (it != records_.end()) {
        return it->second;
    }
    MLE_CHECK(!name.contains('.'), "\"{}\" is no name for a value in live, it has a point", name);
    return records_.try_emplace(std::string{name}, lua_->state()).first->second;
}

void UI::resize(vec2u window, f32 desktop_scale) {
    const bool is_minimized = window.x == 0 || window.y == 0;
    if (is_minimized || (window == window_ && desktop_scale == desktop_scale_)) {
        return;
    }
    window_ = window;
    desktop_scale_ = desktop_scale;
    scale_.setDefault(std::clamp(desktop_scale / pixelsPerUnit(window_), 1.0F, MAX_SCALE));
}

f32 UI::pixels() const {
    return pixelsPerUnit(window_) * scale_.get();
}

void UI::handle(std::span<input::Event> events) {
    MLE_ASSERT_THREAD(MAIN);
    for (auto& event : events) {
        // Whoever has the press gets the release, also when somebody else takes everything by now.
        if (event.consumed && event.type != input::EventType::RELEASE) {
            continue;
        }
        const ui::Id field = field_->id();
        const auto reaction = field_->handle(event);
        if (reaction == input::Reaction::NOTHING) {
            pointing_->handle(event, 1.0F / pixels());
            continue;
        }
        event.consumed = true;
        pointing_->noteAct();
        if (reaction == input::Reaction::SUBMITTED) {
            pointing_->submit(field);
        }
    }
    Input::i().setOverUi(pointing_->isOverUi());
    pointing_->showViews();
}

void UI::update(f32 dt) {
    MLE_ASSERT_THREAD(MAIN);
    MLE_PERF_SCOPE("UI");
    updateTrial(dt);
    views_.forget();
    scrolling_.update(dt);
    pointing_->update(dt, 1.0F / pixels());
    if (Input::i().labelsVersion() != std::exchange(labels_version_, Input::i().labelsVersion())) {  // The player has another device in his hands.
        std::ignore = core_->call("run_all");
    }
    since_check_ += dt;
    if (check_.get() && since_check_ >= CHECK_SECONDS) {
        since_check_ = 0.0F;
        std::ignore = core_->call("check");
    }
    const u32 runs = core_->call<u32>("update").value_or(0);
    layOut();
    if (paint(dt) || pointing_->isPulling() || pointing_->hasToChoose()) {
        pointing_->choose();
        pointing_->showViews();
    }
    for (const ui::Id id : stage_.takeTyped()) {
        core_->send(id, "on_typed");
    }
    tooltip_->update(pointing_->tooltipOwner(), runs, dt);
    field_->update(dt, pixels());
    pointing_->endTurn();
}

void UI::draw(FramePacket& packet) {
    MLE_ASSERT_THREAD(MAIN);
    if (drawing_) {
        drawing_->draw(packet, *painter_);
    } else {
        painter_->clear();
    }
}

ui::Painter& UI::painter() {
    MLE_ASSERT_THREAD(MAIN);
    painter_->setScreen(vec2f{window_}, pixels());
    return *painter_;
}

Color UI::color(std::string_view name) const {
    MLE_ASSERT_THREAD(MAIN);
    const auto color = keys_->parseColor(name);
    if (!color) {
        MLE_E("\"{}\" is no color of the theme", name);
    }
    return Color{glm::unpackUnorm4x8(color.value_or(ui::WHITE))};
}

bool UI::moving() const {
    return stage_.isMoving() || stage_.isSwaying() || scrolling_.isMoving() || pointing_->isPulling();
}

bool UI::isAtRest() const {
    return !stage_.isMoving() && !scrolling_.isMoving() && !pointing_->isGuarding() && !tree_.needsPainting();
}

void UI::updateTrial(f32 dt) {
    if (const auto seconds = Window::running() ? Window::i().updateTrial(dt) : std::nullopt) {
        set("window_trial", [&](lua::TableWriter& w) { w.put("seconds", *seconds); });
    } else {
        set("window_trial", false);
    }
}

void UI::refresh() {
    std::ignore = core_->call("update");
    if (tree_.needsPainting()) {
        layOut();
        paint(0.0F);
        pointing_->choose();
    }
}

bool UI::paint(f32 dt) {
    auto player = pointing_->player();
    tooltip_->findElement();
    player.tooltip = tooltip_->element();
    player.tooltip_owner = tooltip_->owner();
    const bool has_painted = stage_.update(player, screen(), dt);
    if (has_painted) {
        views_.collect(stage_, pixels());
    }
    const vec3f now{window_, pixels()};
    if (const bool is_other = std::exchange(painted_for_, now) != now; drawing_ && (is_other || has_painted)) {
        drawing_->paint(stage_, vec2f{window_}, pixels());
    }
    return has_painted;
}

void UI::layOut() {
    scrolling_.forgetReset();
    layout_.run(screen());
    for (const auto& [node, key, text] : layout_.takeProblems()) {
        std::ignore = core_->call("report", node, key, text);
    }
}

void UI::runAll() {
    MLE_ASSERT_THREAD(MAIN);
    core_->forgetMistakes();
    keys_->forgetColors();
    const bool other_letters = fonts_.reload();
    const bool other_sizes = images_.reload();
    if (drawing_ && other_letters) {
        drawing_->painting().letters().forget();
    }
    painted_for_ = {};
    if (other_letters || other_sizes) {
        layout_.forgetTexts();
        field_->forgetLetters();
    }
    readTheme();
    readLanguages();
    std::ignore = core_->call("run_all");
}

void UI::readTheme() {
    const auto theme_r = lua_->require(THEME);
    if (!theme_r || !theme_r->is<sol::table>()) {
        return;
    }
    const auto theme = theme_r->as<sol::table>();
    const auto say = [&](const char* key, const std::string& problem) {
        lua_->reportError(fmt::format("{}: {}", lua_->whereIs(key, fmt::format("{}.lua", THEME)), problem));
    };
    const auto font_r = lua::to<std::string>(theme.raw_get<sol::object>("font"));
    const u16 font = font_r ? fonts_.find(*font_r) : 0;
    if (font != 0) {
        layout_.setFont(font);
        painter_->setFont(font);
    } else {
        say("font", font_r ? Files::i().whyMissing(*font_r) : font_r.error());
    }
    if (const auto disabled_r = lua::to<f32>(theme.raw_get<sol::object>("disabled")); disabled_r) {
        stage_.setDisabled(std::clamp(*disabled_r, 0.0F, 1.0F));
    } else {
        say("disabled", disabled_r.error());
    }
    if (drawing_) {
        const auto color = [&](const char* key) {
            const auto name_r = lua::to<std::string>(theme.raw_get<sol::object>(key));
            const auto color = name_r ? keys_->parseColor(*name_r) : std::nullopt;
            if (!color) {
                say(key, name_r ? fmt::format("\"{}\" is no color", *name_r) : name_r.error());
            }
            return color.value_or(ui::WHITE);
        };
        drawing_->painting().setColors({.ring = color("ring"), .scroll_bar = color("scroll_bar")});
    }
    const auto more_r = lua::to<std::vector<std::string>>(theme.raw_get<sol::object>("more_fonts"));
    if (!more_r) {
        say("more_fonts", more_r.error());
    } else if (fonts_.setMore(*more_r)) {
        layout_.forgetTexts();
    }
}

void UI::readLanguages() {
    std::vector<std::string> names;
    const auto read = [&](const std::string& module) {
        const auto texts_r = lua_->require(module);
        const auto texts = texts_r && texts_r->is<sol::table>() ? *texts_r : sol::object{};
        if (texts.valid()) {
            for (const auto& [name, _] : texts.as<sol::table>()) {
                if (lua::typeOf(name) == sol::type::string) {
                    names.push_back(name.as<std::string>());
                }
            }
        }
        return texts;
    };
    const auto game = Files::i().has(fmt::format("{}.lua", LANGUAGES)) ? read(LANGUAGES) : sol::object{};
    const auto of_game = names;
    const auto engine = read(fmt::format("mle/{}", LANGUAGES));
    if (!of_game.empty()) {  // The engine may know more languages, but then only its own texts would be in them.
        names = of_game;
        names.emplace_back(ENGLISH);
    }
    std::ranges::sort(names);
    const auto twice = std::ranges::unique(names);
    names.erase(twice.begin(), twice.end());
    language_.setDefault(systemLanguage(names));
    language_.setChoices(std::move(names));
    std::ignore = core_->call("set_languages", game, engine);
}

void UI::printLive() {
    const auto list_r = core_->call<std::vector<std::string>>("live");
    for (usize i = 0; list_r && i < list_r->size(); i += 3) {
        MLE_I("live.{} = {} ({})", list_r->at(i), list_r->at(i + 2), list_r->at(i + 1));
    }
}
}  // namespace mle
