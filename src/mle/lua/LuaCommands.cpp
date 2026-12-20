#include "LuaCommands.h"

#include <string>

#include "mle/core/Files.h"
#include "mle/core/Logger.h"
#include "mle/core/Words.h"
#include "mle/utils/String.h"

namespace mle {
LuaCommands::LuaCommands(Lua& lua) :
    lua_(lua),
    lua_cmd_("lua", "Runs Lua code and prints its value",
             [this](const ConArgs& args) {
                 lua_.clearErrors();  // Otherwise the same mistake gets no answer the second time.
                 if (const auto value_r = lua_.run(args.text()); value_r.has_value()) {
                     MLE_I("{}", *value_r);
                 }
             }),
    why_cmd_("why", "Says which files have made a value: why weapon.cinder_bow.damage", [this](const ConArgs& args) { printHistory(args); }) {
}

void LuaCommands::printHistory(const ConArgs& args) {
    const auto words = split(args.text(), ' ', false);  // Not args.str(), because a path may have quotes: weapon["my-bow"].damage
    const std::string path{words.empty() ? "" : words[0]};
    const std::string module{words.size() > 1 ? words[1] : Words::DATA_MODULE};
    // Lua would look for a file again and again that C++ has asked for.
    if (const auto file = fmt::format("{}{}", module, Words::LUA); !Files::i().has(file)) {
        MLE_E("{}", Files::i().whyMissing(file));
        return;
    }
    if (!lua_.require(module)) {
        return;
    }
    const auto changes = lua_.history(module, {path})[path];
    for (const auto& change : changes) {
        MLE_I("{}: {}", lua_.whereIs(path, change.file), change.text);
    }
    if (changes.empty()) {
        MLE_I("there is no \"{}\" in {}{}", path, module, Words::LUA);
    }
}
}  // namespace mle
