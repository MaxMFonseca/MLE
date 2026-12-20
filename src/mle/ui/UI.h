#pragma once

#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "Drawing.h"
#include "Field.h"
#include "Fonts.h"
#include "Images.h"
#include "Keys.h"
#include "Layout.h"
#include "LuaCore.h"
#include "Painter.h"
#include "Pointing.h"
#include "Scrolling.h"
#include "Stage.h"
#include "Tooltip.h"
#include "Tree.h"
#include "View.h"
#include "mle/core/CVar.h"
#include "mle/core/ConCmd.h"
#include "mle/core/Consts.h"
#include "mle/core/Service.h"
#include "mle/input/Event.h"
#include "mle/lua/TableWriter.h"
#include "mle/math/Types.h"
#include "mle/utils/Color.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
class Lua;
class UI;
struct FramePacket;

namespace ui {
/// A screen stays open as long as this lives.
class ScreenHnd final {
  public:
    MLE_NO_COPY(ScreenHnd)

    ScreenHnd() = default;
    ScreenHnd(ScreenHnd&& other) noexcept :
        module_(std::exchange(other.module_, {})),
        opened_(other.opened_) {}
    ScreenHnd& operator=(ScreenHnd&& other) noexcept {
        if (this != &other) {
            close();
            module_ = std::exchange(other.module_, {});
            opened_ = other.opened_;
        }
        return *this;
    }
    ~ScreenHnd() { close(); }

    /// Does nothing when somebody else has opened the same screen again since then.
    void close();

  private:
    friend class mle::UI;
    ScreenHnd(std::string module, u32 opened) :
        module_(std::move(module)),
        opened_(opened) {}

  private:
    std::string module_;
    u32 opened_ = 0;  // Every opening has another number.
};
}  // namespace ui

/// The screens of a game. A screen is a Lua function that returns a table, see docs/ui.md. Belongs to the main thread.
///
/// main_menu_ = UI::i().open("ui/main_menu");
/// UI::i().set("gold", gold);  // Lua reads it as live.gold
class UI final {
    MLE_SERVICE(UI)

  public:
    struct CreateInfo {
        Lua* lua = nullptr;  ///< Has to live longer.
    };
    using CI = CreateInfo;

    void init(const CI& ci);
    void shutdown();

    /// Shows what <module>.lua returns, over the screens that are open already, as long as the handle lives. When the file is wrong, there is
    /// a message, and the screen comes as soon as it is right. A screen is open once, and whoever opens it last owns it. Scripts can do it too,
    /// with ui.open("ui/pause") and ui.close().
    [[nodiscard]] ui::ScreenHnd open(const std::string& module);

    /// Lua reads it as live.<name>. Call it in every update: what is the same as last time only costs a comparison. Takes a value, a function
    /// that writes a table, or a list and a function that writes one item, like lua::TableWriter::put().
    template <typename... Args>
    void set(std::string_view name, Args&&... args) {
        lua::Record& record = recordOf(name);
        if (record.set(std::forward<Args>(args)...)) {
            core_->set(name, record);
        }
    }

    /// An element with `view = name` for something that C++ draws, and what the player does with it. Changes in every turn. nullptr when it cannot
    /// be seen, then nobody has to draw it.
    [[nodiscard]] const ui::View* view(std::string_view name) { return views_.find(name, *core_); }

    /// For hundreds of small things over the world, from Layer::draw()
    [[nodiscard]] ui::Painter& painter();
    /// One of the theme, like "red400" or "black/50". White, and a message, when there is none like that. Not for every frame: keep it.
    [[nodiscard]] Color color(std::string_view name) const;

    // For the main loop, in this order
    /// The size of the window in pixels, and how much larger than usual the system wants text to be.
    void resize(vec2u window, f32 desktop_scale);
    /// Between Input::begin() and update(), and after the terminal. What the player does with the UI is consumed, so the game does not get it.
    void handle(std::span<input::Event> events);
    /// After the game has set its data, and after Input::end(). dt: seconds
    void update(f32 dt);
    /// Puts everything that can be seen into the packet, after the layers. Without a graphics card it does nothing.
    void draw(FramePacket& packet);
    /// Something moves, so there should be an update for every picture of the screen.
    [[nodiscard]] bool moving() const;
    /// Everything is described and read again, because files have changed. State and places in scroll areas stay.
    void runAll();

  private:
    friend class ui::ScreenHnd;
    friend class TestUI;

    void close(const std::string& module, u32 opened);
    lua::Record& recordOf(std::string_view name);

    /// How many pixels a unit has. One when the window has 1920 x 1080
    [[nodiscard]] f32 pixels() const;
    [[nodiscard]] vec2f screen() const { return vec2f{window_} / pixels(); }  ///< In units
    void layOut();
    /// Returns whether something looks different.
    bool paint(f32 dt);
    /// A press has to find what is there now, and not what was there when the last picture was painted.
    void refresh();
    void updateTrial(f32 dt);
    /// Nothing moves except a `loop`, and everything can be pressed.
    [[nodiscard]] bool isAtRest() const;
    void readTheme();
    void readLanguages();
    void printLive();

  private:
    static constexpr f32 MAX_SCALE = 1.5F;

    CVar<f32> scale_{"ui.scale", 1.0F, "How large everything in the UI is", {.saved = true, .min = 0.7F, .max = MAX_SCALE, .step = 0.05F}};
    CVar<f32> hud_margin_{"ui.hud_margin",
                          0.02F,
                          "Room between the HUD and the edge of the screen, a part of its size",
                          {.saved = true, .min = 0.0F, .max = 0.1F, .step = 0.01F}};
    CVar<std::string> language_{"ui.language", "en", "Language of all texts", {.saved = true, .named = true}};
    CVar<bool> check_{"ui.check", IS_DEBUG_BUILD, "Finds screens that do not show what is true, once per second"};
    ConCmd live_cmd_{"ui.live", "Lists what scripts can read as live.<name>, and who has set it", [this](const ConArgs&) { printLive(); }};

    Lua* lua_ = nullptr;
    vec2u window_{1920, 1080};
    f32 desktop_scale_ = 1.0F;
    f32 since_check_ = 0.0F;

    ui::Fonts fonts_;
    ui::Images images_;
    ui::Tree tree_;
    ui::Layout layout_{tree_, fonts_, images_};
    ui::Stage stage_{tree_};
    ui::Scrolling scrolling_{tree_};
    ui::Views views_{tree_};
    std::unique_ptr<ui::Keys> keys_;
    std::unique_ptr<ui::LuaCore> core_;
    std::unique_ptr<ui::Field> field_;
    std::unique_ptr<ui::Pointing> pointing_;
    std::unique_ptr<ui::Tooltip> tooltip_;
    std::unique_ptr<ui::Drawing> drawing_;                     // Only with a graphics card
    std::unique_ptr<ui::Painter> painter_;
    vec3f painted_for_{0.0F};                                  // The window, and the pixels of a unit. 0: everything has to be painted anew.
    u32 labels_version_ = 0;                                   // Of Input
    std::map<std::string, lua::Record, std::less<>> records_;  // For set()
};
}  // namespace mle
