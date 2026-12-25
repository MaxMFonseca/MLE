#pragma once

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_vulkan.h>

#include <array>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Gamepads.h"
#include "mle/core/CVar.h"
#include "mle/core/Service.h"
#include "mle/math/Types2D.h"

namespace mle {
enum class WindowMode : u8 {
    WINDOWED,
    BORDERLESS,  ///< Covers the display, which stays as the desktop has it.
    EXCLUSIVE,   ///< Covers the display, which gets the size and refresh rate of the settings.
};

enum class CursorMode : u8 {
    NORMAL,
    CONFINED,  ///< It cannot leave the window.
    HIDDEN,
    RELATIVE,  ///< Hidden, and it moves without end. For turning a camera.
};

/// The pictures that every system has.
enum class CursorShape : u8 { ARROW, TEXT, HAND, CROSSHAIR, MOVE, RESIZE_X, RESIZE_Y, RESIZE_NWSE, RESIZE_NESW, WAIT, NOT_ALLOWED, COUNT };

/// The window of the game. What the player does in it goes to Input.
///
/// Every position and size is in pixels, also where the system counts in something else. The main thread owns the window, only state() is for all.
class Window final {
    MLE_SERVICE(Window)

  public:
    struct CreateInfo {
        std::string title{};  ///< Also the name of the program for the system.
    };
    using CI = CreateInfo;

    struct Settings {
        WindowMode mode = WindowMode::BORDERLESS;
        vec2i size{};             ///< WINDOWED: of the window, 0 is the one it had before. EXCLUSIVE: of the display, 0 is the one of the desktop.
        f32 refresh_rate = 0.0F;  ///< EXCLUSIVE: 0 is the highest.
        std::string display{};    ///< Its name. Empty is the primary one.

        bool operator==(const Settings&) const = default;
    };

    struct State {
        vec2u size{1, 1};          ///< Never 0. While the window is minimized it is the one from before.
        f32 pixel_density = 1.0F;  ///< Pixels in one unit of the system.
        f32 scale = 1.0F;          ///< How much larger the system wants text and UI, for example 1.5 on many laptops.
        f32 refresh_rate = 0.0F;   ///< Pictures per second of the display. 0 when the system does not say.
        bool focused = false;
        bool minimized = false;
        bool visible = false;  ///< False when nobody can see any of it, for example because it is minimized or hidden.
        u64 generation = 0;    ///< Another one after every change.

        bool operator==(const State&) const = default;

        /// For the pictures of the window: 0 when nobody would see them.
        [[nodiscard]] vec2u visibleSize() const { return visible ? size : vec2u{}; }
    };

    struct DisplayMode {
        vec2i size{};
        f32 refresh_rate = 0.0F;  ///< 0 when the system does not say.

        bool operator==(const DisplayMode&) const = default;
    };

    struct Display {
        SDL_DisplayID id = 0;
        std::string name;
        DisplayMode desktop;
        f32 scale = 1.0F;
        bool primary = false;
        std::vector<DisplayMode> modes;  ///< For EXCLUSIVE, the largest and fastest first. Some systems have none.
    };

    /// After an error error() has a text for the player.
    Result init(const CI& ci);
    void shutdown();

    /// Why there is no window, when the last init() has failed.
    [[nodiscard]] static const std::string& error() { return error_; }
    /// A box of the system with a message, in front of the window if there is one. Returns when the player has closed it.
    static void showError(const std::string& title, const std::string& text);

    /// Hands everything that has happened to Input. At the start of each update.
    void poll();
    /// True once after the player wanted to close the window. It stays open until somebody stops the game.
    [[nodiscard]] bool takeCloseRequest() { return std::exchange(close_requested_, false); }

    /// The size and everything else about it that changes by itself. For every thread.
    [[nodiscard]] State state() const;

    /// What is there now, however it got there.
    [[nodiscard]] Settings settings() const;
    /// Asks the system for other settings and waits for its answer, which can take a second. When it refuses, everything stays as it was.
    /// The same settings are the CVars window.mode and so on. They show what is there, but for EXCLUSIVE the size and refresh rate that were asked
    /// for, and for BORDERLESS the size of the window without it.
    Result apply(const Settings& settings);
    /// Changes one of the CVars window.* for 15 seconds, because the player may see nothing any more after that. When he has not said "keep" by
    /// then, everything is as it was before the first try. The new value counts at once.
    Result tryOut(std::string_view name, std::string_view value);
    void keep() { trial_.reset(); }
    void undo();
    /// Once in each turn. Returns how many seconds are left of the 15, or nothing when there is nothing to keep.
    std::optional<i32> updateTrial(f32 dt);
    /// For a settings screen.
    [[nodiscard]] static std::vector<Display> displays();
    /// What EXCLUSIVE takes: the size that comes closest, then the refresh rate that comes closest, where 0 is the highest. Null when there are none.
    [[nodiscard]] static const SDL_DisplayMode* closestMode(std::span<const SDL_DisplayMode> modes, vec2i size, f32 refresh_rate);

    void setTitle(const std::string& title);
    /// Four bytes for each pixel: red, green, blue, alpha.
    Result setIcon(std::span<const u8> pixels, vec2i size);

    /// CONFINED and RELATIVE pause while another window has the focus.
    void setCursorMode(CursorMode mode);
    /// For somebody who plays with keys: nobody sees it, in whatever mode it is.
    void hideCursor(bool is_hidden);
    void setCursor(CursorShape shape);
    /// Moves as smoothly as the one of the system. Pixels as for setIcon(), and the one of them that points. When it changes, not in every update.
    Result setCursor(std::span<const u8> pixels, vec2i size, vec2i hot_spot);

    /// For Input::startText(), stopText() and rumble().
    void startText(const Rectf& area);
    void stopText();
    void rumble(f32 low, f32 high, f32 seconds) const { gamepads_.rumble(low, high, seconds); }

    /// What an event of SDL means for the game, pushed into Input. All its positions become pixels here.
    static void pushInput(const SDL_Event& event, f32 pixel_density);

    /// Extensions that a Vulkan instance needs for createSurface(). Empty when the system has no Vulkan.
    [[nodiscard]] static std::vector<const char*> getRequiredInstanceExtensions();
    [[nodiscard]] Expected<VkSurfaceKHR> createSurface(VkInstance instance) const;
    [[nodiscard]] SDL_Window* getSDLWindow() const { return window_; }

  private:
    /// Sends the request of apply() and waits.
    Result request(const Settings& settings);
    /// Size and place of the window when it covers nothing. In the middle of the display, and never larger than it.
    void place(const Display& display, vec2i size);
    /// Window managers answer when they like, and some never do.
    [[nodiscard]] bool waitFor(WindowMode mode);

    [[nodiscard]] Settings fromCVars() const;
    void showCVars(const Settings& settings);
    void applyCVars();
    /// The other direction: what the system or the player has changed.
    void updateCVars();
    /// The sizes and refresh rates that a settings screen offers
    void updateChoices();
    void updateState();

  private:
    static inline std::string error_;

    SDL_Window* window_ = nullptr;
    Gamepads gamepads_;
    bool close_requested_ = false;
    vec2i windowed_size_{};  // The last one when it did not cover the display. Not every system remembers it.

    CursorMode cursor_mode_ = CursorMode::NORMAL;
    bool is_cursor_hidden_ = false;
    std::array<SDL_Cursor*, as<usize>(CursorShape::COUNT)> system_cursors_{};  // SDL frees them.
    SDL_Cursor* own_cursor_ = nullptr;
    Recti text_area_;

    CVar<WindowMode> mode_{"window.mode", WindowMode::BORDERLESS, "windowed, borderless or exclusive", {.saved = true}};
    CVar<std::string> size_{
        "window.size", "", "Pixels of the window, or of the display in exclusive mode: 1920 x 1080. Empty is up to the game", {.saved = true}};
    CVar<f32> refresh_rate_{"window.refresh_rate", 0.0F, "In exclusive mode. 0 is the highest", {.saved = true, .min = 0.0F, .max = 1000.0F}};
    CVar<std::string> display_{"window.display", "", "Name of the display. Empty is the primary one", {.saved = true}};
    Settings shown_;                      // What updateCVars() has left in them. Anything else is a wish of the player.
    std::optional<Settings> unanswered_;  // What was there when the system had not yet done what init() has asked for.

    struct Trial {
        Settings before;  // Of the CVars
        vec2i windowed_size{};
        f32 seconds = 0.0F;
    };
    std::optional<Trial> trial_;

    mutable std::mutex mutex_;
    State state_;  // Written by the main thread, and only with the lock.
};
}  // namespace mle
