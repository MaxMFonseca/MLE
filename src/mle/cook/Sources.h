#pragma once

#include <atomic>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "File.h"
#include "Rules.h"
#include "mle/core/Package.h"

namespace mle::cook {
/// The files of some folders and zip files that lie on each other, for cook() without the service Files. Every thread may read.
class Sources final {
  public:
    /// The lowest one comes first. The error says which one cannot be read.
    static std::expected<Sources, std::string> open(std::vector<Path> packages);

    /// By name
    [[nodiscard]] std::vector<std::string> names() const;
    [[nodiscard]] bool has(std::string_view name) const { return files_.contains(name); }
    [[nodiscard]] u64 size(std::string_view name) const;
    /// Files that cannot be used, for example because of their name.
    [[nodiscard]] const std::vector<std::string>& problems() const { return problems_; }

    // For cook() and isCurrent(). The hash of a file is only made once.
    [[nodiscard]] Expected<Bytes> read(const std::string& name) const;
    [[nodiscard]] u64 hash(const std::string& name) const;
    /// The front of a cooked file, or nothing when it is not there.
    [[nodiscard]] Bytes readFront(const std::string& name) const;
    /// What cook.lua says. Without this file there are no rules.
    [[nodiscard]] std::expected<Rules, std::string> rules() const;

    /// Hashes from the last time. They count for files that have the same size and time as then, so nobody has to read these.
    void loadHashes(const Path& file);
    /// Only writes when there is something new.
    Result saveHashes(const Path& file) const;

  private:
    struct Entry {
        usize package = 0;
        PackedFile packed;
        mutable std::atomic<u64> hash = 0;  // 0 when nobody knows it yet
    };
    /// What saveHashes() writes about a file
    struct Known {
        std::string name{};
        u64 size = 0;
        u64 stamp = 0;
        u64 hash = 0;

        bool operator==(const Known&) const = default;
        void fields(this auto& self, auto& archive) { archive(self.name, self.size, self.stamp, self.hash); }
    };

    std::vector<Path> packages_;
    std::map<std::string, Entry, std::less<>> files_;
    std::vector<std::string> problems_;
    std::vector<Known> known_;  // As it was loaded
    std::filesystem::file_time_type listed_at_;
};

/// weapons/bow.glb.cooked
[[nodiscard]] std::string cookedName(std::string_view name);
/// weapons/bow.glb for weapons/bow.glb.lua, or nothing for a file that has no settings for another one
[[nodiscard]] std::string_view ownerOfSettings(std::string_view name);

/// What the front of a cooked file says. Nothing when there is none.
struct Front {
    std::vector<File::Source> sources;
    std::vector<Part> shared;  ///< Those of its parts that are files of their own
    bool is_current = false;   ///< cook() would make the same now, and all of it is there.
};
/// About the cooked file of a source
[[nodiscard]] Front frontOf(const std::string& name, const Sources& sources, const Sources& cooked, const Rules& rules, Quality quality);
}  // namespace mle::cook
