#pragma once

#include <array>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Spec.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

struct lua_State;

namespace mle::ui {
class Fonts;
class Images;

/// Reads the table of an element. Keys.cpp has one list with all keys: a new one is a line in there, and one in res/mle/types.lua.
class Keys final {
  public:
    MLE_NO_COPY_MOVE(Keys)

    struct CreateInfo {
        lua_State* L = nullptr;
        Fonts* fonts = nullptr;
        Images* images = nullptr;
        /// What the player has to press for an action, or what is wrong with its name
        std::function<std::expected<std::string, std::string>(std::string_view action)> key_name{};
    };
    using CI = CreateInfo;

    /// Something that is wrong with a key. It does not count then.
    struct Problem {
        int level = 0;      ///< Of the table with the key: 0 for the element, 1 for what the component around it was given, and so on
        std::string key{};  ///< "color", or "hover.color" for a key of a table in there. Empty when it is not about one
        std::string text{};
    };

    explicit Keys(CI ci);
    ~Keys();

    /// All keys of an element
    [[nodiscard]] static std::vector<std::string> names();

    /// Reads the table of an element from the stack of Lua. Behind it, up to `last`, are the options of the components around it, from the
    /// inside to the outside: a key that is no option of the component lies over the same one of the element.
    [[nodiscard]] Spec read(int element, int last);
    /// Of the last element, in the order of the list
    [[nodiscard]] const std::vector<Problem>& problems() const { return problems_; }

    /// Colors are read anew. After files were loaded again.
    void forgetColors();

    /// A color as a table names it, nothing when there is none like that
    [[nodiscard]] std::optional<u32> parseColor(std::string_view text) const;

  private:
    struct Key;
    struct List;
    static constexpr usize COUNT = 77;

    void readTable(int table, Spec& spec);
    void readKeys(int table, int options, Spec& spec);
    void readEntry(int options, Spec& spec);
    /// What does not go together, and the defaults that depend on other keys
    void finish(Spec& spec);

    // Each of these reads the value at the top of the stack. When it is wrong, they tell that, leave `to` alone and return false.
    bool number(f32& to, f32 least = -MAX_LENGTH, f32 most = MAX_LENGTH);
    bool above0(f32& to);
    bool count(u16& to);
    bool flag(bool& to);
    bool size(Size& to);
    bool color(u32& to);
    bool colors(std::array<u32, 4>& to);
    bool sides(Sides& to, f32 least);
    /// A list with exactly so many
    bool numbers(std::span<f32> to, std::string_view expected);
    bool text(std::string& to, std::string_view expected);
    bool field(Spec& spec);
    bool image(u32& to);
    bool font(u16& to);
    bool line(Spec& spec);
    bool crop(vec4f& to);
    bool flip(std::array<bool, 2>& to);
    bool zoom(vec2f& to);
    bool grab(std::optional<vec2f>& to);
    bool at(Place& place);
    bool cell(Place& place);
    bool modal(Spec& spec);
    bool change(Change::When when, Spec& spec);
    bool function(HandlerFlagBits bit, Spec& spec);
    bool actions(Spec& spec);
    bool tooltip(Spec& spec);
    static bool anyValue(HandlerFlagBits bit, Spec& spec);
    bool anyValue(u64& hash) const;
    template <typename E>
    bool word(std::span<const std::string_view> words, E& to);
    /// Calls read(i) for every value of a table that is called words[i], and tells about the others.
    void fields(std::span<const std::string_view> words, auto&& read);

    // The value at a place on the stack, or nothing when it is wrong
    [[nodiscard]] std::optional<f32> numberAt(int index) const;
    [[nodiscard]] std::optional<Size> sizeAt(int index) const;
    [[nodiscard]] std::optional<u32> colorAt(int index);
    [[nodiscard]] bool isFalse() const;
    [[nodiscard]] bool isText() const;  ///< Or a number, which is written as Lua writes it
    /// Another number for another value. Tables count by what is in them.
    [[nodiscard]] u64 hashOf() const;
    [[nodiscard]] u64 hashAt(int index, int depth, int& entries) const;

    [[nodiscard]] const Key* findKey(int index) const;
    /// The value is something else. Always returns false.
    bool wrong(std::string_view expected);
    /// There is no key with this name. known: those that there are
    void unknown(std::span<const std::string> known, bool is_given_to_component);
    /// Something is wrong with the key that is read right now.
    void add(std::string text);
    /// The same for one that was read before
    void report(std::string_view key, std::string text);

  private:
    lua_State* L_;
    Fonts* fonts_;
    Images* images_;
    Marks marks_;
    int names_ref_ = 0;   // In the registry of Lua: a table that has the place of every key in the list
    int colors_ref_ = 0;  // Another one that has all colors that were read
    int color_count_ = 0;

    std::vector<Problem> problems_;
    std::array<int, COUNT> given_{};  // The level of the last table that has this key, or -1
    std::string field_;               // The text of a field

    // What is read right now
    int level_ = 0;
    std::vector<std::string_view> around_;  // The keys whose tables it is in: "style", "hover"
    std::string_view key_;
    int names_ = 0;  // Places of both tables on the stack
    int colors_ = 0;
};
}  // namespace mle::ui
