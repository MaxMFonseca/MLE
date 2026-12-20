#include "Stage.h"

#include <algorithm>
#include <memory>

#include "Layout.h"
#include "Motion.h"

namespace mle::ui {
namespace {
constexpr Box EVERYTHING{.pos{-MAX_LENGTH}, .size{2.0F * MAX_LENGTH}};
constexpr f32 TOOLTIP_GAP = 8.0F;
constexpr f32 BAR_WIDTH = 6.0F;
constexpr f32 LEAST_BAR_LENGTH = 24.0F;

bool has(const Spec& spec, Change::When when) {
    return std::ranges::contains(spec.changes, when, &Change::when);
}

bool hasRadius(const Spec& spec) {
    const auto gives = [](const Look& look) { return look.given.have(LookKeyFlagBits::RADIUS); };
    return gives(spec.look) || std::ranges::any_of(spec.changes, gives, &Change::look);
}
}  // namespace

const Stage::Item* Stage::Part::find(u32 node) const {
    const auto it = std::ranges::find_if(items, [node](const Item& item) { return item.kind == Item::Kind::ELEMENT && item.id.node == node; });
    return it != items.end() ? &*it : nullptr;
}

void Stage::setDisabled(f32 opacity) {
    if (opacity != std::exchange(disabled_, opacity)) {
        tree_->repaint(Tree::ROOT);
    }
}

bool Stage::update(const Player& player, vec2f screen, f32 dt) {
    Tree& tree = *tree_;
    for (const u32 n : std::exchange(gone_, {})) {
        if (tree[n].birth == 0 && tree[n].motion && tree[n].motion->hasLeft()) {
            tree.finish(n);
        }
    }
    const Player before = std::exchange(player_, player);
    repaintFor(before);
    const bool everything = tree[Tree::ROOT].needs_painting || screen != std::exchange(screen_, screen);
    if (before == player && !everything && !tree.needsPainting() && !is_moving_ && !is_swaying_) {
        return false;
    }
    dt_ = dt;
    markHovered();

    usize count = 0;
    bool has_painted = false;
    const auto go_on = [&](u32 n, bool is_tooltip) {
        const auto old = std::ranges::find(screens_, n, &Screen::node);
        if (old == screens_.end()) {
            screens_.insert(screens_.begin() + as<std::ptrdiff_t>(count), Screen{.node = n});
        } else {
            std::rotate(screens_.begin() + as<std::ptrdiff_t>(count), old, old + 1);
        }
        Screen& screen_of = screens_[count++];
        const auto parts_of = std::span{screen_of.parts.data(), screen_of.count};
        const bool moves = std::ranges::any_of(parts_of, [](const Part& part) { return part.is_moving || part.is_swaying; });
        if (everything || moves || is_tooltip || tree[n].needs_painting || parts_of.empty()) {
            paint(screen_of);
            has_painted = true;
        }
    };
    for (u32 n = tree[Tree::ROOT].first; n != NONE; n = tree[n].next) {
        if (tree.idOf(n) != player.tooltip) {
            go_on(n, false);
        }
    }
    for (u32 n = tree[Tree::ROOT].leaving; n != NONE; n = tree[n].next) {
        go_on(n, false);
    }
    if (tree.has(player.tooltip)) {  // Last, because its owner may have moved.
        go_on(player.tooltip.node, true);
    }
    screens_.resize(count);

    dragged_.count = 0;
    if (tree.has(player.dragged)) {
        dragged_.node = player.dragged.node;
        paint(dragged_);
        has_painted = true;
    }
    tree[Tree::ROOT].needs_painting = false;
    tree.forgetPainting();
    const usize old_parts = parts_.size();
    sortParts();
    return has_painted || parts_.size() != old_parts;
}

/// What looks different because the player does something else than before
void Stage::repaintFor(const Player& before) {
    const auto repaint = [this](Id id) {
        if (tree_->has(id)) {
            tree_->repaint(id.node);
        }
    };
    const Box pointed = tree_->has(player_.pointed) ? (*tree_)[player_.pointed.node].box : Box{};
    const bool has_moved = !(std::exchange(pointed_, pointed) == pointed) && player_.uses_keys;
    if (before == player_ && !has_moved) {
        return;
    }
    for (const auto& [old, now] : {std::pair{before.pointed, player_.pointed}, {before.pressed, player_.pressed}, {before.dragged, player_.dragged}}) {
        if (old != now || before.uses_keys != player_.uses_keys) {
            repaint(old);
            repaint(now);
        }
    }
    for (const Part* part : parts_) {
        if (part->is_at_cursor) {
            repaint(part->id);
        }
    }
}

bool Stage::isEntering(u32 node) const {
    for (; node != NONE; node = (*tree_)[node].parent) {
        const Node& each = (*tree_)[node];
        if (has(each.spec, Change::When::ENTER) && (!each.motion || each.motion->isEntering())) {
            return true;
        }
    }
    return false;
}

void Stage::markHovered() {
    Tree& tree = *tree_;
    for (const u32 n : hovered_) {
        tree[n].is_hovered = false;
    }
    hovered_.clear();
    if (!tree.has(player_.pointed)) {
        return;
    }
    for (u32 n = player_.pointed.node; n != Tree::ROOT; n = tree[n].parent) {
        tree[n].is_hovered = true;
        hovered_.push_back(n);
        if (tree[n].spec.place.modal) {  // It is not in the element that has it in its table.
            return;
        }
    }
}

void Stage::sortParts() {
    parts_.clear();
    is_moving_ = false;
    is_swaying_ = false;
    const auto add = [&](const Screen& screen, bool modals) {
        for (usize i = 0; i < screen.count; ++i) {
            if (const Part& part = screen.parts[i]; (part.kind == Part::Kind::MODAL) == modals) {
                parts_.push_back(&part);
                is_moving_ = is_moving_ || part.is_moving;
                is_swaying_ = is_swaying_ || part.is_swaying;
            }
        }
    };
    const auto is_tooltip = [&](const Screen& screen) { return screen.count > 0 && screen.parts[0].kind == Part::Kind::TOOLTIP; };
    for (const Screen& screen : screens_) {
        if (!is_tooltip(screen)) {
            add(screen, false);
        }
    }
    const usize begin = parts_.size();
    for (const Screen& screen : screens_) {
        add(screen, true);
    }
    const auto modals = std::span{parts_}.subspan(begin);
    std::ranges::sort(modals, {}, [&](const Part* part) { return (*tree_)[part->id.node].opened; });
    const auto top = std::ranges::find_last_if(modals, [](const Part* part) { return !part->is_leaving; });
    modal_ = top.empty() ? nullptr : top.front();
    for (const Screen& screen : screens_) {
        if (is_tooltip(screen)) {
            add(screen, false);
        }
    }
    add(dragged_, false);
}

// Painting --------------------------------------------------------------------------------------------------------------------------------

void Stage::paint(Screen& screen) {
    const bool was_tooltip = screen.count > 0 && screen.parts[0].kind == Part::Kind::TOOLTIP;
    screen.count = 0;
    later_.clear();
    const bool is_dragged = &screen == &dragged_;
    const bool is_shown = !is_dragged && tree_->idOf(screen.node) == player_.tooltip && tree_->has(player_.tooltip);
    const bool is_tooltip = is_shown || (was_tooltip && (*tree_)[screen.node].birth == 0);
    if (is_shown && tree_->has(player_.tooltip_owner)) {
        screen.place = besideOwner((*tree_)[screen.node].size);
    }
    tooltip_place_ = screen.place;
    if ((*tree_)[screen.node].spec.place.modal && !is_dragged && !is_tooltip) {
        later_.push_back({screen.node, {.box = {.size = screen_}}});
    } else {
        addPart(screen, is_dragged ? Part::Kind::DRAGGED : is_tooltip ? Part::Kind::TOOLTIP : Part::Kind::SCREEN, screen.node);
        visit(screen.node, {.box = {.size = screen_}});
    }
    for (usize next = 0; next < later_.size();) {
        auto [n, around] = later_[next++];  // visit() can add more.
        const Node& node = (*tree_)[n];
        addPart(screen, Part::Kind::MODAL, n);
        if (node.spec.modal_color) {
            part_->items.push_back({.kind = Item::Kind::COVER, .has_input = false, .box = {.size = screen_}, .seen = {.size = screen_}});
        }
        around.opacity = Layout::isOnScreen(node) ? 1.0F : around.opacity;
        around.clip = 0;  // Nothing around it cuts it off.
        around.is_hovered = false;
        around.is_pressed = false;
        visit(n, around);
        if (node.spec.modal_color) {
            Look& cover = part_->items[0].look;
            cover.background.fill(*node.spec.modal_color);
            cover.opacity = part_->items.size() > 1 ? part_->items[1].look.opacity : 1.0F;  // It can hang at the cursor.
        }
    }
}

Stage::Part& Stage::addPart(Screen& screen, Part::Kind kind, u32 node) {
    if (screen.count == screen.parts.size()) {
        screen.parts.emplace_back();
    }
    part_ = &screen.parts[screen.count++];
    part_->kind = kind;
    part_->id = tree_->idOf(node);
    part_->is_leaving = false;
    part_->is_moving = false;
    part_->is_swaying = false;
    part_->is_at_cursor = false;
    part_->version = ++version_;
    part_->items.clear();
    part_->clips.assign(1, {.box = EVERYTHING, .seen = EVERYTHING});
    return *part_;
}

void Stage::visit(u32 n, Around around) {
    Node& node = (*tree_)[n];
    const Spec& spec = node.spec;
    const bool is_first = part_->items.empty() || part_->items.back().kind == Item::Kind::COVER;
    if (spec.place.modal && !is_first) {
        later_.push_back({n, around});
        return;
    }
    if (tree_->idOf(n) == player_.dragged && part_->kind != Part::Kind::DRAGGED) {
        return;  // It hangs at the cursor, and its place stays free.
    }
    node.needs_painting = false;
    around.is_disabled = around.is_disabled || spec.disabled;
    if (spec.place.at == At::WORLD) {
        around.world = n;
        around.clip = 0;  // No scroll area around it has its place.
    } else if (Layout::isOnScreen(node)) {
        around.world = NONE;
    }
    around.is_hovered = node.is_hovered || (around.is_hovered && !spec.isControl());
    around.is_pressed = tree_->idOf(n) == player_.pressed || (around.is_pressed && !spec.isControl());

    Look look = lookOf(n, around);
    around.is_leaving = around.is_leaving || node.birth == 0;
    part_->is_leaving = is_first ? around.is_leaving : part_->is_leaving;
    const Box box = boxFor(n, look, around);
    if (spec.place.at == At::FILL && !hasRadius(spec)) {
        look.radius = std::max(0.0F, around.radius - around.border * around.box.scale) / std::max(0.001F, box.scale);
    }
    look.opacity *= around.opacity;
    node.box = box;
    node.was_painted = true;
    Item item{
        .has_input = !around.is_leaving && around.world == NONE,
        .world = around.world,
        .letters = node.motion ? node.motion->letters() : as<u32>(spec.letters.size()),
        .clip = around.clip,
        .id = tree_->idOf(n),
        .look = look,
        .box = box,
        .seen = box.cutTo(part_->clips[around.clip].seen),
    };

    Around inner = around;
    inner.box = box;
    inner.border = look.border;
    inner.radius = look.radius * box.scale;
    inner.opacity = look.opacity;
    inner.color = look.color;
    if (spec.place.scroll != Scroll::NONE || spec.is_field) {  // A text that is longer than its field moves in there.
        inner.clip = as<u32>(part_->clips.size());
        part_->clips.push_back({.box = box, .seen = item.seen, .radius = inner.radius, .outer = around.clip});
    }
    item.inner_clip = inner.clip;
    part_->items.push_back(item);
    if (spec.place.scroll == Scroll::NONE) {
        inner.clip = around.clip;  // What hangs on a field may stick out of it.
    }
    visitChildren(n, inner);

    const auto add = [&](Item::Kind kind, const Box& place) {
        Item over = item;
        over.kind = kind;
        over.box = place;
        over.seen = place.cutTo(part_->clips[around.clip].seen);
        part_->items.push_back(over);
    };
    for (const int axis : {0, 1}) {
        if (const auto bar = scrollBar(node, axis)) {
            add(Item::Kind::BAR, *bar);
        }
    }
    const bool shows_itself = has(spec, Change::When::HOVER) && !around.is_disabled;
    if (player_.uses_keys && item.id == player_.pointed && !spec.place.modal && !shows_itself) {
        add(Item::Kind::RING, box);
    }
}

void Stage::visitChildren(u32 n, const Around& around) {
    for (u32 child = (*tree_)[n].first; child != NONE; child = (*tree_)[child].next) {
        visit(child, around);
    }
    for (u32 child = (*tree_)[n].leaving; child != NONE; child = (*tree_)[child].next) {
        visit(child, around);
    }
}

/// Its keys, then its states, then what moves. `around` has the states of the element already.
Look Stage::lookOf(u32 n, const Around& around) {
    Node& node = (*tree_)[n];
    const Spec& spec = node.spec;
    Look look = spec.look;
    if (!look.given.have(LookKeyFlagBits::COLOR)) {
        look.color = around.color;
    }
    look.opacity *= spec.disabled ? disabled_ : 1.0F;
    for (const Change& change : spec.changes) {
        const bool counts = change.when == Change::When::HOVER ? around.is_hovered : change.when == Change::When::PRESSED && around.is_pressed;
        if (counts && !around.is_disabled) {
            mix(look, change.look, change.look.given, 1.0F);
            look.given |= change.look.given;
        }
    }
    const bool is_leaving = node.birth == 0 && (!around.is_leaving || (node.motion && node.motion->isLeaving()));
    if (!node.motion && (is_leaving || Motion::isNeededFor(spec))) {
        node.motion = std::make_unique<Motion>(node.was_painted);
    }
    if (!node.motion) {
        return look;
    }
    Motion& motion = *node.motion;
    look = motion.step(spec, look, node.pos, is_leaving, dt_);
    part_->is_moving = part_->is_moving || motion.isMoving();
    part_->is_swaying = part_->is_swaying || has(spec, Change::When::LOOP);
    if (motion.takeTyped() && node.birth != 0) {
        typed_.push_back(tree_->idOf(n));
    }
    if (is_leaving && motion.hasLeft()) {
        gone_.push_back(n);
    }
    return look;
}

Box Stage::boxFor(u32 n, const Look& look, const Around& around) const {
    const Node& node = (*tree_)[n];
    const bool is_first = part_->items.empty();
    if (is_first && part_->kind == Part::Kind::DRAGGED) {
        return {.pos = player_.carried_to - player_.grab, .size = node.size * player_.drag_scale, .scale = player_.drag_scale};
    }
    if (is_first && part_->kind == Part::Kind::TOOLTIP) {
        Box box{.pos = tooltip_place_ + look.shift, .size = node.size, .scale = look.scale};
        box = pushedOnto(screen_, box);
        box.pos += box.size * (1.0F - look.scale) * 0.5F;
        box.size *= look.scale;
        return box;
    }
    if (node.spec.place.at == At::CURSOR) {
        part_->is_at_cursor = true;
        const Box beside = player_.uses_keys && tree_->has(player_.pointed) ? (*tree_)[player_.pointed.node].box : Box{.pos = player_.cursor};
        return pushedOnto(screen_, {.pos = vec2f{beside.end().x, beside.pos.y} + look.shift, .size = node.size * look.scale, .scale = look.scale});
    }
    const Node& parent = (*tree_)[node.parent];
    return boxIn(parent, around.box, around.border, node, node.motion ? node.motion->place() : node.pos, look, screen_);
}

/// On the right of its owner, or on the left. When that is too wide for both, below or above it, so that nobody has to look for it there.
vec2f Stage::besideOwner(vec2f size) const {
    const Box& owner = (*tree_)[player_.tooltip_owner.node].box;
    const f32 right = owner.end().x + TOOLTIP_GAP;
    const f32 left = owner.pos.x - TOOLTIP_GAP - size.x;
    if (right + size.x <= screen_.x || left >= 0.0F) {
        return {right + size.x <= screen_.x ? right : left, owner.pos.y};
    }
    const f32 below = owner.end().y + TOOLTIP_GAP;
    return {owner.pos.x, below + size.y <= screen_.y ? below : owner.pos.y - TOOLTIP_GAP - size.y};
}

std::optional<Box> scrollBar(const Node& area, int axis) {
    const vec2f begin = area.scrollBegin();
    const vec2f room = area.scrollEnd() - begin;
    if (area.spec.place.scroll == Scroll::FREE || !area.scrolls(axis) || room[axis] <= 0.0F || area.birth == 0) {
        return std::nullopt;
    }
    const Box& box = area.box;
    const f32 width = std::min(BAR_WIDTH * box.scale, box.size[1 - axis]);
    const f32 share = area.size[axis] / (area.size[axis] + room[axis]);
    const f32 length = std::min(box.size[axis], std::max(LEAST_BAR_LENGTH * box.scale, box.size[axis] * share));
    Box bar{.scale = box.scale};
    bar.size[axis] = length;
    bar.size[1 - axis] = width;
    bar.pos[axis] = box.pos[axis] + (box.size[axis] - length) * (area.scrolled[axis] - begin[axis]) / room[axis];
    bar.pos[1 - axis] = box.end()[1 - axis] - width;
    return bar;
}
}  // namespace mle::ui
