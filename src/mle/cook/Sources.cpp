#include "Sources.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iterator>
#include <ranges>
#include <span>
#include <tuple>

#include "Cook.h"
#include "mle/core/Logger.h"
#include "mle/core/Words.h"
#include "mle/utils/Archive.h"
#include "mle/utils/Hash.h"

namespace mle::cook {
namespace {
constexpr u64 HASHES_VERSION = 1;
}  // namespace

std::expected<Sources, std::string> Sources::open(std::vector<Path> packages) {
    Sources ret;
    ret.listed_at_ = std::filesystem::file_time_type::clock::now();
    for (usize i = 0; i < packages.size(); ++i) {
        auto package_r = listPackage(packages[i]);
        if (!package_r) {
            return std::unexpected(fmt::format("{}: {}", packages[i], package_r.error()));
        }
        if (!package_r->unread.empty()) {  // Otherwise the files in there would count as deleted.
            return std::unexpected(fmt::format("{}: {}", packages[i], package_r->unread));
        }
        for (auto& packed : package_r->files) {
            auto& file = ret.files_[packed.path];
            file.package = i;
            file.packed = std::move(packed);
        }
        std::ranges::move(package_r->problems, std::back_inserter(ret.problems_));
    }
    ret.packages_ = std::move(packages);
    return ret;
}

std::vector<std::string> Sources::names() const {
    const auto names = files_ | std::views::keys;
    return {names.begin(), names.end()};
}

u64 Sources::size(std::string_view name) const {
    const auto it = files_.find(name);
    return it != files_.end() ? it->second.packed.size : 0;
}

Expected<Bytes> Sources::read(const std::string& name) const {
    const auto it = files_.find(name);
    if (it == files_.end()) {
        return std::unexpected(Result::NOT_FOUND);
    }
    auto bytes_r = readPackedFile(packages_[it->second.package], it->second.packed);
    if (bytes_r) {
        it->second.hash = hashOfSource(*bytes_r);
    }
    return bytes_r;
}

u64 Sources::hash(const std::string& name) const {
    const auto it = files_.find(name);
    if (it != files_.end() && it->second.hash == 0 && !read(name)) {
        return max<u64>();  // It is there, so this is not 0. cook() says what is wrong.
    }
    return it != files_.end() ? it->second.hash.load() : 0;
}

Bytes Sources::readFront(const std::string& name) const {
    const auto it = files_.find(name);
    if (it == files_.end()) {
        return {};
    }
    return openPackedFile(packages_[it->second.package], it->second.packed).and_then([](OpenFile file) { return File::readFront(file); }).value_or(Bytes{});
}

std::expected<Rules, std::string> Sources::rules() const {
    const std::string name{Words::COOK_RULES};
    if (!has(name)) {
        return Rules{};
    }
    const auto code_r = read(name);
    return code_r ? Rules::parse(name, {rAs<const char*>(code_r->data()), code_r->size()}) : std::unexpected(fmt::format("{}: this file cannot be read", name));
}

void Sources::loadHashes(const Path& file) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) {
        return;
    }
    const auto bytes = readFileBytes(file).value_or(Bytes{});
    u64 sum = 0;
    if (bytes.size() < sizeof(sum)) {
        return;
    }
    std::memcpy(&sum, bytes.data(), sizeof(sum));
    const auto content = std::span{bytes}.subspan(sizeof(sum));
    if (hash64(content, HASHES_VERSION) != sum) {
        return;  // Then the files have to be read again, and nothing else is lost.
    }
    Reader reader{content};
    reader(known_);
    for (const auto& known : known_) {
        const auto it = files_.find(known.name);
        if (it != files_.end() && it->second.packed.size == known.size && it->second.packed.stamp == known.stamp) {
            it->second.hash = known.hash;
        }
    }
}

Result Sources::saveHashes(const Path& file) const {
    // Somebody may change a file again before its time does, and some disks only know every second one. So a file that was new when it was
    // read has to be read again.
    const auto is_settled = [&](const PackedFile& packed) {
        using Time = std::filesystem::file_time_type;
        return packed.how != PackedFile::How::LOOSE || Time{Time::duration{as<Time::rep>(packed.stamp)}} < listed_at_ - 2s;
    };
    std::vector<Known> known;
    for (const auto& [name, source] : files_) {
        if (const u64 hash = source.hash; hash != 0 && is_settled(source.packed)) {
            known.push_back({.name = name, .size = source.packed.size, .stamp = source.packed.stamp, .hash = hash});
        }
    }
    if (known == known_) {
        return Result::OK;
    }
    Writer writer;
    writer(known);
    const u64 sum = hash64(writer.bytes(), HASHES_VERSION);
    Bytes bytes(sizeof(sum));
    std::memcpy(bytes.data(), &sum, sizeof(sum));
    bytes.insert(bytes.end(), writer.bytes().begin(), writer.bytes().end());
    return writeFileAtomic(file, bytes);
}

std::string cookedName(std::string_view name) {
    return fmt::format("{}{}", name, Words::COOKED);
}

std::string_view ownerOfSettings(std::string_view name) {
    const auto owner = name.ends_with(Words::LUA) ? name.substr(0, name.size() - Words::LUA.size()) : "";
    return canCook(owner) ? owner : "";
}

Front frontOf(const std::string& name, const Sources& sources, const Sources& cooked, const Rules& rules, Quality quality) {
    const auto cooked_name = cookedName(name);
    const auto bytes = cooked.readFront(cooked_name);
    const auto file_r = File::open(bytes);
    if (!file_r) {
        return {};
    }
    Front ret{.sources = {file_r->sources().begin(), file_r->sources().end()}, .shared = {}};
    std::ranges::copy_if(file_r->parts(), std::back_inserter(ret.shared), &Part::isShared);
    const auto hash = [&](const std::string& source) { return sources.hash(source); };
    const auto is_there = [&](const Part& part) { return cooked.size(cookedName(part.sharedName())) == part.size; };
    ret.is_current = file_r->size() == cooked.size(cooked_name) && ret.sources[0].name == name && isCurrent(*file_r, hash, rules, quality) &&
                     std::ranges::all_of(ret.shared, is_there);
    return ret;
}
}  // namespace mle::cook
