#include "Actions.h"

#include <algorithm>
#include <array>
#include <bit>
#include <iterator>
#include <limits>
#include <optional>
#include <ranges>
#include <tuple>

#include "mle/core/CVar.h"
#include "mle/core/Logger.h"
#include "mle/core/Words.h"
#include "mle/lua/Lua.h"
#include "mle/utils/String.h"

namespace mle::input {
namespace {
/// Always active, and above all others, so that the terminal opens everywhere.
constexpr std::string_view ENGINE = "engine";
constexpr std::string_view UI = "ui";
constexpr usize MAX_SLOTS = 8;

std::string_view contextOf(std::string_view action) {
    return action.substr(0, action.find('.'));
}

i32 count(KeyModFlags mods) {
    return std::popcount(mods.get());
}

/// How often a button that repeats was pressed again after this time.
u32 repeatsUntil(f32 seconds) {
    constexpr f32 FIRST = 0.4F;
    constexpr f32 NEXT = 0.08F;
    return seconds < FIRST ? 0 : 1 + as<u32>((seconds - FIRST) / NEXT);
}

/// Round, and just outside of the dead zone it starts with 0.
vec2f withoutDeadzone(vec2f v, f32 deadzone) {
    const f32 length = glm::length(v);
    return length <= deadzone ? vec2f{} : v / length * (length - deadzone) / (1.0F - deadzone);
}

/// Where the key at this place of a binding leads to.
vec2f directionOf(ActionType type, usize place) {
    static constexpr std::array AXIS2 = {vec2f{0.0F, 1.0F}, vec2f{-1.0F, 0.0F}, vec2f{0.0F, -1.0F}, vec2f{1.0F, 0.0F}};
    return type == ActionType::AXIS2 ? AXIS2.at(place) : vec2f{place == 0 ? -1.0F : 1.0F, 0.0F};
}
}  // namespace

/// A binding, and what the player does with it.
struct Actions::Way {
    Binding binding;
    u32 down = 0;           // One bit for each of its sources
    vec2f moved{};          // In this update
    vec2f moved_in_turn{};  // In all its updates

    /// 0 when it is not one of its sources.
    [[nodiscard]] u32 bitOf(Source source) const {
        const auto place = as<usize>(std::ranges::find(binding.sources, source) - binding.sources.begin());
        return place < binding.sources.size() ? 1U << place : 0;
    }
};

struct Actions::Entry {
    /// input.game.dash = space, pad:a
    class Var final : public CVarBase {
      public:
        MLE_NO_COPY_MOVE(Var)

        Var(Actions& actions, Entry& entry) :
            CVarBase("input." + entry.name, "Alternatives have a comma between them, modifiers a +", true),
            actions_(actions),
            entry_(entry) {
            actions_.bind(entry_, entry_.def.bindings);
            add();
        }
        ~Var() { remove(); }

        [[nodiscard]] std::string toString() const override { return input::toString(entry_.bindings()); }
        [[nodiscard]] std::string defaultToString() const override { return input::toString(entry_.def.bindings); }
        Result setFromString(std::string_view text) override {
            const auto bindings_r = parseBindings(text, entry_.def.type);
            if (!bindings_r.has_value()) {
                MLE_W("{}: {}", name(), bindings_r.error());
                return Result::INVALID_ARGUMENT;
            }
            actions_.bind(entry_, *bindings_r);
            markChanged();
            return Result::OK;
        }
        void reset() override {
            actions_.bind(entry_, entry_.def.bindings);
            markChanged();
        }
        [[nodiscard]] CVarInfo info() const override { return {.type = CVarInfo::Type::BINDING}; }

      private:
        Actions& actions_;
        Entry& entry_;
    };

    std::string name;
    Action state{};
    u32 late_releases = 0;  // Counted in the next update
    u32 turn_presses = 0;   // In all updates of this turn
    u32 turn_releases = 0;
    u32 layer = 0;  // Of its context, higher is further up. 0 is not active.

    Definition def{};
    std::vector<Way> ways{};
    std::unique_ptr<Var> var{};  // Nothing for a name that no file has.
    bool reported = false;       // As unknown

    [[nodiscard]] bool isButton() const { return def.type == ActionType::BUTTON; }
    [[nodiscard]] std::vector<Binding> bindings() const {
        std::vector<Binding> ret;
        std::ranges::transform(ways, std::back_inserter(ret), &Way::binding);
        return ret;
    }

    /// Of the binding that is furthest from the middle.
    [[nodiscard]] vec2f position() const {
        vec2f best{};
        for (const Way& way : ways) {
            vec2f v = way.moved;
            for (usize i = 0; i < way.binding.sources.size(); ++i) {
                v += (way.down >> i & 1U) != 0 ? directionOf(def.type, i) : vec2f{};
            }
            const Source source = way.binding.sources[0];
            const bool has_end = source < Source::MOUSE || source > Source::WHEEL_X;
            const f32 length = glm::length(v);
            v = has_end && length > 1.0F ? v / length : v;
            best = glm::length2(v) > glm::length2(best) ? v : best;
        }
        return best;
    }

    void showPosition() {
        const vec2f v = isButton() ? vec2f{state.down ? 1.0F : 0.0F, 0.0F} : position();
        state.value = def.type == ActionType::AXIS2 ? 0.0F : v.x;
        state.axis = def.type == ActionType::AXIS2 ? v : vec2f{};
    }
};

Actions::Actions() = default;
Actions::~Actions() = default;

Result Actions::load(const std::string& module) {
    if (!std::ranges::contains(modules_, module)) {
        modules_.push_back(module);
    }
    return readFiles();
}

void Actions::reload(std::span<const std::string> files) {
    if (std::ranges::any_of(modules_, [files](const auto& module) { return std::ranges::contains(files, fmt::format("{}{}", module, Words::LUA)); })) {
        std::ignore = readFiles();
    }
}

Result Actions::readFiles() {
    MLE_CHECK(lua_ != nullptr, "Actions come from Lua files, but there is no Lua");
    Definitions definitions;
    Result res = Result::OK;
    for (const auto& module : modules_) {
        const Result file_res = readActions(*lua_, module, definitions);
        res = isError(file_res) ? file_res : res;
    }

    for (auto& [name, entry] : entries_) {
        if (!definitions.contains(name)) {
            entry->var.reset();
            bind(*entry, {});
        }
    }
    for (auto& [name, def] : definitions) {
        auto& entry = entries_[name];
        entry = entry ? std::move(entry) : std::make_unique<Entry>(name);
        if (def.bindings.empty() && entry->var) {
            continue;  // Until the mistake is gone, it stays as it was.
        }
        if (def.bindings.empty()) {
            def.bindings.emplace_back();
        }
        entry->var.reset();  // The console remembers what the player has chosen and tells it to the new one.
        entry->def = std::move(def);
        entry->state.type = entry->def.type;
        entry->var = std::make_unique<Entry::Var>(*this, *entry);
    }
    arrange();
    ++version_;
    return res;
}

Actions::Entry& Actions::find(std::string_view name) {
    auto it = entries_.find(name);
    if (it == entries_.end()) {
        it = entries_.emplace(name, std::make_unique<Entry>(std::string{name})).first;
    }
    Entry& entry = *it->second;
    if (!entry.var && !std::exchange(entry.reported, true)) {
        const auto text = whyMissing(name);
        if (lua_ != nullptr) {
            lua_->reportError(lua_->currentPlace().prefix() + text);
        } else {
            MLE_E("{}", text);
        }
    }
    return entry;
}

std::string Actions::whyMissing(std::string_view name) const {
    std::vector<std::string> names;
    for (const auto& [other, known] : entries_) {
        if (known->var) {
            names.push_back(other);
        }
    }
    if (std::ranges::contains(names, name)) {
        return "";
    }
    const auto match = closestMatch(name, names);
    return fmt::format("there is no action \"{}\"{}", name, match.empty() ? "" : fmt::format(", did you mean \"{}\"?", match));
}

const Action& Actions::get(std::string_view name) {
    return find(name).state;
}

std::vector<std::string> Actions::names(std::string_view context) {
    std::vector<std::tuple<std::ptrdiff_t, usize, std::string>> found;
    for (const auto& [name, entry] : entries_) {
        if (entry->var && contextOf(name) == context) {
            const auto& module = entry->def.module;
            const auto place = lua_ != nullptr ? lua_->placeOf(name, module) : std::nullopt;
            found.emplace_back(std::ranges::find(modules_, module) - modules_.begin(), place.value_or(std::numeric_limits<usize>::max()), name);
        }
    }
    std::ranges::sort(found);
    std::vector<std::string> ret;
    std::ranges::move(found | std::views::elements<2>, std::back_inserter(ret));
    return ret;
}

std::vector<Binding> Actions::bindings(std::string_view name) {
    return find(name).bindings();
}

Result Actions::rebind(std::string_view name, usize slot, std::string_view binding) {
    const Entry& entry = find(name);
    if (!entry.var) {
        return Result::NOT_FOUND;
    }
    const auto binding_r = parseBindings(binding, entry.def.type);
    if (slot >= MAX_SLOTS || !binding_r.has_value() || binding_r->size() != 1) {
        MLE_W("{} cannot have the binding \"{}\": {}", name, binding, binding_r.error_or("there are 8 slots for one binding each"));
        return Result::INVALID_ARGUMENT;
    }
    auto all = entry.bindings();
    all.resize(std::max(all.size(), slot + 1));
    all[slot] = binding_r->front();
    return entry.var->setFromString(toString(all));
}

Result Actions::reset(std::string_view name) {
    const Entry& entry = find(name);
    return entry.var ? entry.var->setFromString(entry.var->defaultToString()) : Result::NOT_FOUND;
}

std::vector<std::string> Actions::conflicts(std::string_view name) {
    const auto mine = bindings(name);
    const auto is_same = [](const Binding& a, const Binding& b) {
        return a.mods == b.mods && std::ranges::any_of(a.sources, [&b](Source s) { return s != Source::NONE && b.uses(s); });
    };
    std::vector<std::string> ret;
    for (const auto& [other, entry] : entries_) {
        const auto collides = [&](const Way& way) { return std::ranges::any_of(mine, [&](const Binding& b) { return is_same(b, way.binding); }); };
        const bool is_near = contextOf(other) == contextOf(name) || contextOf(other) == ENGINE;  // Which takes its keys from everybody.
        if (other != name && is_near && std::ranges::any_of(entry->ways, collides)) {
            ret.push_back(other);
        }
    }
    return ret;
}

bool Actions::isFor(Source source, KeyModFlags held, std::string_view name) {
    const auto most_mods = [&](const Entry& entry) {
        i32 most = -1;
        for (const Way& way : entry.ways) {
            most = way.bitOf(source) != 0 && held.all(way.binding.mods) ? std::max(most, count(way.binding.mods)) : most;
        }
        return most;
    };
    const Entry& entry = find(name);
    const i32 mine = entry.isButton() ? most_mods(entry) : -1;
    return mine >= 0 && std::ranges::all_of(entries_, [&](const auto& item) {
               return contextOf(item.first) != contextOf(name) || most_mods(*item.second) <= mine;  // Ctrl+S is no S for the others.
           });
}

void Actions::bind(Entry& entry, const std::vector<Binding>& bindings) {
    letGo(entry);
    entry.ways.clear();
    for (const Binding& binding : bindings) {
        entry.ways.push_back({.binding = binding});
    }
    ++version_;
}

u32 Actions::push(std::string_view context, Context kind) {
    static u32 last_id = 0;  // A handle can be older than this object, so no number comes twice.
    if (std::ranges::none_of(entries_, [context](const auto& item) { return item.second->var && contextOf(item.first) == context; })) {
        MLE_E("There are no actions for the context \"{}\"", context);
    }
    auto place = pushed_.end();
    while (context != UI && place != pushed_.begin() && std::prev(place)->context == UI) {
        --place;  // A page is open, and the game starts something behind it.
    }
    pushed_.insert(place, {.id = ++last_id, .context = std::string{context}, .kind = kind});
    arrange();
    return last_id;
}

void Actions::pop(u32 id) {
    std::erase_if(pushed_, [id](const Pushed& pushed) { return pushed.id == id; });
    arrange();
}

void Actions::arrange() {
    for (auto& [name, entry] : entries_) {
        entry->layer = layerOf(contextOf(name));
        if (entry->layer == 0) {
            letGo(*entry);
        }
    }
}

u32 Actions::layerOf(std::string_view context) const {
    if (context == ENGINE) {
        return std::numeric_limits<u32>::max();
    }
    for (usize i = pushed_.size(); i > 0; --i) {
        if (pushed_[i - 1].context == context) {
            return as<u32>(i);
        }
        if (pushed_[i - 1].kind == Context::EXCLUSIVE) {
            break;
        }
    }
    return 0;
}

void Actions::letGo(Entry& entry) {
    for (Way& way : entry.ways) {
        way = {.binding = way.binding};
    }
    Action& state = entry.state;
    entry.late_releases += state.down ? 1 : 0;
    entry.turn_presses = 0;
    state = {.type = state.type, .releases = state.releases, .held_s = state.held_s};
}

void Actions::begin() {
    for (auto& [_, entry] : entries_) {
        entry->state.presses = 0;
        entry->state.releases = std::exchange(entry->late_releases, 0);
        for (Way& way : entry->ways) {
            way.down = entry->isButton() ? way.down : 0;
            way.moved = {};
        }
    }
}

/// The bindings with the most modifiers in the topmost context. But who has it already keeps it.
Actions::Group Actions::winnerOf(Source source, KeyModFlags held) const {
    Group best;
    for (const auto& [_, entry] : entries_) {
        for (const Way& way : entry->ways) {
            const Group group{.layer = entry->layer, .mods = count(way.binding.mods)};
            if (entry->isButton() && (way.down & way.bitOf(source)) != 0) {
                return group;
            }
            if (way.binding.uses(source) && held.all(way.binding.mods)) {
                best = std::max(best, group);
            }
        }
    }
    return best;
}

/// Calls fn(entry, way) for everybody who gets it.
template <typename Fn>
void Actions::give(Source source, KeyModFlags held, const Fn& fn) {
    const Group winner = winnerOf(source, held);
    for (auto& [_, entry] : entries_) {
        for (Way& way : entry->ways) {
            const Group group{.layer = entry->layer, .mods = count(way.binding.mods)};
            if (winner.layer > 0 && group == winner && held.all(way.binding.mods) && way.bitOf(source) != 0) {
                fn(*entry, way);
            }
        }
    }
}

void Actions::keep(Source source, KeyModFlags mods) {
    give(source, mods, [source](const Entry& entry, Way& way) {
        if (!entry.isButton() && !hasPosition(source)) {
            way.down |= way.bitOf(source);
        }
    });
}

void Actions::press(Source source, KeyModFlags mods) {
    give(source, mods, [source](Entry& entry, Way& way) {
        if (!entry.isButton() && hasPosition(source)) {
            return;  // A trigger tells an axis how far it is pulled.
        }
        way.down |= way.bitOf(source);
        if (entry.isButton() && !std::exchange(entry.state.down, true)) {
            ++entry.state.presses;
            entry.state.held_s = 0.0F;
        }
    });
}

void Actions::release(Source source) {
    for (auto& [_, entry] : entries_) {
        u32 down = 0;
        for (Way& way : entry->ways) {
            way.down &= ~way.bitOf(source);
            down |= way.down;
        }
        if (down == 0 && std::exchange(entry->state.down, false)) {
            ++entry->state.releases;
        }
    }
}

void Actions::move(Source source, KeyModFlags mods, vec2f amount) {
    give(source, mods, [source, amount](const Entry& entry, Way& way) {
        const vec2f v = hasPosition(source) ? withoutDeadzone(amount, entry.def.deadzone) : amount;
        const bool is_part = way.binding.sources[1] != Source::NONE;  // pad:lt pad:rt
        way.moved += is_part ? v.x * directionOf(entry.def.type, as<usize>(std::countr_zero(way.bitOf(source)))) : v;
    });
}

void Actions::end(f32 dt) {
    for (auto& [_, entry] : entries_) {
        Action& state = entry->state;
        entry->showPosition();
        if (state.down && state.presses == 0) {
            const u32 before = repeatsUntil(state.held_s);
            state.held_s += dt;
            state.presses = entry->def.repeats ? repeatsUntil(state.held_s) - before : 0;
        } else if (!state.down && state.releases == 0) {
            state.held_s = 0.0F;
        }
        entry->turn_presses += state.presses;
        entry->turn_releases += state.releases;
        for (Way& way : entry->ways) {
            way.moved_in_turn += way.moved;
        }
    }
}

void Actions::endTurn() {
    for (auto& [_, entry] : entries_) {
        entry->state.presses = std::exchange(entry->turn_presses, 0);
        entry->state.releases = std::exchange(entry->turn_releases, 0);
        for (Way& way : entry->ways) {
            const vec2f moved = std::exchange(way.moved_in_turn, {});
            way.moved = std::ranges::any_of(way.binding.sources, hasPosition) ? way.moved : moved;  // e pad:rt
        }
        entry->showPosition();
    }
}
}  // namespace mle::input
