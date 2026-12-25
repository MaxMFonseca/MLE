#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "TestUtils.h"
#include "mle/core/Threads.h"
#include "mle/input/Input.h"
#include "mle/window/Window.h"

using input::Source;

namespace {
/// A gamepad that SDL cannot tell from a real one.
class VirtualPad final {
  public:
    MLE_NO_COPY_MOVE(VirtualPad)

    explicit VirtualPad(u16 vendor, u16 product) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.vendor_id = vendor;
        desc.product_id = product;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.button_mask = (1U << SDL_GAMEPAD_BUTTON_COUNT) - 1;  // NOLINT(bugprone-signed-bitwise) An enum of a C library
        desc.axis_mask = (1U << SDL_GAMEPAD_AXIS_COUNT) - 1;      // NOLINT(bugprone-signed-bitwise) An enum of a C library
        desc.userdata = this;
        desc.Rumble = [](void* self, u16 low, u16 high) {
            as<VirtualPad*>(self)->rumble = {low, high};
            return true;
        };
        id_ = SDL_AttachVirtualJoystick(&desc);
        hnd_ = SDL_OpenJoystick(id_);
        EXPECT_NE(hnd_, nullptr) << SDL_GetError();
        axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_JOYSTICK_AXIS_MIN);
        axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MIN);
    }
    ~VirtualPad() { unplug(); }

    void unplug() {
        if (hnd_ != nullptr) {
            SDL_CloseJoystick(std::exchange(hnd_, nullptr));
            SDL_DetachVirtualJoystick(id_);
        }
    }

    void press(int button) { EXPECT_TRUE(SDL_SetJoystickVirtualButton(hnd_, button, true)); }
    void release(int button) { EXPECT_TRUE(SDL_SetJoystickVirtualButton(hnd_, button, false)); }
    void axis(int axis, int value) { EXPECT_TRUE(SDL_SetJoystickVirtualAxis(hnd_, axis, as<i16>(value))); }

    std::pair<u16, u16> rumble{};

  private:
    SDL_JoystickID id_ = 0;
    SDL_Joystick* hnd_ = nullptr;
};

class GamepadsTest : public ::testing::Test {
  protected:
    static void SetUpTestSuite() { threads::setCurrent(ThreadRole::MAIN, "main"); }

    GamepadsTest() {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
        window_.emplace(Window::CI{.title = "Test"});
        EXPECT_EQ(window_->result(), Result::OK) << Window::error();
    }

    /// Everything that happens in the next update: "+pad:a =pad:lstick"
    static std::string update() {
        Window::i().poll();
        Input::i().begin();
        std::string ret;
        for (const auto& event : Input::i().events()) {
            if (input::isPad(event.source)) {
                ret += fmt::format("{}{}{}", ret.empty() ? "" : " ", std::string_view{"+*-="}[as<usize>(event.type)], event.source);
            }
        }
        return ret;
    }

    static constexpr u16 MICROSOFT = 0x045E;
    static constexpr u16 XBOX_ONE = 0x02EA;
    static constexpr u16 SONY = 0x054C;
    static constexpr u16 PS5 = 0x0CE6;

  private:
    ServiceScope<Input> input_;
    std::optional<ServiceScope<Window>> window_;
};
}  // namespace

TEST_F(GamepadsTest, ButtonsAndSticks) {
    VirtualPad pad{MICROSOFT, XBOX_ONE};
    EXPECT_EQ(update(), "");
    pad.press(SDL_GAMEPAD_BUTTON_SOUTH);
    pad.press(SDL_GAMEPAD_BUTTON_DPAD_UP);
    EXPECT_EQ(update(), "+pad:a +pad:up");
    pad.release(SDL_GAMEPAD_BUTTON_SOUTH);
    EXPECT_EQ(update(), "-pad:a");

    pad.axis(SDL_GAMEPAD_AXIS_LEFTY, SDL_JOYSTICK_AXIS_MIN);  // For SDL this is up.
    pad.axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MAX);
    EXPECT_EQ(update(), "=pad:lstick =pad:rt");
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), (vec2f{0.0F, 1.0F}));
    EXPECT_EQ(Input::i().value(Source::PAD_RT), (vec2f{1.0F, 0.0F}));
    EXPECT_EQ(update(), "");
}

TEST_F(GamepadsTest, AllOfThemAreOnePlayer) {
    VirtualPad a{MICROSOFT, XBOX_ONE};
    VirtualPad b{SONY, PS5};
    update();
    a.press(SDL_GAMEPAD_BUTTON_SOUTH);
    EXPECT_EQ(update(), "+pad:a");
    b.press(SDL_GAMEPAD_BUTTON_SOUTH);
    EXPECT_EQ(update(), "");
    a.release(SDL_GAMEPAD_BUTTON_SOUTH);
    EXPECT_EQ(update(), "");
    b.release(SDL_GAMEPAD_BUTTON_SOUTH);
    EXPECT_EQ(update(), "-pad:a");

    a.axis(SDL_GAMEPAD_AXIS_LEFTX, 1000);  // Does not rest quite in the middle.
    b.axis(SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MIN);
    update();
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), (vec2f{-1.0F, 0.0F}));
    a.axis(SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MAX);
    b.axis(SDL_GAMEPAD_AXIS_LEFTX, 1000);
    update();
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), (vec2f{1.0F, 0.0F}));
}

TEST_F(GamepadsTest, UnpluggingReleasesWhatWasHeld) {
    VirtualPad pad{MICROSOFT, XBOX_ONE};
    update();
    pad.press(SDL_GAMEPAD_BUTTON_SOUTH);
    pad.axis(SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MAX);
    update();
    EXPECT_TRUE(Input::i().held(Source::PAD_A));
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), (vec2f{1.0F, 0.0F}));
    pad.unplug();
    update();
    EXPECT_FALSE(Input::i().held(Source::PAD_A));
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), vec2f{});
}

TEST_F(GamepadsTest, EverythingRestsWhileAnotherWindowHasTheFocus) {
    const auto focus = [](bool has_focus) {
        SDL_Event event{.type = as<u32>(has_focus ? SDL_EVENT_WINDOW_FOCUS_GAINED : SDL_EVENT_WINDOW_FOCUS_LOST)};
        SDL_PushEvent(&event);
    };
    VirtualPad pad{MICROSOFT, XBOX_ONE};
    update();
    pad.press(SDL_GAMEPAD_BUTTON_SOUTH);
    pad.axis(SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MAX);
    pad.axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MAX);
    update();
    EXPECT_TRUE(Input::i().held(Source::PAD_RT));

    focus(false);
    update();
    pad.axis(SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MAX / 2);  // SDL still tells when something goes back to the middle.
    EXPECT_EQ(update(), "");
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), vec2f{});

    // A stick continues where it is. Buttons have to be pressed again.
    focus(true);
    update();
    EXPECT_NEAR(Input::i().value(Source::PAD_LSTICK).x, 0.5F, 0.001F);
    EXPECT_EQ(Input::i().value(Source::PAD_RT), (vec2f{1.0F, 0.0F}));
    EXPECT_FALSE(Input::i().held(Source::PAD_RT));
    EXPECT_FALSE(Input::i().held(Source::PAD_A));
    pad.release(SDL_GAMEPAD_BUTTON_SOUTH);
    EXPECT_EQ(update(), "");
    pad.press(SDL_GAMEPAD_BUTTON_SOUTH);
    EXPECT_EQ(update(), "+pad:a");

    // A trigger that only knows 0 and 1 was let go in the meantime.
    focus(false);
    update();
    pad.axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MIN);
    update();
    focus(true);
    update();
    pad.axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MAX);
    update();
    EXPECT_TRUE(Input::i().held(Source::PAD_RT));
}

TEST_F(GamepadsTest, LabelsAreForTheOneUsedLast) {
    VirtualPad a{MICROSOFT, XBOX_ONE};
    a.press(SDL_GAMEPAD_BUTTON_SOUTH);  // Somebody may have a real one plugged in.
    a.release(SDL_GAMEPAD_BUTTON_SOUTH);
    update();
    EXPECT_EQ(Input::i().label(Source::PAD_A), "A");
    VirtualPad b{SONY, PS5};
    update();
    EXPECT_EQ(Input::i().label(Source::PAD_A), "A");
    b.axis(SDL_GAMEPAD_AXIS_LEFTX, 5000);
    update();
    EXPECT_EQ(Input::i().label(Source::PAD_A), "A");  // A stick that does not rest quite in the middle is no use.
    const u32 version = Input::i().labelsVersion();
    b.press(SDL_GAMEPAD_BUTTON_SOUTH);
    update();
    EXPECT_EQ(Input::i().label(Source::PAD_A), "Cross");
    EXPECT_NE(Input::i().labelsVersion(), version);

    Input::i().rumble(0.5F, 1.0F, 0.1F);
    EXPECT_EQ(a.rumble, (std::pair<u16, u16>{0, 0}));
    EXPECT_EQ(b.rumble, (std::pair<u16, u16>{0x7FFF, 0xFFFF}));
    Input::i().rumble(0.5F, 1.0F, 0.0005F);  // For SDL, 0 milliseconds would be without an end.
    EXPECT_EQ(b.rumble, (std::pair<u16, u16>{0, 0}));
}
