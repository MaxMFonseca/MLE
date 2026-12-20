#include "Build.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <expected>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <ranges>
#include <set>
#include <span>
#include <string_view>
#include <tuple>

#include "Cook.h"
#include "Sources.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/core/Words.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/String.h"

namespace mle::cook {
namespace {
class Build final {
  public:
    explicit Build(const BuildInfo& info) :
        info_(info) {}

    BuildResult run() {
        std::error_code ec;
        std::filesystem::create_directories(info_.to, ec);
        if (ec) {
            return fail(fmt::format("{} cannot be made: {}", info_.to, ec.message()));
        }
        const auto lock_r = lockFile(info_.to / ".lock");
        if (!lock_r) {
            return fail(fmt::format("{} cannot be used", info_.to));
        }
        if (auto open_r = open(); !open_r) {
            return fail(std::move(open_r.error()));
        }
        cookAll(findOld());
        removeOld();
        std::ignore = sources_.saveHashes(hashes());
        saveNeeded();
        return std::move(ret_);
    }

  private:
    BuildResult fail(std::string text) {
        ret_.errors.push_back(std::move(text));
        return std::move(ret_);
    }
    [[nodiscard]] Path hashes() const { return info_.to / ".hashes"; }

    std::expected<void, std::string> open() {
        auto sources_r = Sources::open({info_.from});
        auto cooked_r = Sources::open({info_.to});
        if (!sources_r || !cooked_r) {
            return std::unexpected(!sources_r ? sources_r.error() : cooked_r.error());
        }
        sources_ = std::move(*sources_r);
        cooked_ = std::move(*cooked_r);
        sources_.loadHashes(hashes());

        auto rules_r = sources_.rules();
        if (!rules_r) {
            return std::unexpected(rules_r.error());
        }
        rules_ = std::move(*rules_r);

        for (const auto& name : sources_.names()) {
            if (canCook(name)) {
                names_.push_back(name);
            } else if (const auto source = ownerOfSettings(name); !source.empty() && !sources_.has(source)) {
                MLE_W("{}: there is no {} next to it", name, source);
            }
        }
        ret_.sources = names_.size();
        const auto log = [](const std::string& text) { MLE_W("{}", text); };
        std::ranges::for_each(sources_.problems(), log);
        std::ranges::for_each(rules_.unused(names_), log);
        return {};
    }

    /// The names of all sources whose cooked file is missing or old. The largest ones come first, because the others can be cooked beside them.
    std::vector<std::string> findOld() {
        std::vector<Front> fronts(names_.size());
        Jobs::i().parallelFor("Find changes", names_.size(), 16, [&](usize begin, usize end) {
            for (usize i = begin; i < end; ++i) {
                fronts[i] = frontOf(names_[i], sources_, cooked_, rules_, info_.quality);
            }
        });
        std::vector<std::string> ret;
        for (usize i = 0; i < names_.size(); ++i) {
            if (!fronts[i].is_current) {
                ret.push_back(names_[i]);
            }
            std::ranges::transform(fronts[i].shared, std::back_inserter(shared_[names_[i]]), &Part::sharedName);
            needed_[names_[i]] = std::move(fronts[i].sources);
        }
        std::ranges::stable_sort(ret, std::ranges::greater{}, [&](const auto& name) { return sources_.size(name); });
        return ret;
    }

    void cookAll(const std::vector<std::string>& names) {
        Jobs::i().parallelFor("Cook", names.size(), 1, [&](usize i, usize /*end*/) {
            const Stopwatch time;
            const auto size_r = cook(names[i]);
            const std::scoped_lock lock{mutex_};
            if (size_r) {
                ++ret_.cooked;
                MLE_I("[{}/{}] {}: {} to {} in {:.1f} s", ret_.cooked + ret_.errors.size(), names.size(), names[i], bytesToString(sources_.size(names[i])),
                      bytesToString(*size_r), time.elapsedSecFloat());
            } else {
                ret_.errors.push_back(size_r.error());
            }
        });
        std::ranges::sort(ret_.errors);  // They come in any order.
    }

    /// Returns the size of the cooked file.
    [[nodiscard]] std::expected<usize, std::string> cook(const std::string& name) {
        std::vector<std::string> shared;
        bool is_written = true;
        const auto share = [&](const Part& part, std::span<const u8> data) {
            shared.push_back(part.sharedName());
            is_written = is_written && (!isNew(part) || write(part.sharedName(), data));
        };
        const auto bytes_r = cook::cook(name, [&](const std::string& source) { return sources_.read(source); }, rules_, info_.quality, share);
        if (!bytes_r) {
            return std::unexpected(bytes_r.error());
        }
        if (!is_written || !write(name, *bytes_r)) {
            return std::unexpected(fmt::format("{}: its cooked file cannot be written to {}", name, info_.to));
        }
        std::vector<File::Source> needed;
        if (const auto file_r = File::open(*bytes_r)) {
            needed.assign(file_r->sources().begin(), file_r->sources().end());
        }
        const std::scoped_lock lock{mutex_};
        shared_[name] = std::move(shared);
        needed_[name] = std::move(needed);
        return bytes_r->size();
    }

    /// Whether nobody has written this shared part yet. When its writer gets stopped now, the next build finds out that it is missing.
    [[nodiscard]] bool isNew(const Part& part) {
        const std::scoped_lock lock{mutex_};
        return cooked_.size(cookedName(part.sharedName())) != part.size && written_.insert(part.hash).second;
    }

    [[nodiscard]] bool write(const std::string& name, std::span<const u8> bytes) const {
        const auto path = info_.to / cookedName(name);
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);  // When this fails, so does the next line.
        return !isError(writeFileAtomic(path, bytes));
    }

    /// A list for cmake --install: the files that only models need, like enemies/wolf.bin. Their names do not say that.
    void saveNeeded() {
        std::set<std::string_view> names;
        for (const auto& source : needed_ | std::views::values | std::views::join) {
            if (sources_.has(source.name) && !canCook(source.name) && ownerOfSettings(source.name).empty()) {
                names.insert(source.name);
            }
        }
        const auto path = info_.to / ".sources";
        const auto text = names.empty() ? "" : fmt::format("{}\n", fmt::join(names, "\n"));
        std::error_code ec;
        const bool is_old = !std::filesystem::exists(path, ec) || readFileString(path).value_or("?") != text;
        if (is_old && isError(writeFileAtomic(path, {rAs<const u8*>(text.data()), text.size()}))) {
            ret_.errors.push_back(fmt::format("{} cannot be written", path));
        }
    }

    /// Removes cooked files without a source, shared parts that no file has any more, and what somebody has left there who was stopped while he
    /// wrote.
    void removeOld() {
        std::set<std::string_view> used{names_.begin(), names_.end()};
        std::ranges::for_each(shared_, [&](const auto& entry) { used.insert(entry.second.begin(), entry.second.end()); });
        for (const auto& file : cooked_.names()) {
            const bool is_cooked = file.ends_with(Words::COOKED);
            const auto source = std::string_view{file}.substr(0, file.size() - (is_cooked ? Words::COOKED.size() : 0));
            const bool is_rest = file.ends_with(fmt::format("{}.tmp", Words::COOKED));
            if (!is_rest && (!is_cooked || used.contains(source))) {
                continue;
            }
            auto path = info_.to / file;
            std::error_code ec;
            std::filesystem::remove(path, ec);
            if (ec) {
                ret_.errors.push_back(fmt::format("{} cannot be removed: {}", path, ec.message()));
                continue;
            }
            ret_.removed += is_cooked ? 1 : 0;
            // And folders in which nothing is left. This stops at the first one that is not empty.
            for (path = path.parent_path(); path != info_.to && std::filesystem::remove(path, ec); path = path.parent_path()) {
            }
        }
    }

    const BuildInfo& info_;
    Sources sources_;
    Sources cooked_;
    Rules rules_;
    std::vector<std::string> names_;  // Of all sources, sorted

    std::mutex mutex_;                                         // For the rest, while everything is cooked
    std::map<std::string, std::vector<std::string>> shared_;   // The names of the shared parts of each source
    std::set<u64> written_;                                    // Hashes of shared parts
    std::map<std::string, std::vector<File::Source>> needed_;  // What each source was cooked from
    BuildResult ret_;
};
}  // namespace

BuildResult buildFolder(const BuildInfo& info) {
    return Build{info}.run();
}
}  // namespace mle::cook
