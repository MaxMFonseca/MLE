#include "NetContent.h"

#include <algorithm>
#include <map>

#include "mle/cook/Sources.h"
#include "mle/core/Files.h"
#include "mle/core/Mods.h"
#include "mle/core/Words.h"
#include "mle/utils/Hash.h"

namespace mle {
namespace {
u64 hashOf(std::string_view text, u64 seed) {
    return hash64({rAs<const u8*>(text.data()), text.size()}, seed);
}
}  // namespace

NetContent NetContent::ofThisGame(std::span<const std::string> folders) {
    const auto& files = Files::i();
    std::vector<std::string> names;
    if (folders.empty()) {
        names = files.list({}, ".lua");
    }
    for (const auto& folder : folders) {
        std::ranges::copy(files.list(folder, ".lua"), std::back_inserter(names));
    }
    // How to cook a model. A release comes without them, because it has the results.
    std::erase_if(names, [](const std::string& name) { return name == Words::COOK_RULES || !cook::ownerOfSettings(name).empty(); });
    std::ranges::sort(names);
    std::map<usize, u64> hashes;  // For each layer
    for (const auto& name : names) {
        for (const auto& file : files.find(name)) {
            if (auto bytes_r = files.read(file); bytes_r.has_value()) {
                std::erase(*bytes_r, '\r');  // Git may write other line ends on Windows.
                u64& hash = hashes[file.layer];
                hash = hash64(*bytes_r, hashOf(name, hash));
            }
        }
    }
    // The version of the game always counts, because the rules are in the program too.
    NetContent ret{.parts = {{.name = "game", .version = Mods::i().gameVersion()}}};
    for (const auto& [layer, hash] : hashes) {
        const auto& name = files.layers()[layer].name;
        const auto mod = std::ranges::find(Mods::i().all(), name, [](const Mod& one) { return "mods/" + one.id; });
        const auto version = mod != Mods::i().all().end() ? mod->version : std::string{};
        const auto known = std::ranges::find(ret.parts, name, &Part::name);  // A layer may have several folders.
        if (known == ret.parts.end()) {
            ret.parts.push_back({.name = name, .version = version, .hash = hash});
        } else {
            known->hash = hash64({rAs<const u8*>(&hash), sizeof(hash)}, known->hash);
        }
    }
    return ret;
}

std::vector<std::string> NetContent::differences(const NetContent& server) const {
    std::vector<std::string> ret;
    const auto find = [](const NetContent& in, const Part& part) -> const Part* {
        const auto found = std::ranges::find(in.parts, part.name, &Part::name);
        return found == in.parts.end() ? nullptr : &*found;
    };
    const auto full = [](const Part& part) { return part.version.empty() ? part.name : fmt::format("{} {}", part.name, part.version); };
    for (const Part& theirs : server.parts) {
        const Part* mine = find(*this, theirs);
        if (mine == nullptr) {
            ret.push_back(fmt::format("{} is missing", full(theirs)));
        } else if (mine->version != theirs.version) {
            ret.push_back(fmt::format("{} has to be {}", full(*mine), theirs.version.empty() ? "one without a version" : theirs.version));
        } else if (mine->hash != theirs.hash) {
            ret.push_back(fmt::format("{} has other files", full(theirs)));
        }
    }
    for (const Part& mine : parts) {
        if (find(server, mine) == nullptr) {
            ret.push_back(fmt::format("{} has to be off", full(mine)));
        }
    }
    if (ret.empty() && parts != server.parts) {
        ret.emplace_back("The mods are in another order");
    }
    return ret;
}
}  // namespace mle
