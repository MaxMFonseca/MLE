#include "OwnCook.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "mle/cook/Cook.h"
#include "mle/cook/Rules.h"
#include "mle/core/Logger.h"
#include "mle/core/Paths.h"
#include "mle/core/Words.h"
#include "mle/utils/Hash.h"
#include "mle/utils/Stopwatch.h"

namespace mle::assets {
namespace {
constexpr u64 MAX_KEPT = u64{2} << 30U;  // Bytes in the folder of the player

std::string_view layerOf(const Files::File& file) {
    return Files::i().layers()[file.layer].name;
}

/// The file that a source of `model` comes from. Whoever replaces a model does not want the settings that somebody below has made for the old one.
std::optional<Files::File> findSource(const Files::File& model, const std::string& name) {
    const bool is_settings = name == fmt::format("{}{}", model.name, Words::LUA);
    for (auto& file : name == model.name ? std::vector{model} : Files::i().find(name)) {
        if (!file.isMadeByTool() && (!is_settings || file.layer >= model.layer || layerOf(file) == layerOf(model))) {
            return std::move(file);
        }
    }
    return std::nullopt;
}

/// Each layer has its own.
std::optional<Files::File> rulesFileOf(const Files::File& model) {
    const auto files = Files::i().find(Words::COOK_RULES);
    const auto it = std::ranges::find(files, layerOf(model), layerOf);
    return it != files.end() ? std::optional{*it} : std::nullopt;
}

std::expected<cook::Rules, std::string> rulesOf(const Files::File& model) {
    const auto file = rulesFileOf(model);
    if (!file) {
        return cook::Rules{};
    }
    const auto code_r = Files::i().read(*file);
    return code_r ? cook::Rules::parse(file->label, {rAs<const char*>(code_r->data()), code_r->size()})
                  : std::unexpected(fmt::format("{} cannot be read", file->label));
}

cook::HashFn hashesFor(const Files::File& model) {
    return [&model](const std::string& name) -> u64 {
        const auto file = findSource(model, name);
        const auto bytes_r = file ? Files::i().read(*file) : std::unexpected(Result::NOT_FOUND);
        return bytes_r ? cook::hashOfSource(*bytes_r) : 0;
    };
}

/// Whether times say that this cooked file is new enough
bool isNewer(const Files::File& cooked, const Files::File& model, std::span<const cook::File::Source> sources) {
    const auto is_older = [&](const Files::File& file) {  // A packed file has no time.
        using enum PackedFile::How;
        return file.packed.how == LOOSE && cooked.packed.how == LOOSE && file.packed.stamp <= cooked.packed.stamp;
    };
    const auto rules = rulesFileOf(model);
    return (!rules || is_older(*rules)) && std::ranges::all_of(sources, [&](const auto& source) {
               const auto file = findSource(model, source.name);
               return file ? source.hash != 0 && is_older(*file) : source.hash == 0;
           });
}

/// The oldest ones go when there is no room for another one.
void makeRoomIn(const Path& folder, u64 bytes) {
    std::vector<std::tuple<std::filesystem::file_time_type, u64, Path>> files;
    std::error_code ec;
    for (auto& path : getEntriesInDirectory(folder).value_or(std::vector<Path>{})) {
        if (path.extension() == Words::COOKED) {
            const auto time = std::filesystem::last_write_time(path, ec);
            const u64 size = std::filesystem::file_size(path, ec);
            bytes += ec ? 0 : size;
            files.emplace_back(time, ec ? 0 : size, std::move(path));
        }
    }
    std::ranges::sort(files);
    for (auto it = files.begin(); it != files.end() && bytes > MAX_KEPT; ++it) {
        std::filesystem::remove(std::get<Path>(*it), ec);
        bytes -= std::get<u64>(*it);
    }
}

bool keep(const Path& path, std::span<const u8> bytes) {
    static std::mutex mutex;
    const std::scoped_lock lock{mutex};
    const auto folder = path.parent_path();
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);  // When this fails, so does the next line.
    const auto other_programs = lockFile(folder / ".lock");
    if (!other_programs) {
        return false;
    }
    makeRoomIn(folder, bytes.size());
    return !isError(writeFileAtomic(path, bytes));
}

/// All of it is looked at, because nobody else would notice that it is damaged and cook it again.
bool takeKept(Front& front, const Path& path, const cook::HashFn& hash, const cook::Rules& rules) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return false;
    }
    auto bytes = readFileBytes(path).value_or(Bytes{});
    const auto file_r = cook::File::open(bytes);
    if (!file_r || file_r->size() != bytes.size() || file_r->sources()[0].name != front.name || !cook::isCurrent(*file_r, hash, rules, cook::Quality::FAST)) {
        return false;
    }
    std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now(), ec);  // It is in use.
    front.own = path;
    OpenFile content{std::move(bytes)};
    return front.take(content);
}
}  // namespace

Forms formsOf(const std::string& name) {
    Forms ret;
    const auto files = Files::i().find(name);
    for (const auto& file : files) {
        auto& form = file.isMadeByTool() ? ret.cooked : ret.source;
        if (!form && layerOf(file) == layerOf(files.front())) {
            form = file;
        }
    }
    return ret;
}

bool isOld(const Front& front, bool exact) {
    const auto source = formsOf(front.name).source;
    if (!source || (!exact && isNewer(front.source, *source, front.file.sources()))) {
        return false;
    }
    const auto rules_r = rulesOf(*source);
    return !rules_r || !cook::isCurrent(front.file, hashesFor(*source), *rules_r, cook::Quality::FAST);
}

std::shared_ptr<Front> cookOwn(const std::string& name) {
    auto ret = std::make_shared<Front>();
    ret->name = name;
    ret->asked = {name};
    const auto fail = [&](std::string error) {
        ret->error = std::move(error);
        return ret;
    };
    const auto source = formsOf(name).source;
    if (!source) {
        return fail(Files::i().whyMissing(name));
    }
    ret->source = *source;
    const auto content_r = Files::i().read(*source);
    if (!content_r) {
        return fail(fmt::format("{} cannot be read", source->label));
    }
    const auto rules_r = rulesOf(*source);
    if (!rules_r) {
        return fail(rules_r.error());
    }
    // Two mods may have different files with this name.
    const u64 key = hash64({rAs<const u8*>(name.data()), name.size()}, hash64(*content_r));
    const auto path = Paths::i().user() / "cooked" / fmt::format("{:016x}{}", key, Words::COOKED);
    if (takeKept(*ret, path, hashesFor(*source), *rules_r)) {
        return ret;
    }

    const Stopwatch time;
    const auto read = [&](const std::string& file) -> Expected<Bytes> {
        ret->asked.push_back(file);
        const auto found = findSource(*source, file);
        return found ? Files::i().read(*found) : std::unexpected(Result::NOT_FOUND);
    };
    auto bytes_r = cook::cook(name, read, *rules_r, cook::Quality::FAST);
    if (!bytes_r) {
        // The cooker does not know about mods. All of its lines begin with the name of a file.
        const auto mod = source->label.substr(0, source->label.size() - name.size());
        std::string text = mod;
        for (const char c : bytes_r.error()) {
            text += c;
            text += c == '\n' ? mod : "";
        }
        return fail(std::move(text));
    }
    MLE_I("{} was cooked in {:.1f} s", source->label, time.elapsedSecFloat());
    if (keep(path, *bytes_r)) {
        ret->own = path;
        OpenFile content{std::move(*bytes_r)};
        ret->take(content);
        return ret;
    }
    ret->bytes = std::move(*bytes_r);  // Then it has to stay in memory.
    ret->file = cook::File::open(ret->bytes).value_or(cook::File{});
    return ret;
}
}  // namespace mle::assets
