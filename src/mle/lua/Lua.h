#pragma once

#include <chrono>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "Errors.h"
#include "KeyIndex.h"
#include "Sol.h"
#include "ToString.h"
#include "mle/core/Assert.h"
#include "mle/core/Files.h"
#include "mle/core/Logger.h"
#include "mle/core/Threads.h"
#include "mle/utils/RNG.h"

namespace mle {
/// A Lua state with its own globals and modules. One thread at a time may use it.
///
/// A module is a Lua file, and require("ui/Hud") runs ui/Hud.lua. When there is a ui/Hud.patch.lua too, it runs right after it and changes
/// what the module has returned. Every layer of Files may have one, and they run from the lowest to the highest. A file with a mistake does
/// not count: then the next lower ui/Hud.lua runs, or the module goes without this patch. One that replaces another file and does not have
/// everything that this one has is a mistake too.
///
/// A mistake in a script never ends the program. It is logged with file, line and stack, errors() has it for the screen, and the
/// caller gets a Result. Scripts cannot open files or start programs. Reading a global nobody has set is an error, and files cannot write any,
/// so no mod can take away something from the others by accident. Only C++ makes global ones.
class Lua final {
  public:
    MLE_NO_COPY_MOVE(Lua)

    Lua() = default;
    ~Lua() = default;

    /// Also runs the files mle/utils.lua and mle/colors.lua of the engine.
    void init();
    /// Instead of init(), for files that are not in Files, like the settings of a tool: there is only runFile(), and scripts have nothing but
    /// Lua itself. Mistakes are not logged, because the tool shows errors(). Every thread may have such a state.
    void initAlone();

    /// What the file <name>.lua returns, or what it has written into Data. It only runs the first time.
    /// Lua has this function too, and try_require(name), which returns nil when there is no such file. require_all("weapons", "enemies") runs
    /// all files in some folders and returns everything that they have written into Data, in one table. Each thing in it is a copy.
    Expected<sol::object> require(const std::string& name);

    /// Runs some code and returns its value: "1 + 2" and "return 1 + 2" are both 3.
    Expected<sol::object> run(const std::string& code);
    /// Runs the text of a file that is not in Files, after initAlone(). When a TableReader finds a mistake in its value, it knows the line.
    Expected<sol::object> runFile(const std::string& file, std::string_view code);

    /// Runs the modules of these files again, and all modules that this concerns, so everything is as after a new start. Returns the files
    /// that have worked.
    /// A module that returns a table keeps this table and only gets new content. When none of its files works, it stays as it was.
    std::vector<std::string> reload(const std::vector<std::string>& files);

    /// Frees memory nobody uses any more, for about this long. Called once per update. What does not fit into this time, LuaJIT does while
    /// scripts make new garbage, so the memory stays small, however much they make.
    void collectGarbage(std::chrono::microseconds budget);
    /// Bytes in use.
    [[nodiscard]] usize heapSize() const;

    /// Logs a mistake in a script, the same one only once until the next reload.
    void reportError(const std::string& message);
    /// The first ones since the last reload, all different.
    [[nodiscard]] const std::vector<std::string>& errors() const { return errors_; }
    void clearErrors() {
        errors_.clear();
        logged_.clear();
    }

    /// From now on math.random() and Color.random() give the numbers that belong to this one. Otherwise it gives others in each start.
    /// The order of pairs() is another one in each start too. So rules that a replay has to repeat need ipairs() or table.sorted_pairs().
    void setSeed(u64 seed);
    /// For functions of C++ that give random things to scripts
    [[nodiscard]] RNG& rng() { return rng_; }

    /// From now on the calling thread uses this state. At first that is the one that called init().
    void adopt();
    /// Whether scripts and C++ may call each other once more, with this many free slots on the stack of Lua. Otherwise it is an endless recursion.
    /// Every call from a script to C++ checks it.
    [[nodiscard]] static bool hasStack(lua_State* L, int slots);

    [[nodiscard]] sol::table createTable() { return sol_.create_table(); }
    template <typename T>
    [[nodiscard]] sol::table createList(const std::vector<T>& values) {
        auto list = createTable();
        for (usize i = 0; i < values.size(); ++i) {
            list.raw_set(i + 1, values[i]);
        }
        return list;
    }

    /// Gives something to all scripts, most of the time a function. Its arguments can be numbers, bool, std::string, classes that Lua knows,
    /// lua::Fn, sol::table and sol::object, and std::optional, std::vector and maps of these. A call with a wrong one is a message.
    /// Lists, vectors and colors that go to a script are copies.
    ///
    /// sol::table, sol::object and sol::function are only valid during the call. To keep one, use lua::Fn, or lua::to<sol::table>(v).
    template <typename T>
    void setGlobal(const std::string& name, T&& value) {
        globals_[name] = std::forward<T>(value);  // With raw_set(), a C++ function would become an object.
    }
    /// nil when there is none.
    [[nodiscard]] sol::object getGlobal(const std::string& name) const { return globals_.raw_get<sol::object>(name); }

    /// Shows a C++ class to Lua. With sol::no_constructor, Lua only gets objects from C++. When nothing is said, scripts have T.new().
    ///
    /// auto ut = lua.newUsertype<Stopwatch>("Stopwatch", sol::call_constructor, sol::constructors<Stopwatch()>());
    /// ut["reset"] = &Stopwatch::reset;
    template <typename T, typename... Args>
    sol::usertype<T> newUsertype(const std::string& name, Args&&... args) {
        MLE_CHECK(!getGlobal(name).valid(), "Lua already has something called {}", name);
        auto ut = sol_.new_usertype<T>(name, std::forward<Args>(args)...);
        ut[sol::meta_function::to_string] = [name](const T& /*v*/) { return "a " + name; };
        ut[sol::meta_function::index] = &lua::readUnknownMember;
        ut[sol::meta_function::new_index] = &lua::writeUnknownMember;
        ut[sol::meta_function::static_index] = &lua::readUnknownMember;
        ut[sol::meta_function::static_new_index] = &lua::writeUnknownMember;
        // Scripts get no metatable, because the functions in there trust their arguments.
        ut["__metatable"] = sol::make_object(sol_, false);
        globals_.raw_get<sol::table>(name)[sol::metatable_key].template get<sol::table>().raw_set("__metatable", false);
        type_names_.emplace(sol::detail::demangle<T>(), name);
        return ut;
    }
    /// For messages about C++ functions.
    [[nodiscard]] const lua::TypeNames& typeNames() const { return type_names_; }

    /// The one a value or a running function belongs to.
    static Lua& of(lua_State* L);
    /// For code that works with the stack
    [[nodiscard]] lua_State* state() const { return sol_.lua_state(); }

    /// Whether the file of a module is running right now. It may run several times, so it must not do anything but make its value.
    [[nodiscard]] bool isLoading() const { return !running_.empty(); }

    /// The module that returned this value, or an empty text.
    [[nodiscard]] std::string moduleOf(const sol::object& value) const;
    /// File and line of a key in what a file returns or writes into Data, like "weapons/bow.lua:12" for "weapon.bow.damage". When the line is not
    /// clear, it is the one of the table around it, or only the file.
    [[nodiscard]] std::string whereIs(std::string_view path, const std::string& file);
    /// To show keys of a module in the order in which its files have them, which Lua itself forgets: a key that comes later has a larger number,
    /// and what a patch adds comes after everything of the file. Nothing when no file says where it is.
    [[nodiscard]] std::optional<usize> placeOf(std::string_view path, const std::string& module);
    /// The same for a key in a table that one of these functions has made, most likely the first one. It looks into the functions, then into
    /// their files, then into those that these require. "ui/bar.lua:12 (or line 14)" when two tables fit, and where the first function begins
    /// when none does.
    [[nodiscard]] std::string whereIs(const sol::table& table, const std::string& key, const std::vector<sol::object>& functions);

    /// The file that runs right now
    struct Loading {
        std::string module;  ///< "ui/bar"
        std::string file;    ///< "mods/bob_frost/ui/bar.patch.lua"
        bool is_patch = false;
    };
    /// Nothing while no file runs.
    [[nodiscard]] std::optional<Loading> loading() const;

    /// What a value of a module was after one of its files has run.
    struct Change {
        std::string file;  ///< "mods/bob_frost/weapons/bow.patch.lua"
        std::string text;  ///< "12", or "nil" when it was removed
    };
    /// Every file that has changed a value, for each of these paths, like "weapon.bow.damage". The last one has made what it is now. All
    /// files run again for that, without an effect on the game. It takes some milliseconds, so it is for messages.
    [[nodiscard]] std::map<std::string, std::vector<Change>> history(const std::string& module, const std::set<std::string>& paths);
    /// These files have written wrong values. Those of the highest mod are left out until the next reload, and their modules run again. The other
    /// files stay, because maybe they have only calculated with a wrong value. Returns those that really are left out: one stays when no file
    /// below it works, and then it is the turn of the next mod.
    std::set<std::string> dropFiles(const std::set<std::string>& files);
    /// They count again, because it was the mistake of another one.
    void useAgain(const std::set<std::string>& files);
    /// Something is wrong with the values of this module. So it runs again with every reload, and whoever reads it then says what is still wrong.
    void markFailed(const std::string& module);
    /// Logs a mistake in the file that is running, for a function that goes on with something else. The message is there until this file is
    /// repaired.
    void reportMistake(const std::string& message);

    /// The line of the script that has called the C++ function that runs now, if there is one.
    [[nodiscard]] lua::Place currentPlace() const { return lua::currentPlace(sol_.lua_state()); }

  private:
    static constexpr usize NONE = std::numeric_limits<usize>::max();

    /// The way back for what a file may have changed in another module
    struct Undo {
        std::string module;
        usize number = 0;  // Modules with a higher last_run have run after that.
        sol::main_protected_function function;
    };
    struct Value {
        sol::main_object object;
        bool is_data = false;    // It was written into Data, not returned.
        std::vector<Undo> undo;  // Of its patches
    };
    struct Module {
        std::vector<Files::File> files;      // All <name>.lua, the lowest first, then all <name>.patch.lua. Without those that do not work.
        Value value;                         // Nothing until it has worked once
        std::map<std::string, usize> needs;  // The modules that its files have asked for, and in which order
        std::set<std::string> uses;          // Those that the files that work have got
        std::vector<std::string> folders;    // Of its require_all()
        Result result = Result::OK;          // NOT_FOUND without a file, LUA_ERROR when none of its files has ever worked
        std::vector<std::string> errors;     // Of its files. Without a value, whoever requires it fails with the last one, so it is only reported once.
        usize number = NONE;                 // Their order at a start. Only for those that were required while no file was loading.
        usize last_run = 0;                  // Higher for a later one
        bool stale = true;                   // Runs with the next require
        bool failed = false;                 // Something is wrong with it, or it goes on without one that is. So it runs again with every reload.
        bool in_circle = false;              // It has failed because it needs one that was still running, so it runs again with the next require.
        bool wanted = false;                 // By C++, which expects it to be there
        bool used_later = false;             // Required by a script while no file was loading, so nobody asks for it again in a reload
    };
    /// A file that runs right now
    struct Running {
        std::string module;
        std::string file;
        sol::main_object object;  // What a patch changes. In any other file, what it has written into Data.
        std::vector<Undo> undo;
        bool is_patch = false;
    };

    Expected<sol::object> load(const std::string& name);
    /// Leaves the value of a module on the stack, or a message when the result is an error.
    Result pushModule(lua_State* L, const std::string& name, bool is_for_script);
    Result runModule(lua_State* L, const std::string& name, Module& module);
    /// The file that is running has got this value. A patch may change it.
    void noteUse(const std::string& name, const sol::main_object& value);
    /// Other modules get back what they had before the patches of this value ran.
    void undoChanges(Value& value);
    /// All that use this module and have run after this number run again with the next require.
    void markLaterUsers(const std::string& name, usize number);
    /// Changes the value. Leaves a message on the stack when it returns false.
    bool runFile(lua_State* L, const std::string& module, const Files::File& file, Value& value);
    /// Takes what the running file has returned from the stack, or what it has written into Data. Returns what is wrong with it, or nothing.
    std::string takeValue(lua_State* L, Value& value);
    /// The same for a file that replaces the lowest one of its module. Others use what that one has, so it needs all of it.
    bool runReplacement(lua_State* L, const std::string& module, const Files::File& lowest, const Files::File& file, Value& value);
    /// Reads the names of `count` folders from the stack, and leaves everything on it that their files have written into Data.
    Result pushAll(lua_State* L, int count);
    /// Leaves the message on the stack, with the place in the script that is running.
    static Result fail(lua_State* L, Result res, const std::string& message);
    void markStale(const std::string& name);
    /// Whether the first one has required the other one, maybe through others
    [[nodiscard]] bool needs(const std::string& name, const std::string& other) const;
    /// Whether one that is up to date uses it
    [[nodiscard]] bool isUsed(const std::string& name) const;
    void runStale();
    void runFailed();
    /// The place of each module that a new start would run
    [[nodiscard]] std::map<std::string, usize> startOrder() const;
    /// Whether all modules that use this one have run in this order
    [[nodiscard]] bool hasStartOrder(const std::string& name, const std::map<std::string, usize>& order) const;
    /// Calls one of the functions that are written in Lua and returns its first value.
    template <typename... Args>
    sol::main_object callInternal(const sol::main_protected_function& function, const Args&... args);

    static int requireFromLua(lua_State* L);
    static int tryRequireFromLua(lua_State* L);
    static int requireAllFromLua(lua_State* L);
    /// Leaves the table that a file writes into on the stack, or a message when it returns false.
    bool pushData(lua_State* L);
    friend int lua::readUnknownGlobal(lua_State* L);
    /// Nothing when no module has this file.
    const lua::KeyIndex* keyIndexOf(const std::string& file);
    friend lua::Place lua::currentPlace(lua_State* L);

    void checkThread() const { MLE_ASSERT(owner_ == std::this_thread::get_id(), "Lua is used by the thread {}", threads::currentName()); }

  private:
    sol::state sol_;  // The first member, because the others hold values of it.
    sol::table globals_;
    sol::table file_globals_;  // What files see: they can read all of globals_ and write nothing.
    lua::TypeNames type_names_ = lua::builtinTypeNames();
    std::thread::id owner_;
    RNG rng_;

    std::map<std::string, Module> modules_;
    std::map<std::string, std::string> unused_;  // Modules in folders of require_all() that nobody needs, and the message about each of them
    std::vector<Running> running_;               // The last one waits for nobody.
    usize circle_ = NONE;                        // The place in running_ of a module that others have required again, until one of them goes on without it
    bool replaying_ = false;                     // For history()
    bool reloading_ = false;                     // In runStale()
    usize last_number_ = 0;                      // For Module::number and Module::last_run
    std::set<std::string> touched_;              // Modules that a patch of another one has required, and maybe changed
    std::set<std::string> dropped_;              // Files with wrong values
    std::vector<std::string> loaded_;            // Files of the current reload()

    // Written in Lua
    sol::main_table module_of_;  // The name of the module for every table that one has returned
    sol::main_protected_function value_for_;
    sol::main_protected_function use_first_tables_;
    sol::main_protected_function remember_;
    sol::main_protected_function new_data_;
    sol::main_protected_function copy_;
    sol::main_protected_function take_data_;

    std::vector<std::string> errors_;
    std::set<std::string> logged_;                      // All that were in errors_ since the last reload
    detail::LogLimiter more_errors_;                    // For those that have no place in there
    std::map<std::string, lua::KeyIndex> key_indexes_;  // By file. Made for its first message, so they cost nothing without mistakes.

    bool alone_ = false;

    bool collecting_ = false;
    usize next_collection_ = 0;  // Heap size
};
}  // namespace mle
