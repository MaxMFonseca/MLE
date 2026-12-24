/**
 * @file
 * @brief User Input Management system for handling keyboard and mouse input.
 *
 * This file defines the `KeyListener` and `UserInputManager` classes that provide
 * keyboard and mouse input handling, text input listening, key modifiers,
 * and cursor tracking with normalized coordinates.
 */

#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <utility>

#include "Types.h"
#include "mle/core/Service.h"
#include "mle/math/Types2D.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

// TODO: Maybe run this on a separate thread.
// along with window event handling
namespace mle {
class KeyListener final {
  public:
    using CallbackFn = std::move_only_function<void()>;

  public:
    MLE_NO_COPY_MOVE(KeyListener);

    KeyListener(CallbackFn&& callback, Keybinding kb) :
        callback_(std::move(callback)),
        kb_(kb) {}

    KeyListener(CallbackFn&& callback, Key key, KeyState state = KeyState::PRESSED, KeyModFlags mods = KeyModFlagBits::ANY) :
        KeyListener(std::move(callback), Keybinding{.key = key, .state = state, .mods = mods}) {}

    KeyListener() = default;

    ~KeyListener() { unlisten(); }

    KeyListener& setCallback(CallbackFn&& callback);
    KeyListener& setKey(Key key);
    KeyListener& setState(KeyState state);
    KeyListener& setMods(KeyModFlags mods);
    KeyListener& setKeybinding(Keybinding kb);
    KeyListener& setRepeat(bool enable);
    KeyListener& setAlwaysCall(bool enable);

    [[nodiscard]] auto getKb() const { return kb_; }
    [[nodiscard]] auto getKey() const { return kb_.key; }
    [[nodiscard]] auto getState() const { return kb_.state; }
    [[nodiscard]] auto getMods() const { return kb_.mods; }

    void listen();
    void unlisten();

  private:
    friend UserInputManager;
    [[nodiscard]] bool checkMods(bool shift, bool ctrl, bool alt) const;
    [[nodiscard]] bool tryCall(bool shift, bool ctrl, bool alt, bool text_active);
    void call() { callback_(); }

  private:
    CallbackFn callback_{};
    Keybinding kb_{};
    bool repeat_ = false;
    bool always_call_ = false;
    bool listening_ = false;
    std::shared_ptr<const char> lifetime_token_ = std::make_shared<const char>(0);
};

class TextListener final {
  public:
    using CallbackFn = std::move_only_function<void(char32)>;

  public:
    MLE_NO_COPY_MOVE(TextListener);

    explicit TextListener(CallbackFn&& callback) :
        callback_(std::move(callback)) {}

    TextListener() = default;

    ~TextListener() { unlisten(); }

    TextListener& setCallback(CallbackFn&& callback);

    void listen();
    void unlisten();

  private:
    friend UserInputManager;
    void call(char32 codepoint) { callback_(codepoint); }

  private:
    CallbackFn callback_{};
};

class ScrollListener final {
  public:
    using CallbackFn = std::move_only_function<void(f32)>;

  public:
    MLE_NO_COPY_MOVE(ScrollListener);

    explicit ScrollListener(CallbackFn&& callback) :
        callback_(std::move(callback)) {}

    ScrollListener() = default;

    ~ScrollListener() { unlisten(); }

    ScrollListener& setCallback(CallbackFn&& callback);
    ScrollListener& setAlwaysCall(bool enable);

    void listen();
    void unlisten();

  private:
    friend UserInputManager;
    void call(f32 offset) { callback_(offset); }

  private:
    CallbackFn callback_{};
    bool always_call_ = false;
    bool listening_ = false;
    std::shared_ptr<const char> lifetime_token_ = std::make_shared<const char>(0);
};

class UserInputManager {
    MLE_SERVICE(UserInputManager)

  public:
    void init() {}
    void shutdown() {}

    void update();
    void lateUpdate();

    [[nodiscard]] Expected<vec2f> getCursorPos() const;
    [[nodiscard]] Expected<vec2f> getCursorPosNormalized() const;
    [[nodiscard]] Expected<vec2f> getCursorDelta() const;
    [[nodiscard]] Expected<f32> getScrollOffset() const;

    [[nodiscard]] KeyState getState(Key key) const;
    bool isPressed(Key key) const;
    bool isReleased(Key key) const;
    bool isDown(Key key) const;

    bool isCursorInside(const Rectf& rect);
    bool isCursorInsideNormalized(const Rectf& rect);

    bool isCtrl() const { return ctrl_; }
    bool isShift() const { return shift_; }
    bool isAlt() const { return alt_; }

  private:
    friend Window;
    friend KeyListener;
    friend TextListener;
    friend ScrollListener;

    void setCursorPos(const vec2d& pos);
    void setScrollOffset(f64 offset);

    void setPressed(Key key);
    void setReleased(Key key);

    void pushChar(char32 codepoint);

    void listenKey(KeyListenerRef listener);
    void unlistenKey(KeyListenerRef listener);

    void listenText(TextListenerRef listener);
    void unlistenText(TextListenerRef listener);

    void listenScroll(ScrollListenerRef listener);
    void unlistenScroll(ScrollListenerRef listener);

    void setMouseInsideWindow(bool inside);

  private:
    std::vector<std::tuple<Key, KeyState, Stopwatch>> active_keys_;
    std::unordered_map<u32, std::vector<KeyListenerRef>> listeners_;
    std::vector<TextListenerRef> text_listeners_;
    std::vector<ScrollListenerRef> scroll_listeners_;
    std::vector<Key> text_input_;

    bool shift_ = false;
    bool ctrl_ = false;
    bool alt_ = false;

    bool mouse_inside_window_ = true;

    vec2f cursor_pos_ = {nan<f32>(), nan<f32>()};
    vec2f cursor_pos_prev_ = {nan<f32>(), nan<f32>()};
    vec2f cursor_pos_delta_{0};

    vec2f cursor_pos_normalized_ = {nan<f32>(), nan<f32>()};
    vec2f cursor_pos_delta_normalized_ = {nan<f32>(), nan<f32>()};

    f32 scroll_offset_ = 0.0;
    f32 scroll_offset_next_ = 0.0;

    f32 key_repeat_delay_s_ = 0.5F;
};
}  // namespace mle
