#include "Input.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>
#include <utility>

#include "mle/core/Logger.h"
#include "mle/core/Paths.h"
#include "mle/core/Threads.h"
#include "mle/utils/String.h"
#include "mle/window/Window.h"

namespace mle {
using input::Event;
using input::EventType;
using input::Source;

namespace {
constexpr f32 CAPTURE_SECONDS = 5.0F;
/// A modifier alone is only an answer after this time. With Alt+Tab it goes up too, and X11 tells a little later that the focus is gone.
constexpr f32 MODIFIER_SECONDS = 0.2F;
/// Who plays with a gamepad can still push against the table.
constexpr f32 MOUSE_IS_USED_PX = 8.0F;

/// Sticks and triggers are buttons too. They go down here, and up a little earlier, so that they do not flicker.
constexpr f32 DOWN_FROM = 0.5F;
constexpr f32 UP_FROM = 0.4F;
struct Direction {
    Source button;
    vec2f towards;
};
constexpr std::array DIRECTIONS = {
    Direction{Source::PAD_LT, {1.0F, 0.0F}},           Direction{Source::PAD_RT, {1.0F, 0.0F}},           Direction{Source::PAD_LSTICK_UP, {0.0F, 1.0F}},
    Direction{Source::PAD_LSTICK_DOWN, {0.0F, -1.0F}}, Direction{Source::PAD_LSTICK_LEFT, {-1.0F, 0.0F}}, Direction{Source::PAD_LSTICK_RIGHT, {1.0F, 0.0F}},
    Direction{Source::PAD_RSTICK_UP, {0.0F, 1.0F}},    Direction{Source::PAD_RSTICK_DOWN, {0.0F, -1.0F}}, Direction{Source::PAD_RSTICK_LEFT, {-1.0F, 0.0F}},
    Direction{Source::PAD_RSTICK_RIGHT, {1.0F, 0.0F}},
};

/// 0: the button of this direction goes up, 2: it goes down, 1: it stays as it is
int stageOf(vec2f value, const Direction& direction) {
    const f32 amount = glm::dot(value, direction.towards);
    return amount > DOWN_FROM ? 2 : amount < UP_FROM ? 0 : 1;
}

/// Adds an event to the one before it, so that many of them are not much work. Returns false when something would get lost.
bool join(Event& last, const Event& event) {
    if (last.type != event.type || last.source != event.source || last.inside != event.inside) {
        return false;
    }
    if (event.type == EventType::CURSOR) {  // Some mice move 8000 times per second.
        last.cursor = event.cursor;
        last.value += event.value;
        return true;
    }
    if (event.type != EventType::AXIS) {
        return false;
    }
    if (!input::hasPosition(event.source)) {
        const bool is_same_way = last.value.x * event.value.x >= 0.0F;  // A notch up and one down are two presses.
        last.value += is_same_way ? event.value : vec2f{};
        return is_same_way;
    }
    const bool changes_nothing = std::ranges::all_of(DIRECTIONS, [&](const Direction& direction) {
        return input::whole(direction.button) != event.source || stageOf(last.value, direction) == stageOf(event.value, direction);
    });
    last.value = changes_nothing ? event.value : last.value;
    return changes_nothing;
}

/// Up is positive, for the mouse too.
vec2f movementOf(const Event& event) {
    return event.type == EventType::CURSOR ? vec2f{event.value.x, -event.value.y} : event.value;
}
}  // namespace

void Input::init() {
    record_cmd_ = std::make_unique<ConCmd>("input.record", "Writes down what the player does. The name is for input.replay, and without a name it ends",
                                           [this](const ConArgs& args) { std::ignore = record(args.str(0)); });
    replay_cmd_ = std::make_unique<ConCmd>("input.replay", "Plays a recording. Escape ends it, and so does no name",
                                           [this](const ConArgs& args) { std::ignore = replay(args.str(0)); });
}

void Input::shutdown() {
    std::ignore = stopTape();
}

void Input::push(Event event) {
    MLE_ASSERT_THREAD(MAIN);
    if (pending_.empty() || !join(pending_.back(), event)) {
        pending_.push_back(std::move(event));
    }
}

void Input::begin() {
    MLE_ASSERT_THREAD(MAIN);
    endEvents();
    if (changes_.empty()) {
        events_.clear();
    }
    first_event_ = events_.size();
    const usize first_change = changes_.size();
    cursor_.movement = {};
    cursor_.over_ui = false;
    runTape();
    for (Event& event : pending_) {
        accept(std::move(event));
    }
    pending_.clear();
    runCapture(first_change);
}

void Input::update(f32 dt) {
    MLE_ASSERT_THREAD(MAIN);
    if (tape_ == Tape::RECORDING && !tape_starts_) {
        recording_.updates.back().dt = dt;
        recording_.updates.emplace_back();  // What comes now is for the next one.
    } else if (tape_ == Tape::REPLAYING && !tape_starts_ && played_ < recording_.updates.size()) {
        dt = recording_.updates[played_++].dt;
    }

    actions_.begin();
    for (const Held& held : held_) {
        if (held.event == EARLIER && !held.consumed && !held.is_position) {
            actions_.keep(held.source, held.mods);
        }
    }
    for (const auto& [type, source, index] : changes_) {
        if (type == Change::Type::UP || type == Change::Type::LOST) {
            actions_.release(source);  // Also when it is consumed: who has the press has to hear of it.
        } else if (const Event& event = events_[index]; event.consumed) {
            continue;
        } else if (type == Change::Type::DOWN) {
            actions_.press(source, event.mods);
        } else {
            actions_.move(source, event.mods, movementOf(event));
        }
    }
    for (const Held& held : held_) {
        if (held.is_position && !consumed(held)) {
            actions_.move(held.source, mods_, held.value);
        }
    }
    actions_.end(dt);

    changes_.clear();
    endEvents();
    capture_s_ += dt;
    if (capture_ && capture_s_ > CAPTURE_SECONDS) {
        const bool is_modifier = capture_modifier_ != Source::NONE;
        std::exchange(capture_, nullptr)(is_modifier ? std::optional{input::name(capture_modifier_)} : std::nullopt);
    }
}

void Input::accept(Event event) {
    if (event.type == EventType::CURSOR) {
        event.cursor = event.inside ? event.cursor : cursor_.pos;
        cursor_.pos = event.cursor;
        cursor_.movement += event.value;
        cursor_.inside = event.inside;
    } else {
        event.cursor = cursor_.pos;
    }

    const bool of_button = event.type == EventType::PRESS || event.type == EventType::REPEAT || event.type == EventType::RELEASE;
    if (of_button && input::isKey(event.source)) {
        mods_ = event.mods;
    } else {
        event.mods = mods_;
    }

    const bool was_down = of_button && find(event.source, false) != nullptr;
    switch (event.type) {
        case EventType::PRESS:
            if (!was_down) {
                change(event.source, true);
            } else if (input::isKey(event.source)) {
                event.type = EventType::REPEAT;  // SDL repeats a key that it does not know with more presses.
            } else {
                return;
            }
            break;
        case EventType::REPEAT:
            if (!was_down) {
                return;
            }
            break;
        case EventType::RELEASE:
            if (event.source == Source::NONE) {
                releaseAll();
                return;
            }
            if (!was_down) {
                return;
            }
            change(event.source, false);
            break;
        case EventType::AXIS:
            input::hasPosition(event.source) ? acceptPosition(event) : acceptWheel(event);
            break;
        case EventType::CURSOR:
            changes_.push_back({.type = Change::Type::MOVED, .source = Source::MOUSE, .event = events_.size()});
            mouse_moved_ += event.value;
            if (glm::length(mouse_moved_) > MOUSE_IS_USED_PX) {
                useGamepad(false);
            }
            break;
        default:
            break;
    }
    events_.push_back(std::move(event));
}

/// A stick or trigger is somewhere else.
void Input::acceptPosition(const Event& event) {
    std::erase_if(held_, [&event](const Held& held) { return held.source == event.source && held.is_position; });
    if (event.value != vec2f{}) {
        held_.push_back({.source = event.source, .is_position = true, .value = event.value, .event = events_.size()});
    }
    for (const auto& [button, towards] : DIRECTIONS) {
        const f32 amount = glm::dot(event.value, towards);
        const bool was_down = find(button, false) != nullptr;
        if (input::whole(button) == event.source && (was_down ? amount < UP_FROM : amount > DOWN_FROM)) {
            change(button, !was_down);
        }
    }
}

/// Each notch is a press and a release.
void Input::acceptWheel(const Event& event) {
    constexpr f32 MAX_NOTCHES = 100.0F;
    changes_.push_back({.type = Change::Type::MOVED, .source = event.source, .event = events_.size()});

    const bool is_sideways = event.source == Source::WHEEL_X;
    const f32 amount = std::clamp(event.value.x, -MAX_NOTCHES, MAX_NOTCHES);
    f32& turned = is_sideways ? wheel_.x : wheel_.y;
    turned = turned * amount < 0.0F ? amount : turned + amount;
    const f32 notches = std::trunc(turned + std::copysign(0.001F, turned));  // The fractions of a fine wheel never add up to exactly 1.
    turned -= notches;

    const Source button = is_sideways ? (amount < 0.0F ? Source::WHEEL_LEFT : Source::WHEEL_RIGHT) : (amount < 0.0F ? Source::WHEEL_DOWN : Source::WHEEL_UP);
    for (u32 i = as<u32>(std::abs(notches)); i > 0; --i) {
        change(button, true);
        change(button, false);
    }
}

/// The event that is accepted now has done this.
void Input::change(Source source, bool down) {
    if (down) {
        held_.push_back({.source = source, .mods = mods_, .event = events_.size()});
        useGamepad(input::isPad(source));
    } else {
        std::erase_if(held_, [source](const Held& held) { return held.source == source && !held.is_position; });
    }
    changes_.push_back({.type = down ? Change::Type::DOWN : Change::Type::UP, .source = source, .event = events_.size()});
}

void Input::releaseAll() {
    changes_.push_back({.type = Change::Type::LOST});  // For capture()
    events_.push_back({.type = EventType::RELEASE, .cursor = cursor_.pos});
    mods_ = {};
    wheel_ = {};
    for (const Held& held : std::exchange(held_, {})) {
        if (!held.is_position) {
            changes_.push_back({.type = Change::Type::LOST, .source = held.source});
        }
        if (!held.is_position && input::hasPosition(input::whole(held.source))) {
            held_.push_back({.source = held.source, .consumed = true});  // A stick has to go back before it is pressed again.
        } else {
            events_.push_back({.type = held.is_position ? EventType::AXIS : EventType::RELEASE, .source = held.source, .cursor = cursor_.pos});
        }
    }
}

/// What is held now was there before the next event.
void Input::endEvents() {
    for (Held& held : held_) {
        held.consumed = consumed(held);
        held.event = EARLIER;
    }
}

const Input::Held* Input::find(Source source, bool is_position) const {
    const auto it = std::ranges::find_if(held_, [&](const Held& held) { return held.source == source && held.is_position == is_position; });
    return it == held_.end() ? nullptr : &*it;
}

bool Input::held(Source source) const {
    const Held* const held = find(source, false);
    return held != nullptr && !consumed(*held);
}

vec2f Input::value(Source source) const {
    if (source != Source::MOUSE && source != Source::WHEEL && source != Source::WHEEL_X) {
        const Held* const held = find(source, input::hasPosition(source));
        return held == nullptr || consumed(*held) ? vec2f{} : held->value;
    }
    vec2f sum{};
    for (const Event& event : std::span{events_}.subspan(first_event_)) {
        sum += event.source == source && !event.consumed ? movementOf(event) : vec2f{};
    }
    return sum;
}

void Input::startText(const Rectf& area) const {
    if (Window::running()) {
        Window::i().startText(area);
    }
}

void Input::stopText() const {
    if (Window::running()) {
        Window::i().stopText();
    }
}

void Input::rumble(f32 low, f32 high, f32 seconds) const {
    if (Window::running()) {
        Window::i().rumble(low, high, seconds);
    }
}

void Input::setLua(Lua* lua) {
    actions_.setLua(lua);
    if (lua == nullptr) {
        capture_ = nullptr;  // It can be a function of Lua.
    }
}

input::ContextHnd Input::pushContext(std::string_view name, input::Context kind) {
    return input::ContextHnd{actions_.push(name, kind)};
}

void input::ContextHnd::reset() {
    if (const u32 id = std::exchange(id_, 0); id != 0 && Input::running()) {
        Input::i().actions_.pop(id);
    }
}

void Input::capture(CaptureFn callback) {
    std::swap(capture_, callback);
    capture_s_ = 0.0F;
    capture_modifier_ = Source::NONE;
    if (callback) {
        callback(std::nullopt);
    }
}

void Input::runCapture(usize first_change) {
    for (usize i = first_change; capture_ && i < changes_.size(); ++i) {
        const auto [type, source, index] = changes_[i];
        std::optional<std::string> binding;
        if (type == Change::Type::DOWN) {
            Event& event = events_[index];
            event.consumed = true;
            if (input::isModifier(source)) {
                capture_modifier_ = source;  // Ctrl alone, or the start of Ctrl+S
                capture_s_ = 0.0F;
                continue;
            }
            if (source != Source::ESCAPE) {
                binding = toString(std::array{input::Binding{.mods = input::isPad(source) ? input::KeyModFlags{} : event.mods, .sources = {source}}});
            }
        } else if (type == Change::Type::UP && source == capture_modifier_) {
            capture_s_ = CAPTURE_SECONDS - MODIFIER_SECONDS;
            continue;
        } else if (type != Change::Type::LOST || source != Source::NONE) {
            continue;
        }
        std::exchange(capture_, nullptr)(std::move(binding));
    }
}

Result Input::record(std::string_view name) {
    return startTape(Tape::RECORDING, name);
}

Result Input::replay(std::string_view name) {
    return startTape(Tape::REPLAYING, name);
}

Result Input::startTape(Tape tape, std::string_view name) {
    const Result res = stopTape();
    if (name.empty()) {
        return res;
    }
    if (!isName(name)) {
        MLE_E("\"{}\" cannot be the name of a recording, only letters, digits and _", name);
        return Result::INVALID_ARGUMENT;
    }
    tape_path_ = Paths::i().user() / "recordings" / fmt::format("{}.input", name);

    const vec2u window_size = Window::running() ? Window::i().state().size : vec2u{};
    if (tape == Tape::RECORDING) {
        recording_ = {.window_size = window_size, .updates = {input::Recording::Update{}}};
    } else if (auto recording_r = input::Recording::load(tape_path_); recording_r.has_value()) {
        recording_ = std::move(*recording_r);
    } else {
        MLE_E("Cannot replay {}: {}", tape_path_, recording_r.error());
        return recording_r.error();
    }
    if (recording_.window_size != window_size) {
        MLE_W("The window had {} pixels in this recording, and it has {} now", recording_.window_size, window_size);
    }
    MLE_I("{} {}", tape, tape_path_);
    tape_ = tape;
    tape_starts_ = true;
    played_ = 0;
    return Result::OK;
}

Result Input::stopTape() {
    const Tape tape = std::exchange(tape_, Tape::OFF);
    tape_starts_ = false;
    if (tape == Tape::REPLAYING) {
        MLE_I("The replay of {} is over", tape_path_);
        push({.type = EventType::RELEASE});
    }
    if (tape != Tape::RECORDING) {
        return Result::OK;
    }
    recording_.updates.pop_back();  // It has not ended yet.
    const Result res = recording_.save(tape_path_);
    if (isError(res)) {
        MLE_E("Cannot write {}: {}", tape_path_, res);
    } else {
        MLE_I("{} updates are in {}", recording_.updates.size(), tape_path_);
    }
    return res;
}

/// Before the events of a turn are looked at.
void Input::runTape() {
    const auto is_escape = [](const Event& event) { return event.type == EventType::PRESS && event.source == Source::ESCAPE; };
    if (tape_ == Tape::REPLAYING && (played_ == recording_.updates.size() || std::ranges::any_of(pending_, is_escape))) {
        pending_.clear();
        std::ignore = stopTape();
        return;
    }
    if (std::exchange(tape_starts_, false)) {
        // The same start for the recording and each replay: nothing is held.
        pending_.clear();
        releaseAll();
        held_.clear();
        useGamepad(false);
        if (tape_ == Tape::REPLAYING) {
            cursor_ = {.pos = recording_.cursor, .inside = recording_.cursor_inside};
        } else {
            recording_.cursor = cursor_.pos;
            recording_.cursor_inside = cursor_.inside;
        }
    }
    if (tape_ == Tape::REPLAYING) {
        pending_ = std::exchange(recording_.updates[played_].events, {});  // Only once, when a turn has no update().
    } else if (tape_ == Tape::RECORDING) {
        auto& events = recording_.updates.back().events;
        events.insert(events.end(), pending_.begin(), pending_.end());
    }
}

bool Input::isFor(const Event& event, std::string_view action) {
    const auto place = as<usize>(&event - events_.data());
    MLE_ASSERT(place < events_.size(), "Only for one of events()");
    return std::ranges::any_of(changes_, [&](const Change& change) {
        return change.type == Change::Type::DOWN && change.event == place && actions_.isFor(change.source, event.mods, action);
    });
}

input::Binding Input::bindingInUse(std::string_view action) {
    const auto bindings = actions_.bindings(action);
    const auto is_usable = [this](const input::Binding& b) { return !b.empty() && input::isPad(b.sources[0]) == uses_gamepad_; };
    auto it = std::ranges::find_if(bindings, is_usable);
    it = it == bindings.end() ? std::ranges::find_if_not(bindings, &input::Binding::empty) : it;
    return it == bindings.end() ? input::Binding{} : *it;
}

std::string Input::label(std::string_view action) {
    return input::label(bindingInUse(action), pad_type_);
}

Source Input::source(std::string_view action) {
    return bindingInUse(action).sources[0];
}

Result Input::rebind(std::string_view action, std::string_view binding) {
    const auto bindings = actions_.bindings(action);
    const auto is_pad = binding.contains("pad:");
    const auto is_of_device = [&](const input::Binding& b) { return !b.empty() && input::isPad(b.sources[0]) == is_pad; };
    auto it = std::ranges::find_if(bindings, is_of_device);
    it = it == bindings.end() ? std::ranges::find_if(bindings, &input::Binding::empty) : it;
    return actions_.rebind(action, as<usize>(it - bindings.begin()), binding);
}

std::vector<std::string> Input::bindings(std::string_view action) {
    std::vector<std::string> ret;
    for (const auto& binding : actions_.bindings(action)) {
        ret.push_back(input::toString({&binding, 1}));
    }
    return ret;
}

std::vector<std::string> Input::labels(std::string_view action) {
    std::vector<std::string> ret;
    for (const input::Binding& binding : actions_.bindings(action)) {
        ret.push_back(input::label(binding, pad_type_));
    }
    return ret;
}

void Input::useGamepad(bool gamepad) {
    mouse_moved_ = {};
    labels_version_ += gamepad != std::exchange(uses_gamepad_, gamepad) ? 1 : 0;
}

void Input::changeLabels(SDL_GamepadType pad_type) {
    pad_type_ = pad_type;
    ++labels_version_;
}
}  // namespace mle
