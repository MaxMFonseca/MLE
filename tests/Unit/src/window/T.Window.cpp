#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../input/SourceOf.h"
#include "TestUtils.h"
#include "mle/core/Console.h"
#include "mle/core/Threads.h"
#include "mle/input/Input.h"
#include "mle/utils/File.h"
#include "mle/window/Window.h"

using input::EventType;
using input::KeyModFlagBits;
using input::Source;

namespace {
/// A window on a display of SDL that exists only in memory: 1024x768, and it cannot change its mode.
class WindowTest : public ::testing::Test {
  public:
    static void SetUpTestSuite() { threads::setCurrent(ThreadRole::MAIN, "main"); }

    WindowTest() { Console::i().loadSettings(dir_ / "settings.cfg"); }
    ~WindowTest() override { Console::i().reset(); }

  protected:
    void start() {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");  // SDL forgets it when it stops.
        window_.emplace(Window::CI{.title = "Test"});
        ASSERT_EQ(window_->result(), Result::OK) << Window::error();
    }
    void stop() { window_.reset(); }

    /// Like one update of the main loop.
    static void update() {
        Console::i().dispatchChanges();
        Window::i().poll();
        Input::i().begin();
    }

    /// What the player sees: "windowed 800x600"
    static std::string window() {
        const vec2u size = Window::i().state().size;
        return fmt::format("{} {}x{}", toLower(enumName(Window::i().settings().mode)), size.x, size.y);
    }

    /// Whether the settings file has this line now. Defaults are not in it.
    [[nodiscard]] bool saved(std::string_view line) const {
        EXPECT_EQ(Console::i().saveSettings(), Result::OK);
        return readFileString(dir_ / "settings.cfg")->contains(line);
    }

  private:
    TempDir dir_;
    ServiceScope<Input> input_;
    std::optional<ServiceScope<Window>> window_;
};

/// What Input gets out of events of SDL, with two pixels in one unit of the system.
std::vector<input::Event> convert(const std::vector<SDL_Event>& events) {
    threads::setCurrent(ThreadRole::MAIN, "main");
    const ServiceScope<Input> input;
    for (const SDL_Event& event : events) {
        Window::pushInput(event, 2.0F);
    }
    Input::i().begin();
    return {Input::i().events().begin(), Input::i().events().end()};
}

SDL_Event keyEvent(bool down, SDL_Scancode scancode, SDL_Keycode key, SDL_Keymod mod = SDL_KMOD_NONE, u16 raw = 0) {
    SDL_Event event{.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP};
    event.key.scancode = scancode;
    event.key.key = key;
    event.key.mod = mod;
    event.key.raw = raw;
    event.key.down = down;
    return event;
}

SDL_Event buttonEvent(bool down, int button) {
    SDL_Event event{.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP};
    event.button.button = as<u8>(button);
    event.button.down = down;
    event.button.clicks = 2;
    return event;
}

SDL_DisplayMode displayMode(int w, int h, f32 refresh_rate, f32 pixel_density = 1.0F) {
    SDL_DisplayMode mode{};
    mode.w = w;
    mode.h = h;
    mode.refresh_rate = refresh_rate;
    mode.pixel_density = pixel_density;
    return mode;
}
}  // namespace

TEST(WindowInput, EverythingIsInPixels) {
    SDL_Event event{.type = SDL_EVENT_MOUSE_MOTION};
    event.motion.x = 10.5F;
    event.motion.y = 20.0F;
    event.motion.xrel = 1.0F;
    event.motion.yrel = -2.0F;
    const auto events = convert({event});
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].type, EventType::CURSOR);
    EXPECT_EQ(events[0].cursor, (vec2f{21.0F, 40.0F}));
    EXPECT_EQ(events[0].value, (vec2f{2.0F, -4.0F}));
}

TEST(WindowInput, AKeyIsItsPlaceAndItsLetter) {
    // On a French keyboard.
    const auto events =
        convert({keyEvent(true, SDL_SCANCODE_W, SDLK_Z, SDL_KMOD_RCTRL | SDL_KMOD_LSHIFT | SDL_KMOD_CAPS), keyEvent(false, SDL_SCANCODE_W, SDLK_Z)});
    ASSERT_EQ(events.size(), 2U);
    EXPECT_EQ(events[0].type, EventType::PRESS);
    EXPECT_EQ(events[0].source, input::sourceFrom("w"));
    EXPECT_EQ(events[0].letter, U'z');
    EXPECT_EQ(events[0].mods, KeyModFlagBits::CTRL | KeyModFlagBits::SHIFT);
    EXPECT_EQ(events[1].type, EventType::RELEASE);
    EXPECT_EQ(events[1].source, input::sourceFrom("w"));
    EXPECT_TRUE(events[1].mods.none());
}

TEST(WindowInput, KeysThatWriteNothingHaveNoLetter) {
    for (const SDL_Keycode key : {SDLK_RETURN, SDLK_DELETE, SDLK_F1, SDLK_LEFT, SDLK_LSHIFT, SDLK_LEFT_TAB, SDLK_UNKNOWN}) {
        const auto events = convert({keyEvent(true, SDL_SCANCODE_A, key)});
        ASSERT_EQ(events.size(), 1U);
        EXPECT_EQ(events[0].letter, U'\0') << key;
    }
}

TEST(WindowInput, AKeyThatSDLDoesNotKnowIsItsCode) {
    const auto unknown = [](bool down, u16 raw) { return keyEvent(down, SDL_SCANCODE_UNKNOWN, SDLK_UNKNOWN, SDL_KMOD_NONE, raw); };
    const auto events = convert({unknown(true, 200), unknown(true, 201), unknown(false, 200)});
    ASSERT_EQ(events.size(), 3U);
    EXPECT_EQ(events[0].source, input::sourceFrom("system_key:200"));
    EXPECT_EQ(events[1].source, input::sourceFrom("system_key:201"));
    EXPECT_EQ(events[2].type, EventType::RELEASE);
    EXPECT_EQ(events[2].source, input::sourceFrom("system_key:200"));
}

TEST(WindowInput, MouseButtons) {
    for (const auto& [button, name] : {std::pair{SDL_BUTTON_LEFT, "mouse_left"},
                                       {SDL_BUTTON_MIDDLE, "mouse_middle"},
                                       {SDL_BUTTON_RIGHT, "mouse_right"},
                                       {SDL_BUTTON_X1, "mouse_4"},
                                       {SDL_BUTTON_X2, "mouse_5"},
                                       {8, "mouse_8"}}) {
        const auto events = convert({buttonEvent(true, button), buttonEvent(false, button)});
        ASSERT_EQ(events.size(), 2U);
        EXPECT_EQ(events[0].source, input::sourceFrom(name));
        EXPECT_EQ(events[0].value.x, 2.0F);
        EXPECT_EQ(events[1].type, EventType::RELEASE);
    }
    EXPECT_TRUE(convert({buttonEvent(true, 200)}).empty());  // Some mice have a lot of them.
}

TEST(WindowInput, TheWheelHasTwoAxes) {
    SDL_Event event{.type = SDL_EVENT_MOUSE_WHEEL};
    event.wheel.x = -1.0F;
    event.wheel.y = 0.5F;
    const auto events = convert({event});
    ASSERT_EQ(events.size(), 2U);
    EXPECT_EQ(events[0].source, Source::WHEEL);
    EXPECT_EQ(events[0].value.x, 0.5F);
    EXPECT_EQ(events[1].source, Source::WHEEL_X);
    EXPECT_EQ(events[1].value.x, -1.0F);
}

TEST(WindowInput, TextAndCompositions) {
    SDL_Event text{.type = SDL_EVENT_TEXT_INPUT};
    text.text.text = "ж";
    SDL_Event editing{.type = SDL_EVENT_TEXT_EDITING};
    editing.edit.text = "にほ";
    editing.edit.start = 1;
    editing.edit.length = 2;
    const auto events = convert({editing, text, SDL_Event{.type = SDL_EVENT_WINDOW_FOCUS_LOST}});
    ASSERT_EQ(events.size(), 4U);
    EXPECT_EQ(events[0].type, EventType::COMPOSITION);
    EXPECT_EQ(events[0].text, "にほ");
    EXPECT_EQ(events[0].value, (vec2f{1.0F, 2.0F}));
    EXPECT_EQ(events[1].type, EventType::TEXT);
    EXPECT_EQ(events[1].text, "ж");
    EXPECT_EQ(events[2].type, EventType::COMPOSITION);
    EXPECT_EQ(events[2].text, "");  // The half word is gone.
    EXPECT_EQ(events[3].type, EventType::RELEASE);
}

TEST(Window, FindsTheClosestDisplayMode) {
    const std::array modes = {displayMode(2560, 1440, 144.0F), displayMode(2560, 1440, 60.0F),  displayMode(1920, 1080, 120.0F),
                              displayMode(1920, 1080, 60.0F),  displayMode(1920, 1080, 59.94F), displayMode(400, 300, 60.0F, 2.0F)};
    const auto closest = [&](vec2i size, f32 rate) {
        const SDL_DisplayMode* mode = Window::closestMode(modes, size, rate);
        return fmt::format("{}x{} at {}", mode->w, mode->h, mode->refresh_rate);
    };
    EXPECT_EQ(closest({1920, 1080}, 0.0F), "1920x1080 at 120");
    EXPECT_EQ(closest({1920, 1080}, 60.0F), "1920x1080 at 60");
    EXPECT_EQ(closest({1920, 1080}, 144.0F), "1920x1080 at 120");
    EXPECT_EQ(closest({1920, 1200}, 59.0F), "1920x1080 at 59.94");  // The size counts more.
    EXPECT_EQ(closest({7680, 4320}, 0.0F), "2560x1440 at 144");
    EXPECT_EQ(closest({800, 600}, 0.0F), "400x300 at 60");  // This is what it has in pixels.
    EXPECT_EQ(Window::closestMode({}, {1920, 1080}, 60.0F), nullptr);
}

TEST_F(WindowTest, StartsAndStopsAsOftenAsYouLike) {
    for (int i = 0; i < 3; ++i) {
        start();
        update();
        EXPECT_EQ(window(), "borderless 1024x768");
        EXPECT_TRUE(Window::i().state().focused);
        EXPECT_EQ(SDL_GetWindowFlags(Window::i().getSDLWindow()) & SDL_WINDOW_HIDDEN, 0U);
        stop();
        EXPECT_FALSE(Window::running());
    }
}

TEST_F(WindowTest, WithoutADisplayThereIsAnError) {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "no such driver");
    {
        const ServiceScope<Window> window{Window::CI{.title = "Test"}};
        EXPECT_EQ(window.result(), Result::FAILED_TO_CREATE);
        EXPECT_FALSE(Window::running());
        EXPECT_NE(Window::error().find("no such driver"), std::string::npos) << Window::error();
    }
    start();
}

TEST_F(WindowTest, WithoutVulkanThereIsStillAWindow) {
    start();
    EXPECT_TRUE(Window::getRequiredInstanceExtensions().empty());
    EXPECT_FALSE(Window::i().createSurface(nullptr).has_value());
}

TEST_F(WindowTest, AModeThatTheSystemRefusesChangesNothing) {
    start();
    for (const Window::Settings& before : {Window::Settings{.mode = WindowMode::BORDERLESS}, {.mode = WindowMode::WINDOWED, .size = {640, 480}}}) {
        ASSERT_EQ(Window::i().apply(before), Result::OK);
        update();
        const auto old_settings = Window::i().settings();
        const auto old_state = Window::i().state();
        EXPECT_EQ(Window::i().apply({.mode = WindowMode::EXCLUSIVE, .size = {800, 600}}), Result::UNSUPPORTED);
        update();
        EXPECT_EQ(Window::i().settings(), old_settings);
        EXPECT_EQ(Window::i().state(), old_state);

        // The same in the console, which shows what is there afterwards.
        EXPECT_EQ(Console::i().run("window.mode exclusive"), Result::OK);
        EXPECT_TRUE(saved("window.mode = exclusive"));
        update();
        EXPECT_EQ(Window::i().settings(), old_settings);
        EXPECT_EQ(Window::i().state(), old_state);
        EXPECT_FALSE(saved("window.mode = exclusive"));
    }
}

TEST_F(WindowTest, SettingsSurviveARestart) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    EXPECT_TRUE(saved("window.mode = windowed\nwindow.size = 640 x 480\n"));
    stop();
    start();
    EXPECT_EQ(window(), "windowed 640x480");

    // The size of the window is still known when the game was closed in fullscreen.
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::BORDERLESS}), Result::OK);
    stop();
    start();
    EXPECT_EQ(window(), "borderless 1024x768");
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED}), Result::OK);
    EXPECT_EQ(window(), "windowed 640x480");
}

TEST_F(WindowTest, LeavingFullscreenBringsTheWindowBack) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    EXPECT_EQ(window(), "windowed 640x480");
    SDL_SetWindowPosition(Window::i().getSDLWindow(), 50, 60);

    ASSERT_EQ(Window::i().apply({.mode = WindowMode::BORDERLESS}), Result::OK);
    EXPECT_EQ(window(), "borderless 1024x768");
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED}), Result::OK);
    EXPECT_EQ(window(), "windowed 640x480");
    vec2i pos{};
    SDL_GetWindowPosition(Window::i().getSDLWindow(), &pos.x, &pos.y);
    EXPECT_EQ(pos, (vec2i{50, 60}));
}

TEST_F(WindowTest, AWindowFitsOnItsDisplay) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {5000, 5000}}), Result::OK);
    EXPECT_EQ(window(), "windowed 1024x768");
}

TEST_F(WindowTest, WithoutItsDisplayItIsOnThePrimaryOne) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}, .display = "Sold last year"}), Result::OK);
    EXPECT_EQ(Window::i().settings().display, "");
}

TEST_F(WindowTest, SettingsOfAnotherComputerDoNoHarm) {
    std::array<std::string, 7> args = {"game", "--window.mode", "exclusive", "--window.display", "Sold last year", "--window.size", "7680 x 4320"};
    std::array<char*, args.size()> argv{};
    std::ranges::transform(args, argv.begin(), [](std::string& arg) { return arg.data(); });
    Console::i().parseArgs(argv.size(), argv.data());
    start();
    update();
    EXPECT_EQ(window(), "windowed 768x576");
}

TEST_F(WindowTest, TheConsoleChangesTheWindow) {
    start();
    EXPECT_EQ(Console::i().run("window.mode windowed"), Result::OK);
    EXPECT_EQ(Console::i().run("window.size 700 x 500"), Result::OK);
    update();
    EXPECT_EQ(window(), "windowed 700x500");
    EXPECT_EQ(Console::i().run("window.size 700x400"), Result::OK);
    update();
    EXPECT_EQ(window(), "windowed 700x400");

    // The size stays the one of the window while it covers the display.
    EXPECT_EQ(Console::i().run("window.mode borderless"), Result::OK);
    update();
    EXPECT_EQ(window(), "borderless 1024x768");
    EXPECT_EQ(Console::i().run("window.mode windowed"), Result::OK);
    update();
    EXPECT_EQ(window(), "windowed 700x400");
}

TEST_F(WindowTest, ASizeSetInBorderlessIsForTheWindowLater) {
    start();
    ASSERT_EQ(window(), "borderless 1024x768");
    for (const auto* line : {"window.size 700 x 500", "window.mode windowed"}) {
        EXPECT_EQ(Console::i().run(line), Result::OK);
        update();
        update();
    }
    EXPECT_EQ(window(), "windowed 700x500");
}

TEST_F(WindowTest, ATextThatIsNoSizeChangesNothing) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    for (const auto* text : {"large", "640", "640 x", "x 480", "640 x 480 x 2", "-640 x 480", "0 x 480", "640.5 x 480", "99999999999 x 480"}) {
        EXPECT_EQ(Console::i().run(fmt::format("window.size {}", text)), Result::OK);
        update();
        EXPECT_EQ(window(), "windowed 640x480") << text;
        EXPECT_EQ(Console::i().find("window.size")->toString(), "640 x 480") << text;
    }
}

TEST_F(WindowTest, ASettingsPageOffersWhatFitsTheDisplay) {
    start();
    using Texts = std::vector<std::string>;
    EXPECT_EQ(Console::i().find("window.size")->info().choices, (Texts{"1024 x 768"}));
    EXPECT_EQ(Console::i().find("window.refresh_rate")->info().choices, (Texts{"0"}));
    EXPECT_EQ(Console::i().find("window.display")->info().choices, (Texts{""})) << "the primary one, and there is no other";
}

/// Two tries, and the first one has left the fullscreen mode.
TEST_F(WindowTest, ATryRemembersTheSizeForLaterToo) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    update();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::BORDERLESS}), Result::OK);
    update();
    // As in fullscreen. The display of the tests has no modes for that.
    Window::i().shown_ = {.mode = WindowMode::EXCLUSIVE, .size = {1024, 768}};
    ASSERT_EQ(Window::i().size_.set("1024 x 768"), Result::OK);
    ASSERT_EQ(Window::i().mode_.set(WindowMode::EXCLUSIVE), Result::OK);
    ASSERT_EQ(Window::i().tryOut("window.mode", "windowed"), Result::OK);
    ASSERT_EQ(Window::i().tryOut("window.size", "800 x 600"), Result::OK);
    update();
    EXPECT_EQ(Window::i().windowed_size_, (vec2i{800, 600}));
    ASSERT_TRUE(Window::i().trial_);
    EXPECT_EQ(Window::i().trial_->windowed_size, (vec2i{640, 480})) << "undo() cannot go back to fullscreen here";
}

TEST_F(WindowTest, ATryIsOverAfter15Seconds) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    EXPECT_EQ(Window::i().updateTrial(1.0F), std::nullopt);

    ASSERT_EQ(Window::i().tryOut("window.size", "800 x 600"), Result::OK);
    EXPECT_EQ(window(), "windowed 800x600") << "it counts at once";
    update();
    EXPECT_EQ(Window::i().updateTrial(0.5F), 15);
    EXPECT_EQ(Window::i().updateTrial(4.0F), 11);
    EXPECT_EQ(Window::i().updateTrial(10.0F), 1);
    EXPECT_EQ(Window::i().updateTrial(0.6F), std::nullopt);
    update();
    EXPECT_EQ(window(), "windowed 640x480");
    EXPECT_FALSE(saved("800 x 600"));

    ASSERT_EQ(Window::i().tryOut("window.size", "800 x 600"), Result::OK);
    Window::i().keep();
    EXPECT_EQ(Window::i().updateTrial(20.0F), std::nullopt);
    update();
    EXPECT_EQ(window(), "windowed 800x600");
    EXPECT_TRUE(saved("window.size = 800 x 600"));
}

TEST_F(WindowTest, UndoGoesBackToWhatWasThereBeforeTheFirstTry) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    ASSERT_EQ(Window::i().tryOut("window.size", "800 x 600"), Result::OK);
    EXPECT_EQ(Window::i().updateTrial(10.0F), 5);
    ASSERT_EQ(Window::i().tryOut("window.mode", "borderless"), Result::OK);
    EXPECT_EQ(window(), "borderless 1024x768");
    EXPECT_EQ(Window::i().updateTrial(1.0F), 14) << "the new one needs its time too";
    Window::i().undo();
    update();
    EXPECT_EQ(window(), "windowed 640x480");
    EXPECT_EQ(Window::i().updateTrial(1.0F), std::nullopt);
}

TEST_F(WindowTest, ATryThatChangesNothingIsNone) {
    start();
    EXPECT_EQ(Window::i().tryOut("window.mode", "exclusive"), Result::OK) << "this display cannot do it";
    EXPECT_EQ(Window::i().tryOut("window.size", "800 x 600"), Result::OK) << "for the window later";
    EXPECT_EQ(Window::i().updateTrial(1.0F), std::nullopt);
    EXPECT_NE(Window::i().tryOut("window.mode", "large"), Result::OK);
    EXPECT_NE(Window::i().tryOut("ui.scale", "1"), Result::OK);
    EXPECT_EQ(window(), "borderless 1024x768");
}

TEST_F(WindowTest, ATryIsNotForTheNextStart) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    ASSERT_EQ(Window::i().tryOut("window.size", "800 x 600"), Result::OK);
    stop();
    start();
    EXPECT_EQ(window(), "windowed 640x480");
}

TEST_F(WindowTest, AHugeSizeFitsTheDisplay) {
    start();
    EXPECT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    EXPECT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {2'147'483'647, 2'147'483'647}}), Result::OK);
    EXPECT_EQ(window(), "windowed 1024x768");
}

TEST_F(WindowTest, AWishIsNotLostWhenTheWindowChangesFirst) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    EXPECT_EQ(Console::i().run("window.mode borderless"), Result::OK);
    SDL_SetWindowPosition(Window::i().getSDLWindow(), 50, 60);
    Window::i().poll();
    update();
    EXPECT_EQ(window(), "borderless 1024x768");
}

TEST_F(WindowTest, ThePlayerChangesTheWindow) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    const u64 generation = Window::i().state().generation;
    for (const vec2i size : {vec2i{650, 490}, {660, 500}, {600, 400}}) {  // Pulls at a corner.
        SDL_SetWindowSize(Window::i().getSDLWindow(), size.x, size.y);
        update();
        EXPECT_EQ(Window::i().state().size, vec2u{size});
        update();
        EXPECT_EQ(Window::i().settings().size, size);  // The settings have learned it and do not change it back.
    }
    EXPECT_EQ(Window::i().state().generation, generation + 3);
}

TEST_F(WindowTest, TheWishToCloseIsReportedOnce) {
    start();
    EXPECT_FALSE(Window::i().takeCloseRequest());
    SDL_Event event{.type = SDL_EVENT_QUIT};
    SDL_PushEvent(&event);
    update();
    EXPECT_TRUE(Window::i().takeCloseRequest());
    EXPECT_FALSE(Window::i().takeCloseRequest());
}

TEST_F(WindowTest, HandsEventsToInput) {
    start();
    update();
    const Source w = sourceOf("w");
    SDL_Event event = keyEvent(true, SDL_SCANCODE_W, SDLK_W);
    SDL_PushEvent(&event);
    update();
    EXPECT_TRUE(Input::i().held(w));

    event = {.type = SDL_EVENT_WINDOW_FOCUS_LOST};
    SDL_PushEvent(&event);
    update();
    EXPECT_FALSE(Input::i().held(w));

    const u32 labels = Input::i().labelsVersion();
    event = {.type = SDL_EVENT_KEYMAP_CHANGED};
    SDL_PushEvent(&event);
    update();
    EXPECT_NE(Input::i().labelsVersion(), labels);
}

TEST_F(WindowTest, TextComesOnlyWhenSomebodyWantsIt) {
    start();
    SDL_Window* window = Window::i().getSDLWindow();
    EXPECT_FALSE(SDL_TextInputActive(window));
    Input::i().startText({10.0F, 20.0F, 30.0F, 40.0F});
    EXPECT_TRUE(SDL_TextInputActive(window));
    SDL_Rect area{};
    SDL_GetTextInputArea(window, &area, nullptr);
    EXPECT_EQ((std::array{area.x, area.y, area.w, area.h}), (std::array{10, 20, 30, 40}));
    Input::i().stopText();
    EXPECT_FALSE(SDL_TextInputActive(window));
}

TEST_F(WindowTest, TheCursorOfTheGame) {
    start();
    const std::vector<u8> pixels(1024, 255);  // 16x16
    EXPECT_EQ(Window::i().setCursor(pixels, {16, 16}, {0, 0}), Result::OK);
    EXPECT_EQ(Window::i().setCursor(pixels, {16, 16}, {8, 8}), Result::OK);
    EXPECT_EQ(Window::i().setCursor(pixels, {16, 17}, {0, 0}), Result::INVALID_ARGUMENT);
    EXPECT_EQ(Window::i().setCursor({}, {0, 0}, {0, 0}), Result::INVALID_ARGUMENT);
    EXPECT_EQ(Window::i().setCursor(pixels, {-16, -16}, {0, 0}), Result::INVALID_ARGUMENT);
    EXPECT_EQ(Window::i().setCursor(pixels, {16, 16}, {16, 0}), Result::UNSUPPORTED);  // Points next to the picture.
    for (int i = 0; i < as<int>(CursorShape::COUNT); ++i) {
        Window::i().setCursor(as<CursorShape>(i));
    }

    Window::i().setCursorMode(CursorMode::RELATIVE);
    EXPECT_TRUE(SDL_GetWindowRelativeMouseMode(Window::i().getSDLWindow()));
    Window::i().setCursorMode(CursorMode::HIDDEN);
    EXPECT_FALSE(SDL_GetWindowRelativeMouseMode(Window::i().getSDLWindow()));
    EXPECT_FALSE(SDL_CursorVisible());
    Window::i().setCursorMode(CursorMode::CONFINED);
    EXPECT_TRUE(SDL_GetWindowMouseGrab(Window::i().getSDLWindow()));
    EXPECT_TRUE(SDL_CursorVisible());
}

TEST_F(WindowTest, DisplaysForASettingsScreen) {
    start();
    const auto displays = Window::displays();
    ASSERT_FALSE(displays.empty());
    EXPECT_EQ(std::ranges::count(displays, true, &Window::Display::primary), 1);
    for (const auto& display : displays) {
        EXPECT_FALSE(display.name.empty());
        EXPECT_GT(display.desktop.size.x, 0);
        EXPECT_GT(display.scale, 0.0F);
    }
}

TEST_F(WindowTest, EveryThreadCanAskForTheState) {
    start();
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
    std::atomic<bool> stop = false;
    std::atomic<int> wrong = 0;
    const auto ask = [&] {
        u64 generation = 0;
        while (!stop) {
            const auto state = Window::i().state();
            wrong += state.size == vec2u{640, 480} || state.size == vec2u{400, 300} ? 0 : 1;
            wrong += state.generation >= generation ? 0 : 1;
            generation = state.generation;
        }
    };
    std::array threads = {std::jthread{ask}, std::jthread{ask}, std::jthread{ask}};
    for (int i = 0; i < 100; ++i) {
        SDL_SetWindowSize(Window::i().getSDLWindow(), i % 2 == 0 ? 400 : 640, i % 2 == 0 ? 300 : 480);
        Window::i().poll();
    }
    stop = true;
    for (auto& thread : threads) {
        thread.join();
    }
    EXPECT_EQ(wrong, 0);
}
