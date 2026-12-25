#include "Pack.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <array>
#include <expected>
#include <filesystem>
#include <iterator>
#include <map>
#include <ranges>
#include <set>
#include <string_view>

#include "Builder.h"
#include "Cook.h"
#include "Sources.h"
#include "mle/core/Logger.h"
#include "mle/core/Words.h"
#include "mle/utils/Enum.h"
#include "mle/utils/String.h"

namespace mle::cook {
namespace {
/// "a.png, b.png and 7 more"
std::string firstOf(const std::vector<std::string>& names) {
    constexpr usize MAX_LISTED = 5;
    const auto more = names.size() > MAX_LISTED ? fmt::format(" and {} more", names.size() - MAX_LISTED) : "";
    return fmt::format("{}{}", fmt::join(names | std::views::take(MAX_LISTED), ", "), more);
}

struct ForPlayers {
    std::vector<std::string> names;
    std::map<std::string, Part> shared;  // Those of the files that are only a part of others
};

/// All files that players need, or what is not ready for them
std::expected<ForPlayers, std::vector<std::string>> filesForPlayers(const Sources& files, const Rules& rules, Quality quality) {
    constexpr std::array<std::string_view, 6> SHADERS{".vert", ".frag", ".comp", ".geom", ".tesc", ".tese"};
    ForPlayers ret;
    std::vector<std::string> not_cooked;
    std::vector<std::string> not_compiled;
    std::set<std::string> left_out{std::string{Words::COOK_RULES}};
    for (const auto& name : files.names()) {
        const bool is_shader = std::ranges::any_of(SHADERS, [&](std::string_view ending) { return name.ends_with(ending); });
        if (is_shader || !ownerOfSettings(name).empty() || name.ends_with(".spv.d")) {
            left_out.insert(name);
        }
        if (is_shader && !files.has(name + ".spv")) {
            not_compiled.push_back(name);
        }
        if (canCook(name)) {
            const auto front = frontOf(name, files, files, rules, quality);
            if (!front.is_current) {
                not_cooked.push_back(name);
            }
            std::ranges::transform(front.sources, std::inserter(left_out, left_out.end()), &File::Source::name);
            std::ranges::for_each(front.shared, [&](const Part& part) { ret.shared.emplace(cookedName(part.sharedName()), part); });
        }
    }
    std::vector<std::string> errors;
    if (not_cooked.empty()) {  // Otherwise nobody knows all shared parts.
        auto cooked = files.names();
        std::erase_if(cooked, [&](const std::string& name) {
            const auto source = std::string_view{name}.substr(0, name.size() - std::min(name.size(), Words::COOKED.size()));
            return !name.ends_with(Words::COOKED) || ret.shared.contains(name) || (canCook(source) && files.has(source));
        });
        if (!cooked.empty()) {
            errors.push_back(fmt::format("these cooked files have no source any more: {}. MLECook build removes them", firstOf(cooked)));
        }
    } else {
        errors.push_back(fmt::format("these have no cooked file with the quality {0}, or an old one: {1}. MLECook build --quality {0} makes it",
                                     toLower(enumName(quality)), firstOf(not_cooked)));
    }
    if (!not_compiled.empty()) {
        errors.push_back(fmt::format("these shaders are not compiled: {}. A build has them in its folder shaders", firstOf(not_compiled)));
    }
    if (!errors.empty()) {
        return std::unexpected(std::move(errors));
    }
    ret.names = files.names();
    std::erase_if(ret.names, [&](const auto& name) { return left_out.contains(name); });
    return ret;
}

/// game.zip, game.part2.zip, game.part3.zip. Only game.2.zip could be another release.
Path numbered(const Path& path, usize number) {
    auto name = path.stem();
    if (number > 1) {
        name += fmt::format(".part{}", number);
    }
    name += path.extension();
    return path.parent_path() / name;
}

/// While they are written, they have another name.
Path unfinished(const Path& path) {
    auto ret = path;
    return ret += ".tmp";
}

/// Writes unfinished files, and returns the names that they get in the end.
std::expected<std::vector<Path>, std::string> writeZips(const Sources& files, const ForPlayers& wanted, const PackInfo& info) {
    std::vector<Path> ret{info.to};
    ZipWriter zip{unfinished(info.to)};
    for (const auto& name : wanted.names) {
        const auto content_r = files.read(name);
        if (!content_r) {
            return std::unexpected(fmt::format("{}: this file cannot be read", name));
        }
        const auto part = wanted.shared.find(name);
        const bool is_shared = part != wanted.shared.end();
        if (is_shared ? hashOf(part->second.info, *content_r) != part->second.hash : name.ends_with(Words::COOKED) && !File::open(*content_r)) {
            return std::unexpected(fmt::format("{}: this file is damaged. Delete it, and MLECook build makes it again", name));
        }
        if (zip.sizeWith(name, content_r->size()) > info.max_size) {
            if (isError(zip.finish())) {
                break;
            }
            ret.push_back(numbered(info.to, ret.size() + 1));
            zip = ZipWriter{unfinished(ret.back())};
        }
        if (zip.sizeWith(name, content_r->size()) > info.max_size) {
            return std::unexpected(fmt::format("{}: this file is too large for a zip file", name));
        }
        zip.add(name, *content_r);
    }
    if (isError(zip.finish())) {
        return std::unexpected(fmt::format("{} cannot be written", ret.back()));
    }
    return ret;
}
}  // namespace

std::vector<std::string> packFolders(const PackInfo& info) {
    const auto files_r = Sources::open(info.folders);
    if (!files_r) {
        return {files_r.error()};
    }
    const auto rules_r = files_r->rules();
    if (!rules_r) {
        return {rules_r.error()};
    }
    const auto wanted_r = filesForPlayers(*files_r, *rules_r, info.quality);
    if (!wanted_r) {
        return wanted_r.error();
    }

    std::error_code ec;
    std::filesystem::create_directories(info.to.parent_path(), ec);  // When this fails, nothing can be written there either.
    const auto zips_r = writeZips(*files_r, *wanted_r, info);
    if (!zips_r) {
        for (usize i = 1; std::filesystem::remove(unfinished(numbered(info.to, i)), ec); ++i) {
        }
        return {zips_r.error()};
    }
    std::vector<std::string> errors;
    for (const auto& path : *zips_r) {
        std::filesystem::rename(unfinished(path), path, ec);
        if (ec) {
            errors.push_back(fmt::format("{} cannot be replaced: {}", path, ec.message()));
        } else {
            MLE_I("{}: {}", path, bytesToString(std::filesystem::file_size(path, ec)));
        }
    }
    // The last time there may have been more of them.
    for (usize i = zips_r->size() + 1; std::filesystem::remove(numbered(info.to, i), ec); ++i) {
    }
    return errors;
}
}  // namespace mle::cook
