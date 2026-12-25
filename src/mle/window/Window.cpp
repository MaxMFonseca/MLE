#include "Window.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <expected>
#include <functional>
#include <iterator>
#include <memory>
#include <set>
#include <string_view>
#include <tuple>

#include "mle/core/Console.h"
#include "mle/core/Logger.h"
#include "mle/core/Threads.h"
#include "mle/input/Input.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/String.h"

namespace mle {
using input::EventType;
using input::Source;

namespace {
struct SdlFree {
    void operator()(void* memory) const { SDL_free(memory); }
    void operator()(SDL_Surface* surface) const { SDL_DestroySurface(surface); }
};
template <typename T>
using SdlHnd = std::unique_ptr<T, SdlFree>;

vec2i toPixels(vec2i units, f32 density) {
    return glm::round(vec2f{units} * density);
}
vec2i toUnits(vec2i pixels, f32 density) {
    return glm::round(vec2f{pixels} / density);
}

Window::DisplayMode toMode(const SDL_DisplayMode& mode) {
    return {.size = toPixels({mode.w, mode.h}, mode.pixel_density), .refresh_rate = mode.refresh_rate};
}

std::vector<SDL_DisplayMode> sdlModes(SDL_DisplayID display) {
    int count = 0;
    const SdlHnd<SDL_DisplayMode*> modes{SDL_GetFullscreenDisplayModes(display, &count)};
    std::vector<SDL_DisplayMode> ret;
    for (const SDL_DisplayMode* mode : std::span{modes.get(), as<usize>(count)}) {
        ret.push_back(*mode);
    }
    return ret;
}

/// The one with this name, or else the primary one. There is always at least one.
const Window::Display& findDisplay(std::span<const Window::Display> displays, std::string_view name) {
    if (const auto it = std::ranges::find(displays, name, &Window::Display::name); it != displays.end()) {
        return *it;
    }
    if (!name.empty()) {
        MLE_W("There is no display '{}', the primary one is used", name);
    }
    const auto primary = std::ranges::find(displays, true, &Window::Display::primary);
    return primary == displays.end() ? displays.front() : *primary;
}

SdlHnd<SDL_Surface> toSurface(std::span<const u8> pixels, vec2i size) {
    if (size.x <= 0 || size.y <= 0 || pixels.size() != as<usize>(size.x) * as<usize>(size.y) * 4) {
        MLE_E("{} bytes are no picture of {}x{} pixels with 4 bytes each", pixels.size(), size.x, size.y);
        return nullptr;
    }
    // SDL only reads them.
    return SdlHnd<SDL_Surface>{SDL_CreateSurfaceFrom(size.x, size.y, SDL_PIXELFORMAT_RGBA32, const_cast<u8*>(pixels.data()), size.x * 4)};
}

bool usesDriver(std::string_view name) {
    return name == SDL_GetCurrentVideoDriver();
}

/// Changes a CVar only when it says something else, because each change calls its callback.
template <typename T>
void show(CVar<T>& var, const T& value) {
    if (var.get() != value) {
        std::ignore = var.set(value);
    }
}

/// "1920 x 1080", or nothing for the size that is up to the game
std::string toText(vec2i size) {
    return size == vec2i{} ? std::string{} : fmt::format("{} x {}", size.x, size.y);
}
/// The other way round. Nothing when it is no size.
std::optional<vec2i> toSize(std::string_view text) {
    if (trim(text).empty()) {
        return vec2i{};
    }
    const auto sides = split(text, 'x');
    const auto width = strTo<i32>(trim(sides.front())).value_or(0);
    const auto height = strTo<i32>(trim(sides.back())).value_or(0);
    return sides.size() == 2 && width > 0 && height > 0 ? std::optional{vec2i{width, height}} : std::nullopt;
}
}  // namespace

Result Window::init(const CI& ci) {
    MLE_ASSERT_THREAD(MAIN);
    const auto fail = [](std::string_view what) {
        error_ = fmt::format("{}: {}", what, SDL_GetError());
        MLE_E("{}", error_);
        SDL_Quit();
        return Result::FAILED_TO_CREATE;
    };

    // Text that is being composed appears in the field itself, the list of candidates comes from the system.
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
    // The first two are the defaults. The last one tells what a key of the keypad does right now, with or without Num Lock.
    SDL_SetHint(SDL_HINT_KEYCODE_OPTIONS, "french_numbers,latin_letters,hide_numpad");
    SDL_SetAppMetadata(ci.title.c_str(), nullptr, ci.title.c_str());
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return fail("The system gives no access to a display");
    }
    if (usesDriver("x11")) {
        // Otherwise SDL changes the mode of each display that the window comes across, and Xlib ends the program when one is gone.
        SDL_SetHint(SDL_HINT_VIDEO_MATCH_EXCLUSIVE_MODE_ON_MOVE, "0");
    }

    // It appears when it is ready.
    constexpr SDL_WindowFlags FLAGS = SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    window_ = SDL_CreateWindow(ci.title.c_str(), 1280, 720, FLAGS | SDL_WINDOW_VULKAN);
    if (!window_) {
        // Whoever draws finds out about it too, and can show a message in this one.
        MLE_W("No window for Vulkan: {}", SDL_GetError());
        window_ = SDL_CreateWindow(ci.title.c_str(), 1280, 720, FLAGS);
    }
    const auto all = displays();
    if (!window_ || all.empty()) {
        return fail("The system does not open a window");
    }
    for (const auto& [_, name, desktop, scale, primary, modes] : all) {
        MLE_I("Display '{}': {}x{} at {} Hz, scale {}, {} modes{}", name, desktop.size.x, desktop.size.y, desktop.refresh_rate, scale, modes.size(),
              primary ? ", primary" : "");
    }
    SDL_SetWindowMinimumSize(window_, 320, 180);

    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        MLE_W("No gamepads: {}", SDL_GetError());
    }

    Settings wanted = fromCVars();
    const Display& display = findDisplay(all, wanted.display);
    wanted.display = display.name;
    place(display, wanted.mode == WindowMode::EXCLUSIVE ? vec2i{} : wanted.size);
    const Result res = request(wanted);
    SDL_ShowWindow(window_);
    SDL_SyncWindow(window_);
    if (wanted.mode == WindowMode::WINDOWED) {
        place(display, wanted.size);  // Only now X11 knows how large the title is.
    }
    const Settings now = settings();
    if (!isError(res) && now.mode != wanted.mode) {
        MLE_W("The window is not {} yet", wanted.mode);  // On Wayland it comes with the first picture. Until then the CVars keep the wish.
        unanswered_ = now;
        shown_ = fromCVars();
    } else {
        updateCVars();
    }
    updateState();

    MLE_I("Window: {}x{} pixels, {} with {}", state_.size.x, state_.size.y, now.mode, SDL_GetCurrentVideoDriver());

    for (CVarBase* var : std::initializer_list<CVarBase*>{&mode_, &size_, &refresh_rate_, &display_}) {
        var->onChange([this] { applyCVars(); });
    }
    return Result::OK;
}

void Window::shutdown() {
    if (trial_) {  // Nobody has said that he wants to keep it, so the next start is not with it.
        showCVars(trial_->before);
        trial_.reset();
    }
    gamepads_.close();
    SDL_DestroyWindow(window_);
    SDL_Quit();
}

void Window::showError(const std::string& title, const std::string& text) {
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), text.c_str(), running() ? i().window_ : nullptr)) {
        MLE_W("No box for this message: {}", SDL_GetError());
    }
}

void Window::poll() {
    MLE_ASSERT_THREAD(MAIN);
    const f32 density = state_.pixel_density;
    bool changed = false;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        changed =
            changed || (event.type >= SDL_EVENT_WINDOW_FIRST && event.type <= SDL_EVENT_WINDOW_LAST) || event.type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED;
        switch (event.type) {
            case SDL_EVENT_QUIT:
                close_requested_ = true;
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                setCursorMode(cursor_mode_);  // Without the focus the system may have refused it.
                gamepads_.setFocus(true);
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                pushInput(event, density);
                gamepads_.setFocus(false);
                break;
            case SDL_EVENT_KEYMAP_CHANGED:
                Input::i().changeLabels(Input::i().padType());
                break;
            case SDL_EVENT_GAMEPAD_ADDED:
            case SDL_EVENT_GAMEPAD_REMOVED:
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_UP:
            case SDL_EVENT_GAMEPAD_AXIS_MOTION:
                gamepads_.handle(event);
                break;
            default:
                pushInput(event, density);
                break;
        }
    }
    if (changed) {
        // Otherwise somebody has just asked for something and applyCVars() comes next, or init() still waits for what it has asked for.
        if (fromCVars() == shown_ && settings() != unanswered_) {
            updateCVars();
        }
        updateState();
    }
}

void Window::pushInput(const SDL_Event& event, f32 pixel_density) {
    const auto push = [](input::Event e) { Input::i().push(std::move(e)); };
    switch (event.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            const SDL_KeyboardEvent& key = event.key;
            input::KeyModFlags mods;
            mods.set(input::KeyModFlagBits::SHIFT, (key.mod & SDL_KMOD_SHIFT) != 0);
            mods.set(input::KeyModFlagBits::CTRL, (key.mod & SDL_KMOD_CTRL) != 0);
            mods.set(input::KeyModFlagBits::ALT, (key.mod & SDL_KMOD_ALT) != 0);
            mods.set(input::KeyModFlagBits::SUPER, (key.mod & SDL_KMOD_GUI) != 0);
            // The others are keys like Enter and F1, which write nothing.
            const bool writes = key.key >= SDLK_SPACE && key.key != SDLK_DELETE && (key.key & (SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK)) == 0;
            push({.type = !key.down ? EventType::RELEASE : (key.repeat ? EventType::REPEAT : EventType::PRESS),
                  .mods = mods,
                  .source = key.scancode != SDL_SCANCODE_UNKNOWN ? as<Source>(key.scancode) : as<Source>(std::to_underlying(Source::SYSTEM_KEY) + key.raw),
                  .letter = writes ? as<char32>(key.key) : 0});
        } break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            const auto source = as<Source>(std::to_underlying(Source::MOUSE_LEFT) + event.button.button - SDL_BUTTON_LEFT);
            if (source <= Source::MOUSE_8) {
                push({.type = event.button.down ? EventType::PRESS : EventType::RELEASE, .source = source, .value = {event.button.clicks, 0.0F}});
            }
        } break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (event.wheel.y != 0.0F) {
                push({.type = EventType::AXIS, .source = Source::WHEEL, .value = {event.wheel.y, 0.0F}});
            }
            if (event.wheel.x != 0.0F) {
                push({.type = EventType::AXIS, .source = Source::WHEEL_X, .value = {event.wheel.x, 0.0F}});
            }
            break;
        case SDL_EVENT_MOUSE_MOTION:
            push({.type = EventType::CURSOR,
                  .source = Source::MOUSE,
                  .cursor = vec2f{event.motion.x, event.motion.y} * pixel_density,
                  .value = vec2f{event.motion.xrel, event.motion.yrel} * pixel_density});
            break;
        case SDL_EVENT_WINDOW_MOUSE_ENTER: {
            vec2f pos{};  // It can come without a motion.
            SDL_GetMouseState(&pos.x, &pos.y);
            push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = pos * pixel_density});
        } break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            push({.type = EventType::CURSOR, .inside = false, .source = Source::MOUSE});
            break;
        case SDL_EVENT_TEXT_INPUT:
            push({.type = EventType::TEXT, .text = event.text.text});
            break;
        case SDL_EVENT_TEXT_EDITING:
            push({.type = EventType::COMPOSITION, .value = {event.edit.start, event.edit.length}, .text = event.edit.text});
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            push({.type = EventType::COMPOSITION});  // On Wayland the half word is gone, and nobody says so.
            push({.type = EventType::RELEASE});
            break;
        default:
            break;
    }
}

Window::State Window::state() const {
    std::scoped_lock lock(mutex_);
    return state_;
}

void Window::updateState() {
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
    vec2i size{};
    SDL_GetWindowSizeInPixels(window_, &size.x, &size.y);
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window_));

    std::scoped_lock lock(mutex_);
    State now = state_;
    now.refresh_rate = mode ? mode->refresh_rate : 0.0F;
    now.focused = (flags & SDL_WINDOW_INPUT_FOCUS) != 0;
    now.minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
    now.visible = (flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) == 0;
    if (!now.minimized && size.x > 0 && size.y > 0) {
        now.size = size;
        now.pixel_density = SDL_GetWindowPixelDensity(window_);
        now.scale = SDL_GetWindowDisplayScale(window_);
    }
    if (now != state_) {
        ++now.generation;
        state_ = now;
    }
}

std::vector<Window::Display> Window::displays() {
    MLE_ASSERT_THREAD(MAIN);
    int count = 0;
    const SdlHnd<SDL_DisplayID> ids{SDL_GetDisplays(&count)};
    std::vector<Display> displays;
    for (const SDL_DisplayID id : std::span{ids.get(), as<usize>(count)}) {
        const char* name = SDL_GetDisplayName(id);
        const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(id);
        SDL_Rect usable{};
        if (!name || !desktop || !SDL_GetDisplayUsableBounds(id, &usable) || SDL_RectEmpty(&usable)) {
            continue;  // On X11 SDL still has those that are switched off, and Xlib ends the program when somebody uses one.
        }
        Display& display = displays.emplace_back();
        display.id = id;
        display.name = name;
        for (int n = 2; std::ranges::count(displays, display.name, &Display::name) > 1; ++n) {
            display.name = fmt::format("{} ({})", name, n);
        }
        display.desktop = toMode(*desktop);
        display.scale = SDL_GetDisplayContentScale(id) * desktop->pixel_density;  // Like SDL_GetWindowDisplayScale()
        display.primary = id == SDL_GetPrimaryDisplay();

        std::ranges::transform(sdlModes(id), std::back_inserter(display.modes), toMode);
        std::ranges::sort(display.modes, std::greater{}, [](const DisplayMode& mode) { return std::tuple{mode.size.x, mode.size.y, mode.refresh_rate}; });
        const auto same = std::ranges::unique(display.modes);
        display.modes.erase(same.begin(), same.end());
    }
    return displays;
}

const SDL_DisplayMode* Window::closestMode(std::span<const SDL_DisplayMode> modes, vec2i size, f32 refresh_rate) {
    const auto it = std::ranges::min_element(modes, {}, [&](const SDL_DisplayMode& mode) {
        return std::pair{glm::distance2(vec2f{toMode(mode).size}, vec2f{size}),
                         refresh_rate > 0.0F ? std::abs(mode.refresh_rate - refresh_rate) : -mode.refresh_rate};
    });
    return it == modes.end() ? nullptr : &*it;
}

Window::Settings Window::settings() const {
    MLE_ASSERT_THREAD(MAIN);
    Settings now{.mode = WindowMode::WINDOWED};
    if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0) {
        const SDL_DisplayMode* mode = SDL_GetWindowFullscreenMode(window_);
        now.mode = mode ? WindowMode::EXCLUSIVE : WindowMode::BORDERLESS;
        if (mode) {
            now.size = toMode(*mode).size;
            now.refresh_rate = mode->refresh_rate;
        }
    } else {
        SDL_GetWindowSizeInPixels(window_, &now.size.x, &now.size.y);
    }
    const auto all = displays();
    const auto display = std::ranges::find(all, SDL_GetDisplayForWindow(window_), &Display::id);
    if (display != all.end() && !display->primary) {
        now.display = display->name;
    }
    return now;
}

Result Window::apply(const Settings& settings) {
    MLE_ASSERT_THREAD(MAIN);
    const Settings before = this->settings();
    const Result res = request(settings);
    if (isError(res)) {
        std::ignore = request(before);
    }
    if (isError(res) || settings.mode == WindowMode::EXCLUSIVE) {
        const Settings& wish = isError(res) ? shown_ : settings;  // Not the mode that came closest, because another display may have the right one.
        show(size_, toText(wish.size));
        show(refresh_rate_, wish.refresh_rate);
    }
    updateCVars();
    updateState();
    return res;
}

Result Window::request(const Settings& settings) {
    const auto all = displays();
    if (all.empty()) {
        MLE_E("There is no display");
        return Result::NOT_FOUND;
    }
    const Display& display = findDisplay(all, settings.display);
    const bool move = display.id != SDL_GetDisplayForWindow(window_);
    SDL_ClearError();

    bool ok = true;
    if (settings.mode == WindowMode::WINDOWED) {
        ok = SDL_SetWindowFullscreen(window_, false) && waitFor(settings.mode);
        const vec2i size = settings.size.x > 0 && settings.size.y > 0 ? settings.size : windowed_size_;
        if (ok && (move || size != this->settings().size)) {
            place(display, size);
        }
    } else {
        const auto modes = sdlModes(display.id);
        const SDL_DisplayMode* mode = nullptr;
        if (settings.mode == WindowMode::EXCLUSIVE) {
            const vec2i size = settings.size.x > 0 && settings.size.y > 0 ? settings.size : display.desktop.size;
            mode = closestMode(modes, size, settings.refresh_rate);
            if (!mode) {
                MLE_E("The display '{}' cannot change its mode, so there is no {}", display.name, settings.mode);
                return Result::UNSUPPORTED;
            }
        }
        if (move) {
            // Not while it covers the old one, X11 mixes up the two.
            ok = SDL_SetWindowFullscreen(window_, false) && waitFor(WindowMode::WINDOWED);
        }
        if (move || usesDriver("wayland")) {  // There it does not move, but SDL has to forget the display of an earlier wish.
            SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED_DISPLAY(display.id), SDL_WINDOWPOS_CENTERED_DISPLAY(display.id));
            SDL_SyncWindow(window_);
            SDL_ClearError();  // Wayland always says that it cannot do this, which is not why it refuses the mode.
        }
        ok = ok && SDL_SetWindowFullscreenMode(window_, mode) && SDL_SetWindowFullscreen(window_, true) && waitFor(settings.mode);
    }
    if (!ok) {
        const std::string_view reason = SDL_GetError();
        MLE_E("The system refuses {} on '{}': {}", settings.mode, display.name, reason.empty() ? "it does not say why" : reason);
        return Result::UNSUPPORTED;
    }
    return Result::OK;
}

bool Window::waitFor(WindowMode mode) {
    const Stopwatch waiting;
    while (true) {
        SDL_SyncWindow(window_);  // Does not wait again after it has given up once.
        if (settings().mode == mode) {
            return true;
        }
        if (waiting.elapsedSec() > 1.0) {
            return false;
        }
        SDL_Delay(10);
    }
}

void Window::place(const Display& display, vec2i size) {
    const SDL_DisplayID id = usesDriver("wayland") ? SDL_GetDisplayForWindow(window_) : display.id;  // Nobody can move it there.
    SDL_Rect usable{};
    const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(id);
    if (!desktop || !SDL_GetDisplayUsableBounds(id, &usable)) {
        return;  // Somebody has just unplugged it, and the system finds another place.
    }
    int top = 0;
    int left = 0;
    int bottom = 0;
    int right = 0;
    SDL_GetWindowBordersSize(window_, &top, &left, &bottom, &right);  // Not every system tells.
    // One less when it has a frame. Windows leaves that in BORDERLESS when the window was exactly as large as the display.
    const vec2i space = vec2i{usable.w - left - right, usable.h - top - bottom} - (top > 0 ? 1 : 0);
    const f32 density = desktop->pixel_density;
    const vec2i units = size.x > 0 && size.y > 0 ? toUnits(glm::min(size, toPixels(space, density)), density) : space * 3 / 4;

    if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_MAXIMIZED) != 0) {
        SDL_RestoreWindow(window_);
    }
    windowed_size_ = toPixels(units, density);
    SDL_SetWindowSize(window_, units.x, units.y);
    const vec2i pos = vec2i{usable.x + left, usable.y + top} + (space - units) / 2;  // SDL would center it without the title.
    SDL_SetWindowPosition(window_, pos.x, pos.y);
    SDL_SyncWindow(window_);
}

Window::Settings Window::fromCVars() const {
    return {.mode = mode_.get(), .size = toSize(size_.get()).value_or(vec2i{}), .refresh_rate = refresh_rate_.get(), .display = display_.get()};
}

void Window::showCVars(const Settings& settings) {
    show(mode_, settings.mode);
    show(size_, toText(settings.size));
    show(refresh_rate_, settings.refresh_rate);
    show(display_, settings.display);
}

void Window::applyCVars() {
    if (!toSize(size_.get())) {
        MLE_W("window.size is something like 1920 x 1080, not \"{}\"", size_.get());
        show(size_, toText(shown_.size));
    }
    Settings wanted = fromCVars();
    if (wanted == shown_) {
        return;
    }
    if (wanted.mode != shown_.mode && wanted.size == shown_.size) {
        wanted.size = {};  // It is still the size for the old mode.
    } else if (wanted.mode == WindowMode::BORDERLESS) {
        windowed_size_ = wanted.size;  // For later.
    }
    std::ignore = apply(wanted);
}

void Window::updateCVars() {
    unanswered_.reset();
    if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) == 0) {
        const Settings now = settings();
        windowed_size_ = now.mode == WindowMode::WINDOWED ? now.size : windowed_size_;
        show(mode_, now.mode);
        show(display_, now.display);
        if (now.mode != WindowMode::EXCLUSIVE) {
            show(size_, toText(windowed_size_));
        }
    }
    shown_ = fromCVars();
    updateChoices();
}

void Window::updateChoices() {
    constexpr auto USUAL = std::to_array<vec2i>({{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160}});
    const auto all = displays();
    if (all.empty()) {
        return;
    }
    const auto here = std::ranges::find(all, SDL_GetDisplayForWindow(window_), &Display::id);
    const Display& display = here != all.end() ? *here : all.front();

    std::set<std::pair<i32, i32>> sizes{{display.desktop.size.x, display.desktop.size.y}};
    std::set<f32> rates{0.0F, display.desktop.refresh_rate};
    for (const auto& [size, refresh_rate] : display.modes) {
        sizes.emplace(size.x, size.y);
        rates.insert(refresh_rate);
    }
    for (const vec2i size : USUAL) {  // A window can have them on every display that is large enough.
        if (size.x <= display.desktop.size.x && size.y <= display.desktop.size.y) {
            sizes.emplace(size.x, size.y);
        }
    }
    std::vector<std::string> texts;
    std::ranges::transform(sizes, std::back_inserter(texts), [](const auto& size) { return toText({size.first, size.second}); });
    size_.setChoices(std::exchange(texts, {}));
    std::ranges::transform(rates, std::back_inserter(texts), [](f32 rate) { return fmt::format("{}", rate); });
    refresh_rate_.setChoices(std::exchange(texts, {}));
    texts.emplace_back();  // The primary one. updateCVars() does not write its name.
    for (const Display& other : all) {
        if (!other.primary) {
            texts.push_back(other.name);
        }
    }
    display_.setChoices(std::move(texts));
}

Result Window::tryOut(std::string_view name, std::string_view value) {
    MLE_ASSERT_THREAD(MAIN);
    constexpr f32 SECONDS = 15.0F;
    CVarBase* const var = name.starts_with("window.") ? Console::i().find(name) : nullptr;
    if (var == nullptr) {
        MLE_W("\"{}\" is no setting of the window", name);
        return Result::NOT_FOUND;
    }
    const Trial before = trial_.value_or(Trial{.before = fromCVars(), .windowed_size = windowed_size_});
    const Settings seen = settings();
    if (const Result res = var->setFromString(value); isError(res)) {
        MLE_W("{} cannot be \"{}\": {}", name, value, res);
        return res;
    }
    applyCVars();
    if (settings() != seen) {  // Otherwise there is nothing that somebody could dislike.
        trial_ = Trial{.before = before.before, .windowed_size = before.windowed_size, .seconds = SECONDS};
    }
    return Result::OK;
}

void Window::undo() {
    if (const auto trial = std::exchange(trial_, std::nullopt)) {
        const Settings& before = trial->before;  // As it is. applyCVars() would guess what the player wants.
        showCVars(before);
        windowed_size_ = trial->windowed_size;
        std::ignore = before == shown_ ? Result::OK : apply(before);
    }
}

std::optional<i32> Window::updateTrial(f32 dt) {
    if (!trial_) {
        return std::nullopt;
    }
    trial_->seconds -= dt;
    if (trial_->seconds <= 0.0F) {
        undo();
        return std::nullopt;
    }
    return as<i32>(std::ceil(trial_->seconds));
}

void Window::setTitle(const std::string& title) {
    MLE_ASSERT_THREAD(MAIN);
    SDL_SetWindowTitle(window_, title.c_str());
}

Result Window::setIcon(std::span<const u8> pixels, vec2i size) {
    MLE_ASSERT_THREAD(MAIN);
    const auto surface = toSurface(pixels, size);
    if (!surface) {
        return Result::INVALID_ARGUMENT;
    }
    if (!SDL_SetWindowIcon(window_, surface.get())) {
        MLE_W("The window gets no icon: {}", SDL_GetError());
        return Result::UNSUPPORTED;
    }
    return Result::OK;
}

void Window::setCursorMode(CursorMode mode) {
    MLE_ASSERT_THREAD(MAIN);
    cursor_mode_ = mode;
    const bool visible = mode != CursorMode::HIDDEN && !is_cursor_hidden_;  // RELATIVE hides it itself, but only while the window has the focus.
    const bool relative_ok = SDL_SetWindowRelativeMouseMode(window_, mode == CursorMode::RELATIVE);
    const bool grab_ok = SDL_SetWindowMouseGrab(window_, mode == CursorMode::CONFINED);
    const bool visible_ok = visible ? SDL_ShowCursor() : SDL_HideCursor();
    if (!relative_ok || !grab_ok || !visible_ok) {
        MLE_W("The system refuses {} for the cursor: {}", mode, SDL_GetError());
    }
}

void Window::hideCursor(bool is_hidden) {
    if (is_hidden != std::exchange(is_cursor_hidden_, is_hidden)) {
        setCursorMode(cursor_mode_);
    }
}

void Window::setCursor(CursorShape shape) {
    MLE_ASSERT_THREAD(MAIN);
    constexpr std::array SHAPES = {
        SDL_SYSTEM_CURSOR_DEFAULT,     SDL_SYSTEM_CURSOR_TEXT,      SDL_SYSTEM_CURSOR_POINTER,     SDL_SYSTEM_CURSOR_CROSSHAIR,
        SDL_SYSTEM_CURSOR_MOVE,        SDL_SYSTEM_CURSOR_EW_RESIZE, SDL_SYSTEM_CURSOR_NS_RESIZE,   SDL_SYSTEM_CURSOR_NWSE_RESIZE,
        SDL_SYSTEM_CURSOR_NESW_RESIZE, SDL_SYSTEM_CURSOR_PROGRESS,  SDL_SYSTEM_CURSOR_NOT_ALLOWED,
    };
    static_assert(SHAPES.size() == as<usize>(CursorShape::COUNT));
    const auto i = as<usize>(shape);
    if (!system_cursors_.at(i)) {
        system_cursors_.at(i) = SDL_CreateSystemCursor(SHAPES.at(i));
    }
    SDL_SetCursor(system_cursors_.at(i));
}

Result Window::setCursor(std::span<const u8> pixels, vec2i size, vec2i hot_spot) {
    MLE_ASSERT_THREAD(MAIN);
    const auto surface = toSurface(pixels, size);
    if (!surface) {
        return Result::INVALID_ARGUMENT;
    }
    // SDL counts in units here, and shows the picture itself where they are larger than a pixel.
    const f32 density = state_.pixel_density;
    const vec2i units = glm::ceil(vec2f{size} / density);
    const vec2i hot = glm::floor(vec2f{hot_spot} / density);  // The other way, so it stays inside.
    const SdlHnd<SDL_Surface> base{SDL_ScaleSurface(surface.get(), units.x, units.y, SDL_SCALEMODE_LINEAR)};
    if (base && units != size) {
        SDL_AddSurfaceAlternateImage(base.get(), surface.get());
    }
    SDL_Cursor* cursor = SDL_CreateColorCursor(base.get(), hot.x, hot.y);
    if (!cursor || !SDL_SetCursor(cursor)) {
        MLE_W("The system refuses the cursor of the game: {}", SDL_GetError());
        SDL_DestroyCursor(cursor);
        return Result::UNSUPPORTED;
    }
    SDL_DestroyCursor(std::exchange(own_cursor_, cursor));
    return Result::OK;
}

void Window::startText(const Rectf& area) {
    MLE_ASSERT_THREAD(MAIN);
    const f32 density = state_.pixel_density;
    const Recti units{toUnits(area.pos(), density), toUnits(area.size(), density)};
    if (units != text_area_ || !SDL_TextInputActive(window_)) {
        text_area_ = units;
        const SDL_Rect rect{units.left(), units.top(), units.width(), units.height()};
        SDL_SetTextInputArea(window_, &rect, 0);
    }
    if (!SDL_TextInputActive(window_)) {
        SDL_StartTextInput(window_);
    }
}

void Window::stopText() {
    MLE_ASSERT_THREAD(MAIN);
    SDL_StopTextInput(window_);
}

std::vector<const char*> Window::getRequiredInstanceExtensions() {
    Uint32 count = 0;
    // On a system without Vulkan SDL_Vulkan_GetInstanceExtensions() crashes instead of failing.
    const char* const* names = SDL_Vulkan_GetVkGetInstanceProcAddr() ? SDL_Vulkan_GetInstanceExtensions(&count) : nullptr;
    if (!names) {
        MLE_E("The system has no Vulkan for windows: {}", SDL_GetError());
        return {};
    }
    const std::span all{names, count};
    return {all.begin(), all.end()};
}

Expected<VkSurfaceKHR> Window::createSurface(VkInstance instance) const {
    MLE_ASSERT_THREAD(MAIN);
    VkSurfaceKHR surface = nullptr;
    if (!SDL_Vulkan_CreateSurface(window_, instance, nullptr, &surface)) {
        MLE_E_EVERY(10s, "The window has no surface for Vulkan: {}", SDL_GetError());  // The renderer tries it again and again.
        return std::unexpected(Result::FAILED_TO_CREATE);
    }
    return surface;
}
}  // namespace mle
