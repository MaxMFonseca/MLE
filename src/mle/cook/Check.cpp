#include "Check.h"

#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <expected>
#include <iterator>
#include <map>
#include <set>
#include <span>
#include <string_view>
#include <utility>

#include "Cook.h"
#include "Names.h"
#include "Sources.h"
#include "mle/core/FileName.h"
#include "mle/core/Files.h"
#include "mle/core/Jobs.h"
#include "mle/core/Words.h"
#include "mle/lua/KeyIndex.h"
#include "mle/utils/String.h"

namespace mle::cook {
namespace {
/// A name in a Lua file
struct Use {
    std::string place;  // "ui/Hud.lua:12"
    std::string file;
    std::string part;  // Or nothing, also when a script adds something to it.
};

/// Everything in all Lua files that has to do with names of files
struct Found {
    std::vector<Use> uses;
    std::set<std::string> folders;  // "enemies/goblins/". A script adds something to them.
};

/// "ui/%d.png" and "https://..." are something else.
bool looksLikePath(std::string_view text) {
    return !text.starts_with('/') && std::ranges::all_of(text, [](char c) { return isNameChar(c) || c == '-' || c == '.' || c == '/'; });
}

bool looksLikeFile(std::string_view text) {
    constexpr std::array<std::string_view, 7> OTHERS{".wav", ".ogg", ".ttf", ".otf", ".vert", ".frag", ".comp"};
    const auto lower = toLower(text);
    const bool has_ending = canCook(lower) || std::ranges::any_of(OTHERS, [&](std::string_view ending) { return lower.ends_with(ending); });
    return has_ending && !text.starts_with('.') && looksLikePath(text);  // ".png" is made to be added to something.
}

Found findNames() {
    Found ret;
    for (const auto& name : Files::i().list({}, Words::LUA)) {
        for (const auto& file : Files::i().find(name)) {
            const auto code = Files::i().read(file).value_or(Bytes{});
            for (auto& [text, line, is_begin, is_end] : lua::findTexts({rAs<const char*>(code.data()), code.size()})) {
                const FileName use{std::move(text)};
                // "enemies/Pack1.glb#" .. clip has at least the whole name of the file.
                const bool has_whole_name = !is_end && (!is_begin || use.text.contains('#'));
                if (has_whole_name && looksLikeFile(use.file())) {
                    ret.uses.push_back({.place = fmt::format("{}:{}", file.label, line),
                                        .file = std::string{use.file()},
                                        .part = std::string{is_begin || !canCook(use.file()) ? "" : use.part()}});
                } else if (use.text.ends_with('/') && looksLikePath(use.text)) {
                    ret.folders.insert(use.text);
                }
            }
        }
    }
    return ret;
}

/// The names of everything that is in a file
using Parts = std::expected<std::vector<std::string>, std::string>;

Parts namesIn(std::span<const u8> cooked) {
    return File::open(cooked).transform([](const File& file) {
        std::vector<std::string> ret;
        for (const auto& part : file.parts()) {
            if (!part.name.empty() && !std::ranges::contains(ret, part.name)) {  // A mesh and its skeleton may have the same one.
                ret.push_back(part.name);
            }
        }
        return ret;
    });
}

/// The content of a file, if the one who has made the highest one has also left the file itself there, and not only what a tool has made of it
Expected<Bytes> readSource(const std::string& name) {
    const auto forms = Files::i().find(name);
    const auto layer_of = [](const Files::File& file) { return std::string_view{Files::i().layers()[file.layer].name}; };
    const auto it = std::ranges::find_if(forms, [&](const auto& file) { return !file.isMadeByTool() && layer_of(file) == layer_of(forms[0]); });
    return it != forms.end() ? Files::i().read(*it) : std::unexpected(Result::NOT_FOUND);
}

Parts partsOf(const std::string& name) {
    const auto source_r = readSource(name);
    if (Files::i().find(name)[0].isMadeByTool()) {
        auto open_r = Files::i().open(name);
        const auto front = open_r ? File::readFront(*open_r).value_or(Bytes{}) : Bytes{};
        const auto file_r = File::open(front);
        // A cooked file may be older than its source. In a release there is no source.
        if (!source_r || (file_r && file_r->sources()[0].hash == hashOfSource(*source_r))) {
            return namesIn(front).transform_error([&](const std::string& error) { return fmt::format("{}: {}", name, error); });
        }
    }
    // Only the names matter, so everything else is as small as it can be. The settings do not change them, and when a mod has replaced the model,
    // they may be those for the one of the game.
    const auto read = [](const std::string& file) { return ownerOfSettings(file).empty() ? readSource(file) : std::unexpected(Result::NOT_FOUND); };
    const auto rules = Rules::parse("", R"(return { { match = "**", max_texture = 1, mips = false, lods = 1 } })").value_or(Rules{});
    return cook(name, read, rules, Quality::FAST).and_then(&namesIn);
}
}  // namespace

std::vector<std::string> findWrongNames() {
    const auto [uses, folders] = findNames();
    std::map<std::string, Parts> parts;  // Of every file of which somebody wants one
    for (const auto& use : uses) {
        if (!use.part.empty() && Files::i().has(use.file)) {
            parts.try_emplace(use.file);
        }
    }
    std::vector<std::pair<const std::string, Parts>*> todo;
    std::ranges::transform(parts, std::back_inserter(todo), [](auto& entry) { return &entry; });
    Jobs::i().parallelFor("Find parts", todo.size(), 1, [&](usize i, usize /*end*/) { todo[i]->second = partsOf(todo[i]->first); });

    // Somebody who checks only the folder of a game does not have the files of the engine.
    const auto engine_folder = fmt::format("{}/", Words::ENGINE);
    const bool has_engine = std::ranges::contains(Files::i().layers(), Words::ENGINE, &Files::Layer::name);
    // model("orc.glb") may be a function that looks in "enemies/orcs/".
    const auto is_in_folder = [&](const std::string& file) {
        return std::ranges::any_of(folders, [&](const std::string& folder) { return Files::i().has(folder + file); });
    };
    std::vector<std::string> ret;
    for (const auto& [place, file, part] : uses) {
        if (!Files::i().has(file)) {
            if ((has_engine || !file.starts_with(engine_folder)) && !is_in_folder(file)) {
                ret.push_back(fmt::format("{}: {}", place, Files::i().whyMissing(file)));
            }
        } else if (!part.empty()) {
            const auto& parts_r = parts.at(file);
            if (!parts_r) {
                ret.push_back(fmt::format("{}: {}", place, parts_r.error()));
            } else if (!std::ranges::contains(*parts_r, part)) {
                ret.push_back(fmt::format("{}: {}: {}", place, file, thereIsNo("part", part, *parts_r)));
            }
        }
    }
    return ret;
}
}  // namespace mle::cook
