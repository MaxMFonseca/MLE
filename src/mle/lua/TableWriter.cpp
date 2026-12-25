#include "TableWriter.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sol/sol.hpp>

#include "Errors.h"

namespace mle::lua {
namespace {
void pushUnwritten(lua_State* L) {
    std::vector<std::string> names;
    lua_pushnil(L);
    while (lua_next(L, 1) != 0) {
        lua_pop(L, 1);
        if (lua_type(L, -1) == LUA_TSTRING) {
            names.emplace_back(lua_tostring(L, -1));
        }
    }
    std::ranges::sort(names);
    const auto name = describe(sol::object{L, 2});
    pushText(L, fmt::format("{}there is no {} here, C++ only wrote: {}", currentPlace(L).prefix(), name, fmt::join(names, ", ")));
}

/// __index of all tables that are no lists. nil would hide that a name is wrong.
int readUnwritten(lua_State* L) {
    if (lua_type(L, 2) != LUA_TSTRING) {
        return 0;
    }
    pushUnwritten(L);
    return lua_error(L);
}

/// One text for every id. 1 and "1" are different ones.
std::string nameOf(f64 number, std::string_view text) {
    return text.empty() ? fmt::format("{}", number) : fmt::format("\"{}", text);
}
}  // namespace

Record::~Record() {
    if (ref_ != 0) {
        luaL_unref(L_, LUA_REGISTRYINDEX, ref_);
    }
}

void Record::push() {
    lua_checkstack(L_, 2);
    push(cells_.front());
}

void Record::push(const Cell& cell) const {
    switch (cell.type) {
        case Cell::Type::NONE:
            lua_pushnil(L_);
            break;
        case Cell::Type::BOOL:
            lua_pushboolean(L_, cell.number != 0.0 ? 1 : 0);
            break;
        case Cell::Type::NUMBER:
            lua_pushnumber(L_, cell.number);
            break;
        case Cell::Type::TEXT:
        case Cell::Type::NAME:
            pushText(L_, cell.text);
            break;
        case Cell::Type::TABLE:
            cell.table->pushTable();
            break;
    }
}

void Record::pushTable() {
    lua_checkstack(L_, 4);
    if (!std::exchange(changed_, false)) {
        lua_rawgeti(L_, LUA_REGISTRYINDEX, ref_);
        return;
    }
    const auto count = as<int>(cells_.size());
    lua_createtable(L_, is_list_ ? count : 0, is_list_ ? 0 : count);
    int place = 0;
    for (const Cell& cell : cells_) {
        if (is_list_) {
            push(cell);
            lua_rawseti(L_, -2, ++place);
        } else {
            lua_pushstring(L_, cell.key);
            push(cell);
            lua_rawset(L_, -3);
        }
    }
    if (!is_list_) {
        if (luaL_newmetatable(L_, "mle.record") != 0) {
            lua_pushcfunction(L_, readUnwritten);
            lua_setfield(L_, -2, "__index");
        }
        lua_setmetatable(L_, -2);
    }
    lua_pushvalue(L_, -1);
    if (ref_ == 0) {
        ref_ = luaL_ref(L_, LUA_REGISTRYINDEX);
    } else {
        lua_rawseti(L_, LUA_REGISTRYINDEX, ref_);
    }
}

TableWriter::~TableWriter() {
    if (next_ < record_->cells_.size()) {
        record_->cells_.resize(next_);
        record_->changed_ = true;
    }
}

TableWriter::Cell& TableWriter::cell(const char* key, Cell::Type type) {
    auto& cells = record_->cells_;
    if (next_ == cells.size()) {
        cells.emplace_back();
    }
    Cell& cell = cells[next_++];
    // The same text can have another address in another file.
    const bool same_key = cell.key == key || (cell.key != nullptr && key != nullptr && std::strcmp(cell.key, key) == 0);
    if (!same_key || cell.type != type) {
        cell.key = key;
        cell.type = type;
        cell.number = 0.0;
        cell.text.clear();
        cell.table.reset();
        record_->changed_ = true;
    }
    return cell;
}

void TableWriter::value(const char* key, Cell::Type type, f64 number, std::string_view text) {
    if (list_ != nullptr && next_ == 0 && key != nullptr && std::strcmp(key, "id") == 0) {
        findRow(type, number, text);
    }
    if (Cell& c = cell(key, type); !isSame(c, type, number, text)) {
        c.number = number;
        c.text = type == Cell::Type::NAME ? toLower(text) : text;
        record_->changed_ = true;
    }
}

bool TableWriter::isSame(const Cell& cell, Cell::Type type, f64 number, std::string_view text) {
    // NaN counts as the same, so nothing runs for ever because of a broken number.
    const bool same_number = cell.number == number || (std::isnan(cell.number) && std::isnan(number));
    return cell.type == type && same_number && (type == Cell::Type::NAME ? mle::detail::sameIgnoringCase(cell.text, text) : cell.text == text);
}

void TableWriter::findRow(Cell::Type type, f64 number, std::string_view text) {
    if (!record_->cells_.empty() && isSame(record_->cells_.front(), type, number, text)) {
        return;
    }
    auto& rows = list_->record_->cells_;
    const usize place = list_->next_ - 1;
    if (!list_->sorted_again_) {
        list_->sorted_again_ = true;
        for (usize i = place; i < rows.size(); ++i) {
            if (rows[i].table && !rows[i].table->cells_.empty()) {
                const Cell& id = rows[i].table->cells_.front();
                list_->old_rows_.try_emplace(nameOf(id.number, id.text), std::move(rows[i].table));
            }
        }
        rows.resize(place + 1);
    }
    const auto name = nameOf(number, type == Cell::Type::NAME ? toLower(text) : std::string{text});
    if (const auto it = list_->old_rows_.find(name); it != list_->old_rows_.end()) {
        rows[place].table = std::move(it->second);
        list_->old_rows_.erase(it);
    } else {
        rows[place].table = std::make_unique<Record>(record_->L_);
    }
    record_ = rows[place].table.get();
    list_->record_->changed_ = true;
}

Record& TableWriter::beginTable(const char* key, bool is_list) {
    Cell& c = cell(key, Cell::Type::TABLE);
    if (!c.table) {
        c.table = std::make_unique<Record>(record_->L_);
        c.table->is_list_ = is_list;
    } else if (c.table->is_list_ != is_list) {
        c.table->is_list_ = is_list;
        c.table->changed_ = true;
    }
    return *c.table;
}

void TableWriter::endTable(usize place) {
    record_->changed_ |= record_->cells_[place].table->changed_;
}
}  // namespace mle::lua
