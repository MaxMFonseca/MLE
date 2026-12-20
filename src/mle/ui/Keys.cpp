#include "Keys.h"

#include <spdlog/fmt/fmt.h>
#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <sol/sol.hpp>
#include <tuple>
#include <utility>

#include "Fonts.h"
#include "Images.h"
#include "mle/core/Files.h"
#include "mle/lua/Convert.h"
#include "mle/lua/Errors.h"
#include "mle/lua/Lua.h"
#include "mle/lua/ToString.h"
#include "mle/utils/Color.h"
#include "mle/utils/String.h"

namespace mle::ui {
namespace {
using Words = std::span<const std::string_view>;

constexpr std::array<std::string_view, 15> AT_WORDS{"top_left",     "top",  "top_right", "left",  "center",  "right",    "bottom_left", "bottom",
                                                    "bottom_right", "fill", "above",     "below", "left_of", "right_of", "cursor"};
constexpr Words ALIGN_WORDS = Words{AT_WORDS}.first(9);
constexpr std::array<std::string_view, 2> DIR_WORDS{"column", "row"};
constexpr std::array<std::string_view, 3> SCROLL_WORDS{"x", "y", "free"};
constexpr std::array<std::string_view, 3> FIT_WORDS{"stretch", "contain", "cover"};
constexpr std::array<std::string_view, 4> FLIP_WORDS{"", "x", "y", "xy"};
constexpr std::array<std::string_view, 5> SIDE_WORDS{"left", "right", "top", "bottom", "clock"};

constexpr f32 MAX_SHARE = 10'000.0F;
constexpr int MAX_COLORS = 4096;   // Then all are forgotten, because somebody computes them.
constexpr int MAX_DEPTH = 10;      // Of tables in a value that is compared
constexpr int MAX_ENTRIES = 1000;  // In all of them together. Of a larger value it only counts whether it is the same table.
constexpr int SLOTS = 64;          // On the stack of Lua, at most three for each of these tables and some more

u64 mix(u64 hash) {
    hash = (hash ^ hash >> 32U) * 0xD6E8FEB86659FD93U;
    return hash ^ hash >> 32U;
}

/// Why a file cannot be used
std::string whyNo(std::string_view kind, std::string_view file) {
    return Files::i().has(file) ? fmt::format("\"{}\" is no {}", file, kind) : Files::i().whyMissing(file);
}
}  // namespace

struct Keys::Key {
    using Read = bool (*)(Keys& keys, Spec& spec);
    using ReadLook = bool (*)(Keys& keys, Look& look);

    std::string_view name;
    Read read = nullptr;
    ReadLook read_look = nullptr;  // Instead of the first one for a key of Look
    LookKeyFlags look{};
    bool in_style = true;
};

/// All keys, in the order of the documentation
struct Keys::List {
    static consteval Key look(std::string_view name, LookKeyFlagBits bit, Key::ReadLook read) { return {.name = name, .read_look = read, .look = bit}; }
    /// One that is not for a style
    static consteval Key own(std::string_view name, Key::Read read) { return {.name = name, .read = read, .in_style = false}; }

    static constexpr std::span<const Key> all() {
        using enum LookKeyFlagBits;
        using enum HandlerFlagBits;
        using enum Change::When;
        static constexpr std::array<Key, COUNT> LIST{{
            // What it is
            own("name", [](Keys& k, Spec&) { return k.isText() || k.wrong("a text"); }),
            own("style", [](Keys& k, Spec&) { return lua_istable(k.L_, -1) || k.wrong("a table with keys of an element"); }),
            {"text", [](Keys& k, Spec& s) { return k.text(s.text, "a text or a number"); }},
            {"image", [](Keys& k, Spec& s) { return k.image(s.image); }},
            {"image_fit", [](Keys& k, Spec& s) { return k.word(FIT_WORDS, s.image_fit); }},
            {"crop", [](Keys& k, Spec& s) { return k.crop(s.crop); }},
            {"flip", [](Keys& k, Spec& s) { return k.flip(s.flip); }},
            {"slice", [](Keys& k, Spec& s) { return k.sides(s.slice, 0.0F); }},
            {"line", [](Keys& k, Spec& s) { return k.line(s); }},
            {"thickness", [](Keys& k, Spec& s) { return k.number(s.thickness, 0.0F); }},
            {"view", [](Keys& k, Spec& s) { return k.text(s.view, "a name"); }},
            {"view_data", [](Keys&, Spec&) { return true; }},
            {"field", [](Keys& k, Spec& s) { return k.field(s); }},

            // Place
            {"at", [](Keys& k, Spec& s) { return k.at(s.place); }},
            {"cell", [](Keys& k, Spec& s) { return k.cell(s.place); }},
            {"width", [](Keys& k, Spec& s) { return k.size(s.place.size[0]); }},
            {"height", [](Keys& k, Spec& s) { return k.size(s.place.size[1]); }},
            {"min_width", [](Keys& k, Spec& s) { return k.number(s.place.min.x, 0.0F); }},
            {"max_width", [](Keys& k, Spec& s) { return k.number(s.place.max.x, 0.0F); }},
            {"min_height", [](Keys& k, Spec& s) { return k.number(s.place.min.y, 0.0F); }},
            {"max_height", [](Keys& k, Spec& s) { return k.number(s.place.max.y, 0.0F); }},
            {"aspect", [](Keys& k, Spec& s) { return k.above0(s.place.aspect); }},

            // Children
            {"dir", [](Keys& k, Spec& s) { return k.word(DIR_WORDS, s.place.dir); }},
            {"wrap", [](Keys& k, Spec& s) { return k.flag(s.place.wrap); }},
            {"columns", [](Keys& k, Spec& s) { return k.count(s.place.columns); }},
            {"gap", [](Keys& k, Spec& s) { return k.number(s.place.gap); }},
            {"align", [](Keys& k, Spec& s) { return k.word(ALIGN_WORDS, s.place.align); }},
            {"padding", [](Keys& k, Spec& s) { return k.sides(s.place.padding, -MAX_LENGTH); }},
            {"scroll", [](Keys& k, Spec& s) { return k.word(SCROLL_WORDS, s.place.scroll); }},
            {"scroll_reset", [](Keys& k, Spec& s) { return k.anyValue(s.scroll_reset); }},
            {"zoom", [](Keys& k, Spec& s) { return k.zoom(s.zoom); }},

            // Text
            {"font", [](Keys& k, Spec& s) { return k.font(s.place.font); }},
            {"font_size", [](Keys& k, Spec& s) { return k.above0(s.place.font_size); }},
            {"bold", [](Keys& k, Spec& s) { return k.flag(s.place.bold); }},
            {"max_lines", [](Keys& k, Spec& s) { return k.count(s.place.max_lines); }},
            {"typed", [](Keys& k, Spec& s) { return k.number(s.typed, 0.0F); }},

            // Look
            look("background", BACKGROUND, [](Keys& k, Look& l) { return k.colors(l.background); }),
            look("color", COLOR, [](Keys& k, Look& l) { return k.color(l.color); }),
            look("tint", TINT, [](Keys& k, Look& l) { return k.color(l.tint); }),
            look("border", BORDER, [](Keys& k, Look& l) { return k.number(l.border, 0.0F); }),
            look("border_color", BORDER_COLOR, [](Keys& k, Look& l) { return k.color(l.border_color); }),
            look("radius", RADIUS, [](Keys& k, Look& l) { return k.number(l.radius, 0.0F); }),
            look("shadow", SHADOW, [](Keys& k, Look& l) { return k.number(l.shadow, 0.0F); }),
            look("outline", OUTLINE, [](Keys& k, Look& l) { return k.number(l.outline, 0.0F); }),
            look("outline_color", OUTLINE_COLOR, [](Keys& k, Look& l) { return k.color(l.outline_color); }),
            look("opacity", OPACITY, [](Keys& k, Look& l) { return k.number(l.opacity, 0.0F, 1.0F); }),
            look("scale", SCALE, [](Keys& k, Look& l) { return k.number(l.scale, 0.0F); }),
            look("x", X, [](Keys& k, Look& l) { return k.number(l.shift.x); }),
            look("y", Y, [](Keys& k, Look& l) { return k.number(l.shift.y); }),
            look("filled", FILLED, [](Keys& k, Look& l) { return k.number(l.filled, 0.0F, 1.0F); }),
            {"filled_from", [](Keys& k, Spec& s) { return k.word(SIDE_WORDS, s.filled_from); }},

            // Movement
            {"hover", [](Keys& k, Spec& s) { return k.change(HOVER, s); }},
            {"pressed", [](Keys& k, Spec& s) { return k.change(PRESSED, s); }},
            {"transition", [](Keys& k, Spec& s) { return k.number(s.transition, 0.0F); }},
            {"glide", [](Keys& k, Spec& s) { return k.number(s.glide, 0.0F); }},
            {"enter", [](Keys& k, Spec& s) { return k.change(ENTER, s); }},
            {"exit", [](Keys& k, Spec& s) { return k.change(EXIT, s); }},
            {"flash", [](Keys& k, Spec& s) { return k.change(FLASH, s); }},
            {"loop", [](Keys& k, Spec& s) { return k.change(LOOP, s); }},

            // Input
            own("on_click", [](Keys& k, Spec& s) { return k.function(ON_CLICK, s); }),
            own("on_right_click", [](Keys& k, Spec& s) { return k.function(ON_RIGHT_CLICK, s); }),
            own("on_hover", [](Keys& k, Spec& s) { return k.function(ON_HOVER, s); }),
            own("on_slide", [](Keys& k, Spec& s) { return k.function(ON_SLIDE, s); }),
            own("on_change", [](Keys& k, Spec& s) { return k.function(ON_CHANGE, s); }),
            own("on_action", [](Keys& k, Spec& s) { return k.actions(s); }),
            own("on_back", [](Keys& k, Spec& s) { return k.function(ON_BACK, s); }),
            own("on_outside", [](Keys& k, Spec& s) { return k.function(ON_OUTSIDE, s); }),
            own("on_typed", [](Keys& k, Spec& s) { return k.function(ON_TYPED, s); }),
            own("tooltip", [](Keys& k, Spec& s) { return k.tooltip(s); }),
            own("drag", [](Keys& k, Spec& s) { return k.anyValue(DRAG, s); }),
            {"grab", [](Keys& k, Spec& s) { return k.grab(s.grab); }},
            own("drop", [](Keys& k, Spec& s) { return k.anyValue(DROP, s); }),
            own("accepts", [](Keys& k, Spec& s) { return k.function(ACCEPTS, s); }),
            own("on_drop", [](Keys& k, Spec& s) { return k.function(ON_DROP, s); }),
            {"modal", [](Keys& k, Spec& s) { return k.modal(s); }},
            {"first", [](Keys& k, Spec& s) { return k.flag(s.first); }},
            {"disabled", [](Keys& k, Spec& s) { return k.flag(s.disabled); }},
        }};
        return LIST;
    }

    static constexpr usize find(std::string_view name) {
        usize i = 0;
        while (i < COUNT && all()[i].name != name) {
            ++i;
        }
        return i;
    }
    /// The same while the program is compiled. That fails when there is no such key.
    static consteval usize placeOf(std::string_view name) { return find(name) < COUNT ? find(name) : thereIsNoSuchKey(); }
    static usize thereIsNoSuchKey();
};

std::vector<std::string> Keys::names() {
    std::vector<std::string> names;
    for (const Key& key : List::all()) {
        names.emplace_back(key.name);
    }
    return names;
}

Keys::Keys(CI ci) :
    L_(ci.L),
    fonts_(ci.fonts),
    images_(ci.images),
    marks_{
        .color =
            [this](std::string_view name) {
                lua::pushText(L_, name);
                const auto color = colorAt(-1);
                lua_pop(L_, 1);
                return color;
            },
        .key = std::move(ci.key_name),
        .image = [this](std::string_view file) -> std::expected<u32, std::string> {
            const u32 image = images_->find(file);
            return image != 0 ? std::expected<u32, std::string>{image} : std::unexpected{whyNo("picture", file)};
        },
    } {
    lua_createtable(L_, 0, as<int>(COUNT));
    int place = 0;
    for (const Key& key : List::all()) {
        lua::pushText(L_, key.name);
        lua_pushinteger(L_, ++place);
        lua_rawset(L_, -3);
    }
    names_ref_ = luaL_ref(L_, LUA_REGISTRYINDEX);
    forgetColors();
}

Keys::~Keys() {
    luaL_unref(L_, LUA_REGISTRYINDEX, names_ref_);
    luaL_unref(L_, LUA_REGISTRYINDEX, colors_ref_);
}

void Keys::forgetColors() {
    luaL_unref(L_, LUA_REGISTRYINDEX, colors_ref_);
    lua_newtable(L_);
    colors_ref_ = luaL_ref(L_, LUA_REGISTRYINDEX);
    color_count_ = 0;
}

Spec Keys::read(int element, int last) {
    lua_checkstack(L_, SLOTS);
    if (color_count_ > MAX_COLORS) {
        forgetColors();
    }
    problems_.clear();
    given_.fill(-1);
    field_.clear();
    lua_rawgeti(L_, LUA_REGISTRYINDEX, names_ref_);
    names_ = lua_gettop(L_);
    lua_rawgeti(L_, LUA_REGISTRYINDEX, colors_ref_);
    colors_ = lua_gettop(L_);

    Spec spec;
    for (level_ = 0; level_ <= last - element; ++level_) {
        readTable(element + level_, spec);
    }
    finish(spec);
    lua_settop(L_, names_ - 1);

    // Lua has no order of its own for the keys of a table, and the same mistakes should always be told in the same one.
    std::ranges::sort(problems_, {}, [](const Problem& p) {
        return std::tuple{p.level, List::find(std::string_view{p.key}.substr(0, p.key.find('.'))), std::string_view{p.key}, std::string_view{p.text}};
    });
    return spec;
}

void Keys::readTable(int table, Spec& spec) {
    const int top = lua_gettop(L_);
    int options = 0;
    if (level_ > 0) {  // The metatable of what a component was given says which options it has.
        lua_getmetatable(L_, table);
        lua_getfield(L_, -1, "kind");
        lua_getfield(L_, -1, "declared");
        options = lua_gettop(L_);
    }
    lua_pushliteral(L_, "style");
    if (options != 0) {
        lua_pushvalue(L_, -1);
        lua_rawget(L_, options);
        const bool is_option = !lua_isnil(L_, -1);
        lua_pop(L_, 1);
        lua_rawget(L_, is_option ? names_ : table);  // Of the names it is a number, so no table.
    } else {
        lua_rawget(L_, table);
    }
    if (lua_istable(L_, -1)) {
        around_.emplace_back("style");
        readKeys(lua_gettop(L_), 0, spec);
        around_.pop_back();
    }
    readKeys(table, options, spec);
    lua_settop(L_, top);
}

void Keys::readKeys(int table, int options, Spec& spec) {
    lua_pushnil(L_);
    while (lua_next(L_, table) != 0) {
        readEntry(options, spec);
        lua_pop(L_, 1);
    }
}

void Keys::readEntry(int options, Spec& spec) {
    const bool is_style = !around_.empty();
    if (lua_type(L_, -2) == LUA_TNUMBER) {
        if (is_style) {
            key_ = {};
            add("a style has no children");
        }
        return;
    }
    if (options != 0) {
        lua_pushvalue(L_, -2);
        lua_rawget(L_, options);
        const bool is_option = !lua_isnil(L_, -1);
        lua_pop(L_, 1);
        if (is_option) {
            return;
        }
    }
    const Key* const key = findKey(-2);
    if (key == nullptr) {
        auto known = names();
        if (options != 0) {
            for (lua_pushnil(L_); lua_next(L_, options) != 0; lua_pop(L_, 1)) {
                if (lua_type(L_, -2) == LUA_TSTRING) {
                    known.emplace_back(lua_tostring(L_, -2));
                }
            }
        }
        unknown(known, options != 0);
        return;
    }
    if (isFalse()) {
        return;
    }
    key_ = key->name;
    if (is_style && !key->in_style) {
        add(fmt::format("a style cannot have \"{}\", only what an element looks like", key->name));
        return;
    }
    if (key->read_look != nullptr ? key->read_look(*this, spec.look) : key->read(*this, spec)) {
        spec.look.given |= key->look;
        given_[as<usize>(key - List::all().data())] = level_;
    }
}

const Keys::Key* Keys::findKey(int index) const {
    lua_pushvalue(L_, index);
    lua_rawget(L_, names_);
    const auto place = as<usize>(lua_tointeger(L_, -1));
    lua_pop(L_, 1);
    return place > 0 ? &List::all()[place - 1] : nullptr;
}

void Keys::finish(Spec& spec) {
    using enum HandlerFlagBits;
    Place& place = spec.place;
    const auto is_given = [&](usize key) { return given_[key] >= 0; };

    if (place.columns > 0 && (is_given(List::placeOf("dir")) || place.wrap)) {
        report("columns", R"("columns" makes a grid, it cannot be together with "dir" or "wrap")");
        place.dir = Dir::COLUMN;
        place.wrap = false;
    } else if (place.wrap && place.dir != Dir::ROW) {
        report("wrap", R"("wrap" needs dir = "row")");
        place.wrap = false;
    }
    if (is_given(List::placeOf("zoom")) && place.scroll != Scroll::FREE) {
        report("zoom", R"("zoom" needs scroll = "free")");
        spec.zoom = Spec{}.zoom;
    }
    if (is_given(List::placeOf("cell")) && is_given(List::placeOf("at"))) {
        report("cell", R"("cell" cannot be together with "at")");
    }
    if (spec.line_points > 0 && spec.look.border > 0.0F) {
        report("line", R"("line" cannot be together with "border", its width is "thickness")");
        spec.look.border = 0.0F;
    }
    if (spec.handlers.all(ON_SLIDE | DRAG)) {
        report("on_slide", R"("on_slide" cannot be together with "drag")");
        spec.handlers.clear(ON_SLIDE);
    }
    if (spec.handlers.all(ON_CLICK | DRAG)) {
        report("drag", R"("drag" cannot be together with "on_click": accept on a pad picks it up)");
        spec.handlers.clear(DRAG);
    }

    if (is_given(List::placeOf("cell"))) {
        place.at = At::CELL;
    } else if (!is_given(List::placeOf("at")) && (place.modal || spec.line_points > 0)) {
        place.at = place.modal ? At::CENTER : At::TOP_LEFT;
    }
    if (place.modal && place.at == At::WORLD) {
        report("modal", R"("modal" cannot be together with a place in the world)");
        place.modal = false;
        spec.modal_color.reset();
    }
    if (!is_given(List::placeOf("align")) && place.dir == Dir::ROW) {
        place.align = At::LEFT;
    }

    if (spec.is_field) {
        if (is_given(List::placeOf("text"))) {
            report("field", R"("field" cannot be together with "text")");
        }
        spec.text = std::move(field_);
        readPlain(spec.text, spec.letters);
    } else if (auto problem = readMarks(spec.text, marks_, spec.letters); !problem.empty()) {
        report("text", std::move(problem));
    }
}

void Keys::report(std::string_view key, std::string text) {
    problems_.push_back({.level = std::max(0, given_[List::find(key)]), .key = std::string{key}, .text = std::move(text)});
}

void Keys::add(std::string text) {
    std::string key = fmt::format("{}", fmt::join(around_, "."));
    if (!key_.empty()) {
        key += key.empty() ? "" : ".";
        key += key_;
    }
    problems_.push_back({.level = level_, .key = std::move(key), .text = std::move(text)});
}

bool Keys::wrong(std::string_view expected) {
    const bool is_inside = !around_.empty() && around_.back() != "style";
    add(fmt::format("\"{}\"{} expects {}, not {}", key_, is_inside ? fmt::format(" in \"{}\"", around_.back()) : "", expected,
                    lua::describe(sol::object{L_, -1})));
    return false;
}

void Keys::unknown(std::span<const std::string> known, bool is_given_to_component) {
    const bool is_text = lua_type(L_, -2) == LUA_TSTRING;
    const auto name = lua::describe(sol::object{L_, -2});
    key_ = is_text ? std::string_view{lua_tostring(L_, -2)} : std::string_view{};
    std::string text =
        is_given_to_component ? fmt::format("{} is no option of this component and no key of an element", name) : fmt::format("unknown key {}", name);
    if (!around_.empty()) {
        text += fmt::format(" in \"{}\"", around_.back());
    }
    if (const auto meant = closestMatch(key_, known); !meant.empty()) {
        text += fmt::format(", did you mean \"{}\"?", meant);
    }
    add(std::move(text));
}

// Single values ---------------------------------------------------------------------------------------------------------------------------

bool Keys::isFalse() const {
    return lua_isboolean(L_, -1) && lua_toboolean(L_, -1) == 0;
}

bool Keys::isText() const {
    return lua_type(L_, -1) == LUA_TSTRING || lua_type(L_, -1) == LUA_TNUMBER;
}

std::optional<f32> Keys::numberAt(int index) const {
    const f64 n = lua_type(L_, index) == LUA_TNUMBER ? lua_tonumber(L_, index) : nan<f64>();
    return std::isfinite(n) ? std::optional{as<f32>(std::clamp<f64>(n, -MAX_LENGTH, MAX_LENGTH))} : std::nullopt;
}

bool Keys::number(f32& to, f32 least, f32 most) {
    const auto n = numberAt(-1);
    if (!n) {
        return wrong("a number");
    }
    to = std::clamp(*n, least, most);
    return true;
}

bool Keys::above0(f32& to) {
    constexpr f32 LEAST = 0.001F;
    const auto n = numberAt(-1);
    if (!n || *n <= 0.0F) {
        return wrong("a number above 0");
    }
    to = std::max(*n, LEAST);
    return true;
}

bool Keys::count(u16& to) {
    const auto n = numberAt(-1);
    if (!n || *n < 1.0F || *n != std::floor(*n)) {
        return wrong("a whole number from 1");
    }
    to = as<u16>(std::min(*n, as<f32>(max<u16>())));
    return true;
}

bool Keys::flag(bool& to) {
    if (!lua_isboolean(L_, -1)) {
        return wrong("true or false");
    }
    to = true;
    return true;
}

template <typename E>
bool Keys::word(std::span<const std::string_view> words, E& to) {
    const std::string_view text = lua_type(L_, -1) == LUA_TSTRING ? lua_tostring(L_, -1) : "?";
    const auto found = std::ranges::find(words, text);
    if (found == words.end()) {
        return wrong(fmt::format("\"{}\" or \"{}\"", fmt::join(words.first(words.size() - 1), "\", \""), words.back()));
    }
    to = as<E>(found - words.begin());
    return true;
}

bool Keys::text(std::string& to, std::string_view expected) {
    if (!isText()) {
        return wrong(expected);
    }
    usize size = 0;
    const char* const text = lua_tolstring(L_, -1, &size);
    to.assign(text, size);
    return true;
}

bool Keys::field(Spec& spec) {
    const bool ok = text(field_, "a text or a number");
    spec.is_field = spec.is_field || ok;
    return ok;
}

bool Keys::anyValue(u64& hash) const {
    hash = hashOf();
    return true;
}

bool Keys::anyValue(HandlerFlagBits bit, Spec& spec) {
    spec.handlers.set(bit);
    return true;
}

bool Keys::image(u32& to) {
    if (lua_type(L_, -1) != LUA_TSTRING) {
        return wrong("the name of a file");
    }
    const std::string_view file = lua_tostring(L_, -1);
    const u32 image = images_->find(file);
    if (image == 0) {
        add(whyNo("picture", file));
        return false;
    }
    to = image;
    return true;
}

bool Keys::font(u16& to) {
    if (lua_type(L_, -1) != LUA_TSTRING) {
        return wrong("the name of a file");
    }
    const std::string_view file = lua_tostring(L_, -1);
    const u16 font = fonts_->find(file);
    if (font == 0) {
        add(whyNo("font", file));
        return false;
    }
    to = font;
    return true;
}

std::optional<Size> Keys::sizeAt(int index) const {
    if (const auto units = numberAt(index)) {
        return Size{*units, Size::Kind::UNITS};
    }
    std::string_view text = lua_type(L_, index) == LUA_TSTRING ? lua_tostring(L_, index) : "";
    if (text == "rest") {
        return Size{0.0F, Size::Kind::REST};
    }
    if (text == "fit") {
        return Size{};
    }
    if (!text.ends_with('%')) {
        return std::nullopt;
    }
    text.remove_suffix(1);
    const f64 percent = strTo<f64>(text).value_or(nan<f64>());
    return std::isfinite(percent) ? std::optional{Size{as<f32>(std::clamp<f64>(percent / 100.0, -MAX_SHARE, MAX_SHARE)), Size::Kind::SHARE}} : std::nullopt;
}

bool Keys::size(Size& to) {
    const auto size = sizeAt(-1);
    if (!size) {
        return wrong(R"(a number, "50%", "rest" or "fit")");
    }
    to = *size;
    return true;
}

std::optional<u32> Keys::colorAt(int index) {
    if (lua_type(L_, index) != LUA_TSTRING) {
        const sol::object value{L_, index};
        return value.is<Color>() ? std::optional{value.as<Color>().asABGR()} : std::nullopt;
    }
    lua_pushvalue(L_, index);
    lua_pushvalue(L_, -1);
    lua_rawget(L_, colors_);
    std::optional<u32> color;
    if (lua_isnil(L_, -1)) {
        lua_pop(L_, 1);
        color = parseColor(lua_tostring(L_, -1));
        lua_pushvalue(L_, -1);
        if (color) {
            lua_pushnumber(L_, *color);
        } else {
            lua_pushboolean(L_, 0);
        }
        lua_rawset(L_, colors_);
        ++color_count_;
    } else {
        color = lua_isnumber(L_, -1) ? std::optional{as<u32>(lua_tonumber(L_, -1))} : std::nullopt;
        lua_pop(L_, 1);
    }
    lua_pop(L_, 1);
    return color;
}

std::optional<u32> Keys::parseColor(std::string_view text) const {
    const usize slash = text.find('/');
    const std::string name{text.substr(0, slash)};
    const f32 percent = slash == std::string_view::npos ? 100.0F : strTo<f32>(text.substr(slash + 1)).value_or(-1.0F);
    if (!(percent >= 0.0F && percent <= 100.0F)) {
        return std::nullopt;
    }
    auto color_r = Color::parse(name);
    if (!color_r) {
        const auto colors = Lua::of(L_).getGlobal("Colors");
        const auto color = colors.is<sol::table>() ? colors.as<sol::table>().raw_get<sol::object>(name) : sol::object{};
        if (!color.is<Color>()) {
            return std::nullopt;
        }
        color_r = color.as<Color>();
    }
    return color_r->withA(color_r->a * percent / 100.0F).asABGR();
}

bool Keys::color(u32& to) {
    const auto color = colorAt(-1);
    if (!color) {
        return wrong(R"(a colour like "slate800", "slate800/75" or "#1E293B")");
    }
    to = *color;
    return true;
}

bool Keys::colors(std::array<u32, 4>& to) {
    if (!lua_istable(L_, -1)) {
        const auto color = colorAt(-1);
        if (!color) {
            return wrong("a colour or { top = , bottom = }");
        }
        to.fill(*color);
        return true;
    }
    constexpr std::array<std::string_view, 8> WORDS{"top", "bottom", "left", "right", "top_left", "top_right", "bottom_left", "bottom_right"};
    constexpr std::array<std::array<bool, 4>, 8> CORNERS{{{true, true},
                                                          {false, false, true, true},
                                                          {true, false, true},
                                                          {false, true, false, true},
                                                          {true},
                                                          {false, true},
                                                          {false, false, true},
                                                          {false, false, false, true}}};
    std::array<std::optional<u32>, 8> given;
    fields(WORDS, [&](usize i) {
        u32 color = 0;
        if (this->color(color)) {
            given[i] = color;
        }
    });
    to.fill(0);
    for (usize i = 0; i < WORDS.size(); ++i) {
        for (usize corner = 0; corner < to.size(); ++corner) {
            to[corner] = CORNERS[i][corner] ? given[i].value_or(to[corner]) : to[corner];
        }
    }
    return true;
}

bool Keys::sides(Sides& to, f32 least) {
    if (const auto all = numberAt(-1)) {
        const vec2f side{std::max(*all, least)};
        to = {side, side};
        return true;
    }
    if (!lua_istable(L_, -1)) {
        return wrong("a number or { x = , y = , left = , top = , right = , bottom = }");
    }
    constexpr std::array<std::string_view, 6> WORDS{"x", "y", "left", "top", "right", "bottom"};
    std::array<std::optional<f32>, 6> given;
    fields(WORDS, [&](usize i) {
        f32 side = 0.0F;
        if (number(side, least)) {
            given[i] = side;
        }
    });
    const f32 x = given[0].value_or(0.0F);
    const f32 y = given[1].value_or(0.0F);
    to = {.start = {given[2].value_or(x), given[3].value_or(y)}, .end = {given[4].value_or(x), given[5].value_or(y)}};
    return true;
}

bool Keys::numbers(std::span<f32> to, std::string_view expected) {
    if (!lua_istable(L_, -1) || lua_objlen(L_, -1) != to.size()) {
        return wrong(expected);
    }
    std::array<f32, 8> list{};
    for (usize i = 0; i < to.size(); ++i) {
        lua_rawgeti(L_, -1, as<int>(i + 1));
        const auto n = numberAt(-1);
        lua_pop(L_, 1);
        if (!n) {
            return wrong(expected);
        }
        list[i] = *n;
    }
    std::copy_n(list.begin(), to.size(), to.begin());
    return true;
}

bool Keys::line(Spec& spec) {
    std::array<f32, 8> list{};
    const usize size = lua_istable(L_, -1) && lua_objlen(L_, -1) == list.size() ? list.size() : list.size() / 2;
    if (!numbers(std::span{list}.first(size), "4 or 8 numbers")) {
        return false;
    }
    spec.line = {vec2f{list[0], list[1]}, vec2f{list[2], list[3]}, vec2f{list[4], list[5]}, vec2f{list[6], list[7]}};
    spec.line_points = as<u8>(size / 2);
    return true;
}

bool Keys::crop(vec4f& to) {
    constexpr std::string_view EXPECTED = "{ x, y, width, height } in pixels of the picture";
    std::array<f32, 4> list{};
    if (!numbers(list, EXPECTED)) {
        return false;
    }
    if (list[2] <= 0.0F || list[3] <= 0.0F) {
        return wrong(EXPECTED);
    }
    to = {list[0], list[1], list[2], list[3]};
    return true;
}

bool Keys::zoom(vec2f& to) {
    constexpr std::string_view EXPECTED = "{ min, max }, both above 0";
    std::array<f32, 2> list{};
    if (!numbers(list, EXPECTED)) {
        return false;
    }
    if (list[0] <= 0.0F || list[1] < list[0]) {
        return wrong(EXPECTED);
    }
    to = {list[0], list[1]};
    return true;
}

bool Keys::grab(std::optional<vec2f>& to) {
    std::array<f32, 2> list{};
    if (!numbers(list, "{ x, y }")) {
        return false;
    }
    to = {list[0], list[1]};
    return true;
}

bool Keys::flip(std::array<bool, 2>& to) {
    u8 axes = 0;  // 1 for x, 2 for y
    if (!word(FLIP_WORDS, axes)) {
        return false;
    }
    to = {(axes & 1U) != 0, (axes & 2U) != 0};
    return true;
}

bool Keys::at(Place& place) {
    constexpr std::string_view EXPECTED =
        R"(one of the nine words like "top_left", "fill", "above", "below", "left_of", "right_of", "cursor", { x, y } or a place in the world { x, y, z })";
    if (lua_type(L_, -1) == LUA_TSTRING) {
        const auto found = std::ranges::find(AT_WORDS, std::string_view{lua_tostring(L_, -1)});
        if (found == AT_WORDS.end()) {
            return wrong(EXPECTED);
        }
        place.at = as<At>(found - AT_WORDS.begin());
        return true;
    }
    if (lua_istable(L_, -1) && lua_objlen(L_, -1) == 3) {
        std::array<f32, 3> list{};
        if (!numbers(list, EXPECTED)) {
            return false;
        }
        place.world = {list[0], list[1], list[2]};
        place.at = At::WORLD;
        return true;
    }
    if (!lua_istable(L_, -1) || lua_objlen(L_, -1) != 2) {
        return wrong(EXPECTED);
    }
    std::array<Size, 2> point{};
    for (usize i = 0; i < 2; ++i) {
        lua_rawgeti(L_, -1, as<int>(i + 1));
        const auto size = sizeAt(-1);
        lua_pop(L_, 1);
        if (!size || size->kind == Size::Kind::FIT || size->kind == Size::Kind::REST) {
            return wrong(EXPECTED);
        }
        point[i] = *size;
    }
    place.point = point;
    place.at = At::POINT;
    return true;
}

bool Keys::cell(Place& place) {
    constexpr std::string_view EXPECTED = "{ column, row } or { column, row, columns, rows }, whole numbers from 1";
    const usize size = lua_istable(L_, -1) ? lua_objlen(L_, -1) : 0;
    if (size < 2 || size > 4) {
        return wrong(EXPECTED);
    }
    std::array<f32, 4> list{1.0F, 1.0F, 1.0F, 1.0F};
    if (!numbers(std::span{list}.first(size), EXPECTED)) {
        return false;
    }
    if (std::ranges::any_of(list, [](f32 n) { return n < 1.0F || n != std::floor(n); })) {
        return wrong(EXPECTED);
    }
    std::ranges::transform(list, place.cell.begin(), [](f32 n) { return as<u16>(std::min(n, as<f32>(max<u16>()))); });
    return true;
}

bool Keys::modal(Spec& spec) {
    if (lua_isboolean(L_, -1)) {
        spec.modal_color.reset();
    } else if (const auto color = colorAt(-1)) {
        spec.modal_color = color;
    } else {
        return wrong(R"(true or a colour like "black/50")");
    }
    spec.place.modal = true;
    return true;
}

bool Keys::function(HandlerFlagBits bit, Spec& spec) {
    if (!lua_isfunction(L_, -1)) {
        return wrong("a function");
    }
    spec.handlers.set(bit);
    return true;
}

bool Keys::tooltip(Spec& spec) {
    if (!isText() && !lua_isfunction(L_, -1)) {
        return wrong("a text, or a function that returns an element");
    }
    spec.handlers.set(HandlerFlagBits::TOOLTIP);
    return true;
}

bool Keys::actions(Spec& spec) {
    if (!lua_istable(L_, -1)) {
        return wrong(R"({ ["ui.next_tab"] = function })");
    }
    for (lua_pushnil(L_); lua_next(L_, -2) != 0; lua_pop(L_, 1)) {
        const sol::object name{L_, -2};
        const auto action = lua::to<std::string>(name).value_or(lua::toString(name));
        if (const auto key_r = marks_.key(action); !key_r) {
            add(key_r.error());
        } else if (!lua_isfunction(L_, -1) && !isFalse()) {
            add(fmt::format("{} in \"on_action\" expects a function, not {}", lua::describe(name), lua::describe(sol::object{L_, -1})));
        }
    }
    spec.handlers.set(HandlerFlagBits::ON_ACTION);
    return true;
}

bool Keys::change(Change::When when, Spec& spec) {
    using enum Change::When;
    if (!lua_istable(L_, -1)) {
        return wrong("a table like { background = \"slate600\" }");
    }
    const bool has_time = when != HOVER && when != PRESSED;
    const std::string_view state = key_;
    Change change{.when = when};
    bool has_on = false;
    around_.push_back(state);
    for (lua_pushnil(L_); lua_next(L_, -2) != 0; lua_pop(L_, 1)) {
        const Key* const key = findKey(-2);
        const std::string_view name = lua_type(L_, -2) == LUA_TSTRING ? lua_tostring(L_, -2) : "";
        key_ = name;
        if (when == FLASH && name == "on") {
            change.on = hashOf();  // Here false is a value like any other.
            has_on = true;
        } else if (has_time && name == "time") {
            isFalse() || number(change.time, 0.0F);
        } else if (key == nullptr) {
            std::vector<std::string> known;
            for (const Key& each : List::all()) {
                if (each.read_look != nullptr) {
                    known.emplace_back(each.name);
                }
            }
            unknown(known, false);
        } else if (key->read_look == nullptr) {
            add(fmt::format("\"{}\" cannot change \"{}\", only the look: colours, border, radius, shadow, outline, opacity, scale, x, y, filled", state, name));
        } else if (!isFalse() && key->read_look(*this, change.look)) {
            change.look.given |= key->look;
        }
    }
    around_.pop_back();
    key_ = state;
    if (when == FLASH && !has_on) {
        add(R"("flash" needs "on")");
        return false;
    }
    const auto place = std::ranges::lower_bound(spec.changes, when, {}, &Change::when);
    if (place != spec.changes.end() && place->when == when) {
        *place = change;
    } else {
        spec.changes.insert(place, change);
    }
    return true;
}

void Keys::fields(std::span<const std::string_view> words, auto&& read) {
    const std::string_view outer = key_;
    around_.push_back(outer);
    for (lua_pushnil(L_); lua_next(L_, -2) != 0; lua_pop(L_, 1)) {
        const auto place = std::ranges::find(words, std::string_view{lua_type(L_, -2) == LUA_TSTRING ? lua_tostring(L_, -2) : ""});
        if (place == words.end()) {
            unknown(std::vector<std::string>(words.begin(), words.end()), false);
        } else if (!isFalse()) {
            key_ = *place;
            read(as<usize>(place - words.begin()));
        }
    }
    around_.pop_back();
    key_ = outer;
}

u64 Keys::hashOf() const {
    int entries = 0;
    const u64 hash = hashAt(-1, 0, entries);
    // Never 0, that is a table without the key.
    return (entries <= MAX_ENTRIES ? hash : mix(rAs<uintptr_t>(lua_topointer(L_, -1)))) | 1U;
}

u64 Keys::hashAt(int index, int depth, int& entries) const {
    const int type = lua_type(L_, index);
    u64 hash = 0;
    switch (type) {
        case LUA_TNUMBER: {
            const f64 n = lua_tonumber(L_, index);
            hash = std::isnan(n) ? 1 : std::hash<f64>{}(n);
            break;
        }
        case LUA_TSTRING: {
            usize size = 0;
            const char* const text = lua_tolstring(L_, index, &size);
            hash = std::hash<std::string_view>{}({text, size});
            break;
        }
        case LUA_TBOOLEAN:
            hash = lua_toboolean(L_, index) != 0 ? 1 : 0;
            break;
        case LUA_TFUNCTION:
            break;  // Two functions count as the same one, as for every other key.
        case LUA_TTABLE: {
            const int top = lua_gettop(L_);
            entries += depth == MAX_DEPTH ? MAX_ENTRIES + 1 : 0;
            lua_pushvalue(L_, index);
            for (lua_pushnil(L_); entries <= MAX_ENTRIES && lua_next(L_, -2) != 0; lua_pop(L_, 1)) {
                ++entries;
                hash += mix(hashAt(-2, depth + 1, entries) * 3 + hashAt(-1, depth + 1, entries));  // A sum, because the order means nothing.
            }
            lua_settop(L_, top);
            break;
        }
        default:
            hash = rAs<uintptr_t>(lua_topointer(L_, index));
    }
    return mix(hash + as<u64>(type) * 0x9E3779B97F4A7C15U);
}
}  // namespace mle::ui
