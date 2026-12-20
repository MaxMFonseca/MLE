#include "Pointing.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <ranges>
#include <tuple>

#include "LuaCore.h"
#include "mle/window/Window.h"

namespace mle::ui {
using input::Event;
using input::EventType;
using input::Source;
using enum HandlerFlagBits;

namespace {
constexpr f32 MOUSE_IS_USED_PX = 8.0F;  // Who plays with a pad can still push against the table.
constexpr f32 PULLS_FROM = 6.0F;        // Units
constexpr f32 GUARD_SECONDS = 0.3F;
constexpr f32 BAR_ROOM = 3.0F;  // Around a bar, so that it is easier to hit
constexpr f32 STICK_SPEED = 1200.0F;
constexpr f32 STICK_ZOOM = 4.0F;  // In a second
constexpr f32 PAGE = 0.9F;        // Of what can be seen of an area

constexpr std::string_view ACCEPT = "ui.accept";
constexpr std::string_view ALT = "ui.alt";
constexpr std::string_view BACK = "ui.back";
constexpr std::string_view PAGE_UP = "ui.page_up";
constexpr std::string_view PAGE_DOWN = "ui.page_down";
constexpr std::array<std::string_view, 4> DIRECTIONS{"ui.up", "ui.down", "ui.left", "ui.right"};

constexpr HandlerFlags PRESSED = ON_CLICK | ON_SLIDE;
constexpr HandlerFlags FOR_UI = ON_CLICK | ON_RIGHT_CLICK | ON_SLIDE | DRAG;  // The others let a press through to the game.

/// The bar of a scroll area, with some room around it
bool isOnBar(const Stage::Item& item, vec2f point) {
    const vec2f room{BAR_ROOM * item.box.scale};
    return item.kind == Stage::Item::Kind::BAR && !item.seen.isEmpty() &&
           Box{.pos = item.seen.pos - room, .size = item.seen.size + room * 2.0F}.contains(point);
}

std::optional<Direction> directionOf(std::string_view action) {
    const auto it = std::ranges::find(DIRECTIONS, action);
    return it != DIRECTIONS.end() ? std::optional{as<Direction>(it - DIRECTIONS.begin())} : std::nullopt;
}
}  // namespace

void Pointing::handle(Event& event, f32 units) {
    const bool is_mouse = event.type == EventType::CURSOR || event.source == Source::MOUSE_LEFT || event.source == Source::MOUSE_RIGHT;
    if (is_mouse) {
        cursor_ = event.cursor * units;
        is_inside_ = event.inside;
    }
    switch (event.type) {
        case EventType::CURSOR:
            move(event);
            return;
        case EventType::PRESS:
            if (is_mouse) {
                event.source == Source::MOUSE_LEFT ? press(event) : pressRight(event);
                return;
            }
            useActionsOfGame(event);
            return;
        case EventType::RELEASE:
            if (event.source == Source::NONE) {  // Another window has the focus.
                cancel();
                putBack();
            } else if (is_mouse) {
                event.source == Source::MOUSE_LEFT ? release() : releaseRight();
            }
            return;
        case EventType::AXIS:
            if (event.source == Source::WHEEL || event.source == Source::WHEEL_X) {
                turnWheel(event);
            } else {
                useActionsOfGame(event);
            }
            return;
        default:
            return;
    }
}

bool Pointing::isOverUi() const {
    const bool holds = press_.target.birth != 0 || dragging_.isActive();
    return modal() != NONE || holds || tree_.nearestWith(pointed_, FOR_UI, true) != NONE || (!uses_keys_ && findBar(cursor_) != nullptr);
}

void Pointing::showViews() const {
    const Id under = !uses_keys_ && is_inside_ ? viewAt(findAny(cursor_)) : Id{};
    ci_.views->point(under, press_.kind == Press::Kind::CLICK ? viewAt(press_.from) : Id{}, cursor_);
}

Stage::Player Pointing::player() const {
    const bool is_held = press_.kind == Press::Kind::CLICK || press_.kind == Press::Kind::SLIDE;
    return {
        .uses_keys = uses_keys_,
        .cursor = cursor_,
        .pointed = pointed_,
        .pressed = is_held ? press_.target : Id{},
        .dragged = dragging_.element(),
        .grab = dragging_.grab(),
        .drag_scale = dragging_.scale(),
        .carried_to = uses_keys_ ? dragging_.place() : cursor_,
    };
}

// What there is ---------------------------------------------------------------------------------------------------------------------------

u32 Pointing::modal() const {
    const auto* const part = ci_.stage->modal();
    return part != nullptr && tree_.has(part->id) ? part->id.node : NONE;
}

bool Pointing::isGuarded() const {
    return guard_ > 0.0F || ci_.stage->isEntering(tree_.has(pointed_) ? pointed_.node : modal());
}

void Pointing::forReachable(auto&& fn) const {
    for (const auto* const part : ci_.stage->parts() | std::views::reverse) {
        if (part->is_leaving || part->kind == Stage::Part::Kind::TOOLTIP || part->kind == Stage::Part::Kind::DRAGGED) {
            continue;
        }
        for (const auto& item : part->items | std::views::reverse) {
            if (item.has_input && tree_.has(item.id) && fn(item)) {
                return;
            }
        }
        if (part == ci_.stage->modal()) {
            return;  // Nothing below it gets input.
        }
    }
}

Id Pointing::findControl(vec2f point) const {
    Id found;
    forReachable([&](const Stage::Item& item) {
        const bool is_control = item.kind == Stage::Item::Kind::ELEMENT && item.seen.contains(point) && directions_.isControl(item.id.node);
        const bool is_bar = !dragging_.isActive() && isOnBar(item, point);
        found = is_control ? item.id : found;
        return is_control || is_bar;
    });
    return found;
}

Id Pointing::findAny(vec2f point) const {
    Id found;
    forReachable([&](const Stage::Item& item) {
        const Spec& spec = tree_[item.id.node].spec;
        const bool is_one = spec.isControl() || spec.place.scroll != Scroll::NONE || !spec.view.empty();
        const bool is_it = item.kind == Stage::Item::Kind::ELEMENT && item.seen.contains(point) && is_one;
        found = is_it ? item.id : found;
        return is_it;
    });
    return found;
}

const Stage::Item* Pointing::findBar(vec2f point) const {
    const Stage::Item* found = nullptr;
    forReachable([&](const Stage::Item& item) {
        found = isOnBar(item, point) ? &item : found;
        const bool lies_over_it = item.kind == Stage::Item::Kind::ELEMENT && item.seen.contains(point) && tree_[item.id.node].spec.isControl();
        return found != nullptr || lies_over_it;
    });
    return found;
}

bool Pointing::isOutside(vec2f point) const {
    const auto* const part = ci_.stage->modal();
    return part != nullptr && std::ranges::none_of(part->items, [&](const Stage::Item& item) { return item.has_input && item.seen.contains(point); });
}

Id Pointing::viewAt(Id highest) const {
    return tree_.has(highest) && !tree_[highest.node].spec.view.empty() ? highest : Id{};
}

std::vector<Id> Pointing::withHandler(HandlerFlagBits handler) const {
    std::vector<Id> all;
    if (modal() == NONE) {
        return all;
    }
    for (const auto& item : ci_.stage->modal()->items | std::views::reverse) {
        const bool is_one = item.kind == Stage::Item::Kind::ELEMENT && item.has_input && tree_.has(item.id);
        if (is_one && tree_[item.id.node].spec.handlers.have(handler) && !tree_.isDisabled(item.id.node)) {
            all.push_back(item.id);
        }
    }
    return all;
}

Pointing::TooltipOwner Pointing::tooltipOwner() const {
    if (dragging_.isActive() || press_.kind == Press::Kind::PULL) {
        return {};
    }
    if (const u32 owner = tree_.nearestWith(pointed_, TOOLTIP); owner != NONE) {
        return {.id = tree_.idOf(owner)};
    }
    const auto is_cut = [&](u32 n) { return !tree_[n].spec.is_field && tree_[n].text.isCut(); };
    if (tree_.has(pointed_)) {  // Its own text, or one that cannot be pointed at itself
        const auto find = [&](const auto& self, u32 n) -> u32 {
            if (is_cut(n)) {
                return n;
            }
            u32 found = NONE;
            for (u32 child = tree_[n].first; child != NONE && found == NONE; child = tree_[child].next) {
                found = tree_[child].spec.isControl() || tree_[child].spec.place.modal ? NONE : self(self, child);
            }
            return found;
        };
        return {.id = tree_.idOf(find(find, pointed_.node)), .is_cut = true};
    }
    Id found;
    forReachable([&](const Stage::Item& item) {
        const bool is_it = !uses_keys_ && is_inside_ && item.kind == Stage::Item::Kind::ELEMENT && item.seen.contains(cursor_) && is_cut(item.id.node);
        found = is_it ? item.id : found;
        return is_it;
    });
    return {.id = found, .is_cut = true};
}

// Mouse -----------------------------------------------------------------------------------------------------------------------------------

void Pointing::useKeys(bool uses_keys) {
    moved_ = vec2f{0.0F};
    has_to_choose_ = has_to_choose_ || uses_keys != uses_keys_;
    uses_keys_ = uses_keys;
}

void Pointing::move(const Event& event) {
    if (uses_keys_) {
        moved_ += event.value;
        if (glm::length(moved_) < MOUSE_IS_USED_PX) {
            return;
        }
        useKeys(false);
    }
    if (press_.kind == Press::Kind::CLICK && glm::distance(cursor_, press_.begin) >= PULLS_FROM) {
        beginPulling();
    }
    switch (press_.kind) {
        case Press::Kind::SLIDE:
            slide(press_.target, false);
            break;
        case Press::Kind::WRITE:
            if (!press_.is_double || glm::distance(cursor_, press_.begin) >= PULLS_FROM) {  // The hand may shake after a double click.
                press_.is_double = false;
                ci_.field->point(cursor_, true);
            }
            break;
        case Press::Kind::BAR:
        case Press::Kind::PULL:
            pull();
            break;
        default:
            ci_.views->pull(viewAt(press_.from), cursor_ - press_.last);
            break;
    }
    press_.last = cursor_;
    point(is_inside_ ? findControl(cursor_) : Id{});
    carry();
}

void Pointing::press(Event& event) {
    useKeys(false);
    const Id under = findControl(cursor_);
    if (!ci_.field->isAround(under)) {
        ci_.field->end();
    }
    ci_.refresh();
    point(findControl(cursor_));
    event.consumed = isOverUi();
    has_acted_ = has_acted_ || event.consumed;  // Otherwise it is a shot, and the page that opens in this turn is one of the game.

    press_ = {.kind = Press::Kind::CLICK, .from = findAny(cursor_), .modal = tree_.idOf(modal()), .begin = cursor_, .last = cursor_};
    if (dragging_.isActive()) {
        press_.kind = Press::Kind::CARRY;
        return;
    }
    if (const auto* const bar = findBar(cursor_); bar != nullptr) {
        press_.kind = Press::Kind::BAR;
        press_.target = bar->id;
        press_.scrolled = tree_[bar->id.node].scrolled;
        press_.axis = tree_[bar->id.node].spec.place.scroll == Scroll::X ? 0 : 1;
        return;
    }
    if (isGuarded()) {
        press_.kind = Press::Kind::NOTHING;
        return;
    }
    if (modal() != NONE && isOutside(cursor_)) {
        press_.kind = Press::Kind::OUTSIDE;
        return;
    }
    const u32 target = tree_.nearestWith(pointed_, PRESSED, true);
    if (target == NONE || tree_.isDisabled(target)) {
        return;  // What is around it can still be pulled.
    }
    press_.target = tree_.idOf(target);
    if (tree_[target].spec.is_field) {
        press_.kind = Press::Kind::WRITE;
        press_.is_double = event.value.x >= 2.0F;
        ci_.field->begin(press_.target);
        press_.is_double ? ci_.field->selectWord(cursor_) : ci_.field->point(cursor_, false);
    } else if (tree_[target].spec.handlers.have(ON_SLIDE)) {
        press_.kind = Press::Kind::SLIDE;
        slide(press_.target, false);
    }
}

void Pointing::beginPulling() {
    if (const u32 dragged = tree_.nearestWith(press_.from, DRAG); dragged != NONE && !tree_.isDisabled(dragged)) {
        press_ = {.kind = Press::Kind::CARRY};
        pickUp(dragged);
        return;
    }
    for (u32 n = tree_.has(press_.from) ? press_.from.node : NONE; n != NONE; n = tree_.around(n)) {
        if (tree_[n].spec.place.scroll == Scroll::FREE && (ci_.scrolling->canMove(n, 0) || ci_.scrolling->canMove(n, 1))) {
            press_.kind = Press::Kind::PULL;
            press_.target = tree_.idOf(n);
            press_.scrolled = tree_[n].scrolled;
            return;
        }
    }
}

void Pointing::release() {
    has_acted_ = has_acted_ || press_.target.birth != 0 || press_.kind > Press::Kind::CLICK || modal() != NONE;
    endSlide();
    ci_.refresh();
    const Press press = std::exchange(press_, {});
    if (press.kind == Press::Kind::CARRY) {
        letGo();
    } else if (isGuarded()) {
        return;
    } else if (press.kind == Press::Kind::OUTSIDE && tree_.has(press.modal) && modal() == press.modal.node && isOutside(cursor_)) {
        sendOutside();
    } else if (press.kind == Press::Kind::CLICK && tree_.has(press.target) && tree_.nearestWith(pointed_, PRESSED, true) == press.target.node &&
               !tree_.isDisabled(press.target.node)) {
        ci_.core->send(press.target, "on_click");
    }
}

void Pointing::pressRight(Event& event) {
    useKeys(false);
    ci_.refresh();
    point(findControl(cursor_));
    event.consumed = isOverUi();
    has_acted_ = has_acted_ || event.consumed;
    const bool takes_it = !dragging_.isActive() && !isGuarded();
    right_target_ = takes_it ? tree_.idOf(tree_.nearestWith(pointed_, ON_RIGHT_CLICK)) : Id{};
    is_right_outside_ = takes_it && modal() != NONE && isOutside(cursor_);
}

void Pointing::releaseRight() {
    has_acted_ = has_acted_ || right_target_.birth != 0 || is_right_outside_;
    ci_.refresh();
    const Id target = std::exchange(right_target_, {});
    if (std::exchange(is_right_outside_, false) && isOutside(cursor_)) {
        sendOutside();
    } else if (tree_.has(target) && tree_.nearestWith(pointed_, ON_RIGHT_CLICK) == target.node && !tree_.isDisabled(target.node)) {
        ci_.core->send(target, "on_right_click");
    }
}

void Pointing::turnWheel(Event& event) {
    if (press_.kind == Press::Kind::PULL || press_.kind == Press::Kind::BAR) {
        event.consumed = true;
        return;
    }
    useKeys(false);
    const Id from = findAny(cursor_);
    const vec2f steps = event.source == Source::WHEEL ? vec2f{0.0F, event.value.x} : vec2f{event.value.x, 0.0F};
    const bool is_in_area = tree_.has(from) && ci_.scrolling->areaAround(from.node) != NONE;
    const bool has_moved = tree_.has(from) && ci_.scrolling->wheel(from.node, steps, cursor_);
    const Id view = has_moved ? Id{} : viewAt(from);
    ci_.views->wheel(view, steps.y);
    event.consumed = is_in_area || has_moved || view.birth != 0 || modal() != NONE;
}

void Pointing::sendOutside() {
    if (const u32 top = modal(); !tree_.isDisabled(top)) {
        ci_.core->send(tree_.idOf(top), "on_outside");
    }
}

void Pointing::cancel() {
    endSlide();  // Somebody may wait for that.
    press_ = {};
    right_target_ = {};
    is_right_outside_ = false;
}

/// What the handler does can end the press once more.
void Pointing::endSlide() {
    if (press_.kind == Press::Kind::SLIDE) {
        slide(std::exchange(press_, {}).target, true);
    }
}

void Pointing::slide(Id slider, bool is_done) {
    if (!tree_.has(slider) || (!is_done && tree_.isDisabled(slider.node))) {
        return;
    }
    const Node& node = tree_[slider.node];
    const Sides& padding = node.spec.place.padding;
    const f32 begin = node.box.pos.x + padding.start.x * node.box.scale;
    const f32 room = node.box.size.x - (padding.start.x + padding.end.x) * node.box.scale;
    const f32 part = room > 0.0F ? std::clamp((cursor_.x - begin) / room, 0.0F, 1.0F) : 0.0F;
    ci_.core->send(slider, "on_slide", part, is_done);
}

/// The place under the mouse stays under it, so everything is counted from the press.
void Pointing::pull() {
    if (!tree_.has(press_.target)) {
        return;
    }
    const Node& area = tree_[press_.target.node];
    const vec2f way = cursor_ - press_.begin;
    vec2f goal = press_.scrolled;
    if (press_.kind == Press::Kind::PULL) {
        goal -= way / std::max(area.box.scale * area.zoom, 0.001F);
    } else if (const auto bar = scrollBar(area, press_.axis)) {
        const int axis = press_.axis;
        const f32 room = std::max(1.0F, area.box.size[axis] - bar->size[axis]);
        goal[axis] += way[axis] / room * (area.scrollEnd()[axis] - area.scrollBegin()[axis]);
    }
    ci_.scrolling->moveTo(press_.target.node, goal);
}

// Keys and pads ---------------------------------------------------------------------------------------------------------------------------

void Pointing::update(f32 dt, f32 units) {
    cursor_ = Input::i().cursor().pos * units;
    guard_ = std::max(0.0F, guard_ - dt);
    if (context_) {
        readActions();
        for (const Action& action : actions_) {
            for (u32 left = action.state->presses; left > 0; --left) {
                press(action.name);
            }
        }
        useStick(dt);
    }
    const bool uses_gamepad = Input::i().usesGamepad();
    if (press_.kind != Press::Kind::NOTHING) {
        return;  // The mouse holds something.
    }
    if (uses_gamepad && !used_gamepad_) {  // For the game too: then something is chosen on a page that opens.
        useKeys(true);
    }
    used_gamepad_ = uses_gamepad;
}

void Pointing::readActions() {
    const u32 version = Input::i().labelsVersion();
    if (actions_version_ == version) {
        return;
    }
    actions_version_ = version;
    actions_.clear();
    for (auto& name : Input::i().actions("ui")) {
        if (const auto& state = Input::i().action(name); state.type == input::ActionType::BUTTON) {
            actions_.push_back({.name = std::move(name), .state = &state});
        }
    }
}

void Pointing::press(std::string_view action) {
    ci_.refresh();
    has_acted_ = true;
    if (press_.kind != Press::Kind::NOTHING) {  // The mouse holds something.
        if (action != BACK) {
            return;
        }
        cancel();
    }
    const auto direction = directionOf(action);
    const bool is_page = action == PAGE_UP || action == PAGE_DOWN;
    const bool needs_choice = direction || is_page || action == ACCEPT || action == ALT;
    const Id field = ci_.field->id();
    const bool used_mouse = !uses_keys_ && !ci_.field->isActive();
    useKeys(true);
    if (ci_.field->isActive()) {  // From there it goes on.
        ci_.field->end();
        ci_.refresh();
        point(tree_.has(field) ? field : Id{});
    }
    choose();
    if (modal() == NONE || (field.birth != 0 && (action == ACCEPT || action == BACK))) {
        return;
    }
    if (needs_choice && used_mouse && !(action == ACCEPT && directions_.onlyIn(modal()) != NONE)) {
        return;  // Now the player sees what is chosen.
    }

    const u32 target = tree_.nearestWith(pointed_, ON_CLICK | DRAG, true);
    const bool begins_field =
        action == ACCEPT && target != NONE && tree_[target].spec.is_field && !tree_.isDisabled(target);  // Its `on_action` is for the end of the text.
    const bool is_too_early = (action == ACCEPT || action == ALT) && isGuarded();
    if (direction) {
        step(*direction, action);
    } else if (dragging_.isActive()) {
        action == ACCEPT ? letGo() : action == BACK ? putBack() : void();
    } else if (is_too_early || (!begins_field && (actOutwards(pointed_, action) || (action != ACCEPT && actElsewhere(action))))) {
        return;
    } else if (is_page) {
        turnPage(action == PAGE_UP);
    } else if (action == ALT) {
        alt();
    } else if (action == BACK) {
        const auto all = withHandler(ON_BACK);
        if (!all.empty()) {
            ci_.core->send(all.front(), "on_back");
        }
    } else if (action == ACCEPT) {
        accept();
    }
}

void Pointing::accept() {
    const u32 target = tree_.nearestWith(pointed_, ON_CLICK | DRAG, true);
    if (target == NONE || tree_.isDisabled(target)) {
        return;
    }
    const Spec& spec = tree_[target].spec;
    if (spec.is_field) {
        ci_.field->begin(tree_.idOf(target));
    } else if (spec.handlers.have(DRAG)) {
        pickUp(target);
    } else {
        ci_.core->send(tree_.idOf(target), "on_click");
    }
}

void Pointing::alt() {
    if (const u32 target = tree_.nearestWith(pointed_, ON_RIGHT_CLICK); target != NONE && !tree_.isDisabled(target)) {
        ci_.core->send(tree_.idOf(target), "on_right_click");
    }
}

bool Pointing::act(Id id, std::string_view action) {
    return tree_.has(id) && tree_[id.node].spec.handlers.have(ON_ACTION) && !tree_.isDisabled(id.node) && ci_.core->action(id, action);
}

bool Pointing::actOutwards(Id from, std::string_view action) {
    for (u32 n = tree_.has(from) ? from.node : NONE; n != NONE; n = tree_.around(n)) {
        if (act(tree_.idOf(n), action)) {
            return true;
        }
    }
    return false;
}

bool Pointing::actElsewhere(std::string_view action) {
    return std::ranges::any_of(withHandler(ON_ACTION), [&](Id id) {
        const bool was_asked = tree_.has(pointed_) && tree_.has(id) && tree_.isInside(pointed_.node, id.node);
        return !was_asked && act(id, action);
    });
}

/// Who opens a page with a key of the game wants to close it with the same one, although the game does not get it now.
void Pointing::useActionsOfGame(Event& event) {
    for (const Id id : withHandler(ON_ACTION)) {
        for (const auto& name : ci_.core->call<std::vector<std::string>>("actions_of_game", id.node, id.birth).value_or(std::vector<std::string>{})) {
            if (Input::i().isFor(event, name)) {
                ci_.refresh();
                has_acted_ = true;
                event.consumed = actOutwards(pointed_, name) || actElsewhere(name);
                return;
            }
        }
    }
}

void Pointing::step(Direction direction, std::string_view action) {
    const bool can_act = !dragging_.isActive();
    if (!tree_.has(pointed_)) {
        std::ignore = can_act && actElsewhere(action);
        return;
    }
    const u32 from = pointed_.node;
    if (can_act && act(pointed_, action)) {
        return;
    }
    if (!tree_.has(pointed_)) {
        return;  // Even when nobody wants the action, components have run.
    }
    const u32 top = modal();
    u32 to = NONE;
    if (last_step_.to == pointed_ && last_step_.direction == opposite(direction) && choice_.isPossible(last_step_.from, top)) {
        to = last_step_.from.node;
    }
    to = to != NONE ? to : directions_.inside(from, direction);
    for (u32 child = from; to == NONE && child != top; child = tree_[child].parent) {
        const u32 parent = tree_[child].parent;
        to = directions_.beside(child, parent, from, direction);
        if (to == NONE && can_act && (act(tree_.idOf(parent), action) || !tree_.has(pointed_))) {
            return;
        }
    }
    for (u32 n = from; to == NONE && n != top; n = tree_[n].parent) {
        to = directions_.isControl(tree_[n].parent) ? tree_[n].parent : NONE;
    }
    if (to != NONE) {
        last_step_ = {.from = pointed_, .to = tree_.idOf(to), .direction = direction};
        go(to);
    }
}

void Pointing::turnPage(bool up) {
    const u32 from = tree_.has(pointed_) ? pointed_.node : modal();
    if (const u32 to = directions_.page(from, up); to != NONE) {
        go(to);
        return;
    }
    const u32 around = ci_.scrolling->areaAround(from);
    const u32 area = around != NONE ? around : ci_.scrolling->firstIn(modal());
    if (area != NONE) {
        const f32 height = tree_[area].size.y * PAGE;
        ci_.scrolling->move(area, {0.0F, up ? -height : height}, true);
    }
}

void Pointing::go(u32 to) {
    const Id id = tree_.idOf(to);
    point(id);
    if (tree_.has(id)) {
        ci_.scrolling->reveal(to);
    }
    carry();
}

void Pointing::useStick(f32 dt) {
    const vec2f stick = Input::i().action("ui.scroll").axis;
    const f32 trigger = Input::i().action("ui.zoom").value;
    if ((stick == vec2f{0.0F} && trigger == 0.0F) || press_.kind != Press::Kind::NOTHING) {  // The mouse holds something.
        return;
    }
    useKeys(true);
    const u32 top = modal();
    if (top == NONE) {
        return;
    }
    const u32 from = tree_.has(pointed_) && choice_.isPossible(pointed_, top) ? pointed_.node : top;
    if (ci_.scrolling->areaAround(from) != NONE) {
        followed_ = tree_.idOf(ci_.scrolling->stick(from, stick, dt));
    } else if (const Id view = ci_.views->firstIn(top); view.birth != 0) {
        ci_.views->pull(view, vec2f{stick.x, -stick.y} * STICK_SPEED * dt);
    } else if (const u32 area = ci_.scrolling->firstIn(top); area != NONE) {
        ci_.scrolling->stick(area, stick, dt);
    }
    for (u32 n = from; trigger != 0.0F && n != NONE; n = tree_.around(n)) {
        if (tree_[n].spec.place.scroll == Scroll::FREE) {
            ci_.scrolling->zoom(n, std::pow(STICK_ZOOM, trigger * dt), tree_[n].box.middle());
            followed_ = tree_.idOf(n);
            return;
        }
    }
}

// What is chosen --------------------------------------------------------------------------------------------------------------------------

void Pointing::point(Id id) {
    if (id == pointed_) {
        return;
    }
    pointed_ = id;
    std::ignore = ci_.core->call("unhover");
    if (tree_.has(id) && tree_[id.node].spec.handlers.have(ON_HOVER)) {
        std::ignore = ci_.core->call("hover", id.node, id.birth);
    }
}

void Pointing::choose() {
    has_to_choose_ = false;
    const u32 top = modal();
    const bool is_other_modal = tree_.idOf(top) != last_modal_;
    if (is_other_modal) {
        changeModal(top);
    }
    if (dragging_.isActive() && !tree_.has(dragging_.element())) {
        putBack();
    }
    if (!uses_keys_) {
        point(is_inside_ ? findControl(cursor_) : Id{});
    } else if (top == NONE) {
        point({});
    } else {
        chooseWithKeys(top, is_other_modal);
    }
    followed_ = {};
    has_dropped_ = false;
    carry();
    choice_.forgetGone();
    if (top != NONE && choice_.isPossible(pointed_, top)) {
        choice_.remember(top, pointed_);
    }
    if (Window::running()) {
        Window::i().hideCursor(uses_keys_ && top != NONE);
    }
}

void Pointing::changeModal(u32 modal) {
    last_modal_ = tree_.idOf(modal);
    const bool is_new = modal != NONE && tree_[modal].opened > newest_modal_;
    newest_modal_ = is_new ? tree_[modal].opened : newest_modal_;
    guard_ = is_new && !has_acted_ ? GUARD_SECONDS : 0.0F;

    const auto is_covered = [&](Id id) { return modal != NONE && !(tree_.has(id) && tree_.isInside(id.node, modal)); };
    if (press_.modal != last_modal_ || is_covered(press_.from)) {
        cancel();
    }
    if (dragging_.isActive() && is_covered(dragging_.element())) {
        putBack();
    }
    if (ci_.field->isActive() && is_covered(ci_.field->id())) {
        ci_.field->end();
    }
    if (modal == NONE) {
        context_.reset();
    } else if (!context_) {
        context_.emplace(Input::i().pushContext("ui", input::Context::EXCLUSIVE));
    }
}

void Pointing::chooseWithKeys(u32 modal, bool is_other_modal) {
    if (choice_.isPossible(pointed_, modal) && !is_other_modal && !has_dropped_) {
        const vec2f middle = tree_[pointed_.node].box.middle();
        if (tree_.has(followed_) && !tree_[followed_.node].box.contains(middle)) {
            if (const u32 to = directions_.nearestVisible(followed_.node, middle); to != NONE) {
                point(tree_.idOf(to));
            }
        }
        return;
    }
    Id best;
    for (const Id id : has_dropped_ ? withHandler(DRAG) : std::vector<Id>{}) {
        const bool is_it = choice_.isPossible(id, modal) && ci_.core->call<bool>("dropped", id.node, id.birth).value_or(false);
        best = is_it ? id : best;
    }
    best = best.birth != 0 ? best : tree_.idOf(choice_.best(modal));
    point(best);
    if (tree_.has(best)) {
        ci_.scrolling->reveal(best.node);
    }
}

// Dragging --------------------------------------------------------------------------------------------------------------------------------

void Pointing::pickUp(u32 node) {
    dragging_.begin(node);
    directions_.setDragged(dragging_.element());
    if (!uses_keys_) {
        point(findControl(cursor_));
        carry();
        return;
    }
    std::vector<Id> places;
    for (const u32 place : directions_.sorted(modal(), dragging_.place())) {
        places.push_back(tree_.idOf(place));
    }
    // Nobody picks something up to leave it where it is.
    std::ranges::stable_partition(places, [&](Id place) { return !tree_.isInside(node, place.node); });
    const auto best = std::ranges::find_if(places, [&](Id place) { return tree_.has(place) && dragging_.isAccepted(place); });
    const Id to = best != places.end() ? *best : places.empty() ? Id{} : places.front();
    tree_.has(to) ? go(to.node) : point({});
    carry();
}

void Pointing::carry() {
    if (dragging_.isActive()) {
        dragging_.moveOver(pointed_);
    }
}

void Pointing::letGo() {
    const bool has_dropped = dragging_.dropOn(pointed_);
    if (has_dropped || !uses_keys_) {  // With a pad it still hangs there, so that nobody has to pick it up again.
        putBack();
    }
    has_dropped_ = has_dropped;
}

void Pointing::putBack() {
    if (!dragging_.isActive()) {
        return;
    }
    const Id element = dragging_.element();
    directions_.setDragged({});
    dragging_.end();
    if (tree_.has(element)) {
        tree_.repaint(element.node);
    }
    if (uses_keys_) {
        point(tree_.has(element) ? element : Id{});
    }
}
}  // namespace mle::ui
