#pragma once

#include <concepts>
#include <map>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "Convert.h"
#include "mle/core/Assert.h"
#include "mle/utils/Enum.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

struct lua_State;

namespace mle::lua {
class TableWriter;

/// A value that C++ writes for Lua again and again. Lua only gets a new one when something is different, and then all parts of it that are not
/// different stay the very same tables. C++ never changes an old table, so who still has one sees what was true then. Scripts must not change one
/// either, because everybody has the same: they sort a table.copy() of it.
class Record final {
  public:
    MLE_NO_COPY_MOVE(Record)

    /// Has to be gone before the state.
    explicit Record(lua_State* L) :
        L_(L) {}
    ~Record();

    /// Takes a value, a function that writes a table, or a list and a function that writes one item, like TableWriter::put(). Returns whether
    /// something is different, then somebody has to push() it.
    template <typename... Args>
    bool set(Args&&... args);
    /// Leaves the value on the stack.
    void push();

  private:
    friend class TableWriter;

    struct Cell {
        enum class Type : u8 { NONE, BOOL, NUMBER, TEXT, NAME, TABLE };  // NAME: of an enum, in lower case
        const char* key = nullptr;                                       // Nothing for an item of a list
        Type type = Type::NONE;
        f64 number = 0.0;
        std::string text{};
        std::unique_ptr<Record> table{};
    };

    void pushTable();
    void push(const Cell& cell) const;

  private:
    lua_State* L_;
    std::vector<Cell> cells_;
    int ref_ = 0;  // Of the table in the registry of Lua, 0 without one
    bool is_list_ = false;
    bool changed_ = true;  // The table in Lua is an old one, or there is none.
};

/// Writes a table for Lua, and compares it with the last one on the way. So the game writes all of it in every update.
///
/// w.put("name", relic.name);                                   // Number, bool, text, enum (its name in lower case), vec2f and vec3f, or a
/// w.put("cost", [&](auto& c) { c.put("gold", 5); });           // list of them. An empty std::optional is false. A table in the table
/// w.put("affixes", affixes, [](auto& a, const Affix& affix) {  // One table for each item
///     a.put("id", affix.id);                                   // Comes first: an item that has moved in the list keeps its table.
///     a.put("text", affix.text);
/// });
class TableWriter final {
  public:
    MLE_NO_COPY_MOVE(TableWriter)

    ~TableWriter();

    template <typename T>
        requires(!std::invocable<const T&, TableWriter&>)
    void put(Literal key, const T& value) {
        write(key.text, value);
    }
    void put(Literal key, std::invocable<TableWriter&> auto&& write) { table(key.text, false, write); }
    template <typename List>
    void put(Literal key, const List& list, auto&& write) {
        rows(key.text, list, write);
    }

  private:
    friend class Record;
    using Cell = Record::Cell;

    /// list: when this is a row of one
    explicit TableWriter(Record& record, TableWriter* list = nullptr) :
        record_(&record),
        list_(list) {}

    template <typename T>
    void write(const char* key, const T& v) {
        if constexpr (std::is_same_v<T, bool>) {
            value(key, Cell::Type::BOOL, v ? 1.0 : 0.0, {});
        } else if constexpr (std::is_enum_v<T>) {
            value(key, Cell::Type::NAME, 0.0, enumName(v));
        } else if constexpr (std::is_arithmetic_v<T>) {
            if constexpr (std::is_integral_v<T>) {            // Two ids that become the same number would be one thing for Lua.
                constexpr i64 EXACT = 9'007'199'254'740'992;  // 2 ^ 53
                MLE_ASSERT(std::cmp_less_equal(+v, EXACT) && std::cmp_greater_equal(+v, -EXACT), "{} is too large for a number in Lua", v);
            }
            value(key, Cell::Type::NUMBER, as<f64>(v), {});
        } else if constexpr (std::convertible_to<const T&, std::string_view>) {
            value(key, Cell::Type::TEXT, 0.0, v);
        } else if constexpr (detail::IS_OPTIONAL<T>) {
            v ? write(key, *v) : write(key, false);
        } else if constexpr (detail::VEC_SIZE<T> != 0) {
            table(key, true, [&](TableWriter& w) {
                for (glm::length_t i = 0; i < v.length(); ++i) {
                    w.write(nullptr, v[i]);
                }
            });
        } else {
            static_assert(std::ranges::input_range<const T>, "Lua cannot get this type. Write a table with what a screen needs of it");
            table(key, true, [&](TableWriter& w) {
                for (const auto& item : v) {
                    w.write(nullptr, item);
                }
            });
        }
    }

    template <typename List>
    void rows(const char* key, const List& list, auto&& write) {
        table(key, true, [&](TableWriter& w) {
            for (const auto& item : list) {
                w.table(nullptr, false, [&](TableWriter& row) { write(row, item); });
            }
        });
    }

    void table(const char* key, bool is_list, auto&& write) {
        Record& inner = beginTable(key, is_list);
        const usize place = next_ - 1;
        {
            TableWriter w{inner, record_->is_list_ ? this : nullptr};
            write(w);
        }
        endTable(place);
    }
    Record& beginTable(const char* key, bool is_list);
    void endTable(usize place);

    void value(const char* key, Cell::Type type, f64 number, std::string_view text);
    static bool isSame(const Cell& cell, Cell::Type type, f64 number, std::string_view text);
    Cell& cell(const char* key, Cell::Type type);
    /// The rows of the list have another order. From here on each one takes the record that has its id, or a new one.
    void findRow(Cell::Type type, f64 number, std::string_view text);

  private:
    Record* record_;
    TableWriter* list_;
    usize next_ = 0;  // The cell that comes next
    bool sorted_again_ = false;
    std::map<std::string, std::unique_ptr<Record>, std::less<>> old_rows_;  // By their id, when the list is in another order
};

template <typename... Args>
bool Record::set(Args&&... args) {
    {
        TableWriter w{*this};
        if constexpr (sizeof...(Args) > 1) {
            w.rows(nullptr, std::forward<Args>(args)...);
        } else if constexpr ((std::invocable<Args&, TableWriter&> && ...)) {
            w.table(nullptr, false, std::forward<Args>(args)...);
        } else {
            w.write(nullptr, std::forward<Args>(args)...);
        }
    }
    return std::exchange(changed_, false);
}
}  // namespace mle::lua
