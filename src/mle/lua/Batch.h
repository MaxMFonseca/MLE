#pragma once

#include <algorithm>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "Convert.h"
#include "Fn.h"
#include "Lua.h"
#include "mle/core/Assert.h"
#include "mle/lua/Sol.h"
#include "mle/utils/Utils.h"

namespace mle::lua {
namespace detail {
struct BatchMember {
    std::string name;
    const char* type;  // In C
    usize size;
    usize offset;
};

/// Rows that belong to Lua, so nothing is copied. Batch gives them their C++ type.
class BatchMemory final {
  public:
    MLE_NO_COPY_MOVE(BatchMemory)

    /// Ends the program when these are not all members in their order. It does not notice one that is missing where C++ leaves a gap anyway.
    BatchMemory(Lua& lua, const std::string& type, std::span<const BatchMember> members, usize row_size);
    ~BatchMemory();

    /// Has at least this many rows.
    void* reserve(usize count);

    /// Calls fn(row, args...) for the rows from `first` to `end`. When one fails, it stops and returns its index, otherwise `end`.
    template <typename... Args>
    usize run(const Fn& fn, usize first, usize end, const Args&... args) {
        place_.raw_set("row", first);  // It can also fail before the loop begins.
        const Fn called = fn;          // NOLINT(performance-unnecessary-copy-initialization) It may end the life of the other one.
        const auto result = run_(called.value(), place_, rows_, first, end - 1, args...);
        if (result.valid()) {
            return end;
        }
        reportError(called, result.template get<sol::error>().what());
        return place_.raw_get<usize>("row");
    }

  private:
    static void reportError(const Fn& fn, std::string_view message);
    void giveBack();

  private:
    sol::main_table shared_;  // See Batch.cpp
    sol::main_table type_;
    sol::main_protected_function run_;
    sol::main_table place_;  // `row` is the one that Lua works on.
    sol::main_object rows_;
    void* memory_ = nullptr;  // Of rows_
    usize capacity_ = 0;
};
}  // namespace detail

/// Calls a Lua function for many rows of plain values. For 1,000 enemies that is ten times as fast as a Fn::call() for each, and for 14 a third faster.
///
///   struct Mind { f32 x = 0.0F; f32 y = 0.0F; f32 vx = 0.0F; f32 vy = 0.0F; bool attacks = false; };
///   lua::Batch<Mind> minds{lua, {{"x", &Mind::x}, {"y", &Mind::y}, {"vx", &Mind::vx}, {"vy", &Mind::vy}, {"attacks", &Mind::attacks}}};
///
///   const std::span<Mind> rows = minds.rows(enemies.size());
///   for (...) { rows[i].x = ... }
///   minds.run(think, player.x, player.y);
///   for (...) { velocity = {rows[i].vx, rows[i].vy}; }
///
///   function M.think(e, player_x, player_y)
///       e.vx, e.vy = player_x - e.x, player_y - e.y
///   end
///
/// Only plain Lua is that fast. With an object like a Vec2f as argument, or a C++ function that is called for each row, it takes many times as long.
/// A row has only bools and numbers, whole ones with up to 32 bits. The list has all of its members in their order.
/// Belongs to the thread of the Lua state, and has to be gone before it.
template <typename Row>
class Batch final {
    static_assert(std::is_standard_layout_v<Row> && std::is_trivially_copyable_v<Row>, "A row has only numbers and bools");

  public:
    struct Member : detail::BatchMember {
        template <typename T>
        Member(const char* name, T Row::* member) :
            BatchMember{.name = name, .type = typeInC<T>(), .size = sizeof(T), .offset = offsetOf(member)} {}
    };

    Batch(Lua& lua, std::initializer_list<Member> members) :
        memory_(lua, std::string{detail::typeName<Row>()}, std::vector<detail::BatchMember>(members.begin(), members.end()), sizeof(Row)) {}

    /// New rows for the next run(). The last ones are gone then.
    std::span<Row> rows(usize count) {
        MLE_CHECK(!is_running_, "A Lua function has changed the lua::Batch that calls it");
        rows_ = {as<Row*>(memory_.reserve(count)), count};
        std::ranges::fill(rows_, Row{});
        return rows_;
    }

    /// Calls fn(row, args...) for each row. When it fails that is in the log, like for Fn, and this row stays as it was before.
    /// A script must not keep a row, because the next run() uses it for somebody else.
    template <typename... Args>
    void run(const Fn& fn, const Args&... args) {
        static_assert(sizeof...(Args) <= 8, "The loop in Batch.cpp has 8");
        MLE_CHECK(!is_running_, "A Lua function has run the lua::Batch that calls it");
        if (!fn) {
            return;
        }
        is_running_ = true;
        before_.assign(rows_.begin(), rows_.end());
        for (usize i = 0; i < rows_.size(); ++i) {
            i = memory_.run(fn, i, rows_.size(), args...);
            if (i < rows_.size()) {
                rows_[i] = before_[i];
            }
        }
        is_running_ = false;
    }

  private:
    template <typename T>
    static consteval const char* typeInC() {
        static_assert(std::is_arithmetic_v<T> && (sizeof(T) <= 4 || std::is_same_v<T, f64>), "Lua has no such number");
        if constexpr (std::is_same_v<T, bool>) {
            return "bool";
        } else if constexpr (std::is_floating_point_v<T>) {
            return sizeof(T) == 4 ? "float" : "double";
        } else if constexpr (std::is_signed_v<T>) {
            return sizeof(T) == 1 ? "int8_t" : sizeof(T) == 2 ? "int16_t" : "int32_t";
        } else {
            return sizeof(T) == 1 ? "uint8_t" : sizeof(T) == 2 ? "uint16_t" : "uint32_t";
        }
    }
    template <typename T>
    static usize offsetOf(T Row::* member) {
        const Row row{};
        return as<usize>(rAs<const u8*>(&(row.*member)) - rAs<const u8*>(&row));
    }

  private:
    detail::BatchMemory memory_;
    std::span<Row> rows_;
    std::vector<Row> before_;
    bool is_running_ = false;
};
}  // namespace mle::lua
