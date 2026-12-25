#pragma once

#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "mle/utils/Types.h"

namespace mle::lua {
/// Knows in which lines of a file the keys of its tables are written. Lua itself forgets that when it runs a file.
///
/// It reads the code from top to bottom, the way it runs: tables, lines like bow.model.scale = 2, local variables, and tables that are given to a
/// function. So it never has the line of another key with the same name.
class KeyIndex final {
  public:
    /// `module` is the name with which require() loads this file. Text that is not valid Lua is fine, it only finds less in there.
    KeyIndex(std::string_view source, std::string_view module);

    /// The line of a key like "weapon.bow.attacks[2].damage" in what the file returns or writes into Data. When several lines may have made this
    /// value, or none, it is the one of the innermost table around it for which that is clear.
    [[nodiscard]] std::optional<usize> find(std::string_view path) const;
    /// The place of a key among everything that is put into tables in this file, from 0 to size(). Nothing when it is not in here.
    [[nodiscard]] std::optional<usize> placeOf(std::string_view path) const;
    [[nodiscard]] usize size() const { return entries_.size(); }

    /// A key that is in the same { } twice, or a thing like Data.weapon.bow = { ... }. Lua takes the last one without a word.
    struct DoubleKey {
        std::string name;
        usize line = 0;
        usize first_line = 0;
    };
    [[nodiscard]] static std::vector<DoubleKey> findDoubleKeys(std::string_view source);

    struct InTable {
        usize line = 0;
        usize other_line = 0;  ///< Of the same key in another table that fits as well, or 0.
        isize fits = 0;        ///< How many more names speak for this table than against it
    };
    /// The line of a key in the { } that has the most names in common with these, somewhere between two lines. Places in a list have names like
    /// "[1]". For tables that nobody can reach by a path, because a function has made them.
    [[nodiscard]] std::optional<InTable> findInTables(const std::string& key, const std::set<std::string>& names, usize first_line = 0,
                                                      usize last_line = std::numeric_limits<usize>::max()) const;

  private:
    class Parser;
    using Path = std::vector<std::string>;

    /// Something that is put into a table. They have the order in which they run.
    struct Entry {
        Path path;    // Begins with the variable that has the table, or with "" in what the file returns or writes into Data.
        Path source;  // Of a table with a name of its own, like the bow behind { bow = bow }
        usize line = 0;
        bool is_certain = false;  // It always runs, and it is the only thing that is put there.
    };

    /// The places in entries_ that may have made this value. `steps` is how many other tables may still be looked at.
    [[nodiscard]] std::set<usize> entriesOf(std::span<const std::string> path, usize& steps) const;

    std::vector<Entry> entries_;
    std::vector<std::map<std::string, usize>> tables_;  // The lines of the keys in each { }
};

/// A text in Lua code: "weapons/bow.glb"
struct TextInCode {
    std::string text;  ///< As it is written, so \n are two letters.
    usize line = 0;
    bool is_begin = false;  ///< Something is added behind it with ..
    bool is_end = false;    ///< It is added to something.
};
[[nodiscard]] std::vector<TextInCode> findTexts(std::string_view source);

/// "wolf.attacks[2]" becomes "wolf", "attacks" and "[2]", and "events["ui.select"]" becomes "events" and "ui.select".
[[nodiscard]] std::vector<std::string> splitPath(std::string_view path);
/// The other way round, for one more name.
[[nodiscard]] std::string joinPath(std::string_view path, std::string_view name);
}  // namespace mle::lua
