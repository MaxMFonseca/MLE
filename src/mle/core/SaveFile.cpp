#include "SaveFile.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <mutex>

#include "Logger.h"
#include "mle/utils/Utils.h"

namespace mle {
namespace {
struct Header {
    std::array<char, 4> magic{'M', 'L', 'E', 'S'};
    u32 format{1};
    u32 version{};
    u32 reserved{};
    u64 size{};
    u64 checksum{};  // Of the whole file, with a zero here.
};
static_assert(sizeof(Header) == 32);

// An autosave on another thread and the menu may use the same save.
std::mutex mutex_;

/// FNV-1a. Finds damage, does not stop cheaters.
u64 checksum(Header header, std::span<const u8> content) {
    u64 h = 0xcbf29ce484222325ULL;
    const auto add = [&h](std::span<const u8> bytes) {
        for (const u8 b : bytes) {
            h = (h ^ b) * 0x100000001b3ULL;
        }
    };
    header.checksum = 0;
    add({rAs<const u8*>(&header), sizeof(Header)});
    add(content);
    return h;
}

Path backupPath(const Path& path) {
    Path ret = path;
    ret += ".bak";
    return ret;
}

Expected<SaveFile::Loaded> readOne(const Path& path) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return std::unexpected(Result::NOT_FOUND);
    }
    const auto file_r = readFileBytes(path);
    if (!file_r.has_value()) {
        return std::unexpected(file_r.error());
    }
    if (file_r->size() < sizeof(Header)) {
        return std::unexpected(Result::CORRUPTED);
    }

    const Header expected;
    Header header;
    std::memcpy(&header, file_r->data(), sizeof(Header));
    const auto content = std::span{file_r.value()}.subspan(sizeof(Header));
    if (header.magic != expected.magic || header.size != content.size() || header.checksum != checksum(header, content)) {
        return std::unexpected(Result::CORRUPTED);
    }
    if (header.format != expected.format) {
        return std::unexpected(Result::VERSION_MISMATCH);
    }
    return SaveFile::Loaded{.version = header.version, .bytes = Bytes(content.begin(), content.end()), .from_backup = false};
}
}  // namespace

Result SaveFile::write(const Path& path, u32 version, std::span<const u8> bytes) {
    std::scoped_lock lock(mutex_);

    // A damaged save must not replace the good backup.
    const auto current_r = readOne(path);
    if (!current_r.has_value() && current_r.error() == Result::VERSION_MISMATCH) {
        MLE_E("SaveFile: a newer engine wrote {}, so it stays as it is.", path);
        return Result::VERSION_MISMATCH;
    }
    if (!current_r.has_value() && current_r.error() != Result::NOT_FOUND) {
        MLE_W("SaveFile: {} is not usable ({}), so the older backup stays.", path, current_r.error());
    }

    Header header;
    header.version = version;
    header.size = bytes.size();
    header.checksum = checksum(header, bytes);

    Bytes file(sizeof(Header) + bytes.size());
    std::memcpy(file.data(), &header, sizeof(Header));
    std::ranges::copy(bytes, file.begin() + sizeof(Header));
    return writeFileAtomic(path, file, current_r.has_value() ? backupPath(path) : Path{});
}

Expected<SaveFile::Loaded> SaveFile::read(const Path& path) {
    std::scoped_lock lock(mutex_);

    auto save_r = readOne(path);
    if (save_r.has_value() || save_r.error() == Result::VERSION_MISMATCH) {
        return save_r;
    }

    auto backup_r = readOne(backupPath(path));
    if (backup_r.has_value()) {
        MLE_W("SaveFile: {} is not usable ({}), so its backup is loaded.", path, save_r.error());
        backup_r->from_backup = true;
        return backup_r;
    }
    return save_r.error() == Result::NOT_FOUND ? backup_r : save_r;
}
}  // namespace mle
