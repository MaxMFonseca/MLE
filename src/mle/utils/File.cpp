#include "File.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>

#include "mle/core/Logger.h"
#include "mle/utils/Utils.h"

#ifdef _WIN32
#include <io.h>

#include "mle/utils/Windows.h"
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace mle {
namespace {
FileHnd openFile(const Path& path, bool write) {
#ifdef _WIN32
    return FileHnd{_wfopen(path.c_str(), write ? L"wb" : L"rb")};
#else
    return FileHnd{std::fopen(path.c_str(), write ? "wb" : "rb")};
#endif
}

/// Of the open file. Somebody may just have put another one in its place.
u64 sizeOf(std::FILE* f) {
#ifdef _WIN32
    return as<u64>(_filelengthi64(_fileno(f)));
#else
    struct stat info{};
    fstat(fileno(f), &info);
    return as<u64>(info.st_size);
#endif
}

/// Why the last call of the C library failed, for example "No space left on device".
std::string lastError() {
    return std::generic_category().message(errno);
}

/// Waits until the disk has the file, not just the system's cache.
bool flushToDisk(std::FILE* f) {
    if (std::fflush(f) != 0) {
        return false;
    }
#ifdef _WIN32
    return _commit(_fileno(f)) == 0;
#else
    return fsync(fileno(f)) == 0;
#endif
}

/// The new name of a renamed file is only safe once its folder is on the disk too. Windows does this by itself.
void flushDirToDisk([[maybe_unused]] const Path& dir) {
#ifndef _WIN32
    const int fd = open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
#endif
}

/// Windows does not replace a file that another program has open, and virus scanners open new files for a moment.
std::error_code replaceFile(const Path& from, const Path& to) {
    std::error_code ec;
    std::filesystem::rename(from, to, ec);
#ifdef _WIN32
    for (int i = 0; ec && i < 20; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::filesystem::rename(from, to, ec);
    }
#endif
    return ec;
}

template <typename T>
Expected<T> readFile(const Path& path) {
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec)) {
        MLE_E("Not a file but a folder: {}", path);
        return std::unexpected(Result::FAILED_TO_OPEN);
    }

    const auto file = openFile(path, false);
    if (!file) {
        MLE_E("Failed to open file: {}: {}", path, lastError());
        return std::unexpected(Result::FAILED_TO_OPEN);
    }

    // The size is only a first guess: some files, like the ones in /proc, report 0.
    const auto size = std::filesystem::file_size(path, ec);
    T ret;
    usize used = 0;
    for (usize room = ec ? 4096 : as<usize>(size) + 1; std::feof(file.get()) == 0 && std::ferror(file.get()) == 0; room *= 2) {
        ret.resize(room);
        used += std::fread(ret.data() + used, 1, room - used, file.get());
    }
    if (std::ferror(file.get()) != 0) {
        MLE_E("Failed to read file: {}: {}", path, lastError());
        return std::unexpected(Result::FAILED_TO_OPEN);
    }
    ret.resize(used);
    return ret;
}
}  // namespace

std::string toText(const Path& path) {
#ifdef _WIN32
    // Not generic_u8string(): that one throws when the name is no valid Unicode, and MLE has no exceptions.
    const auto wide = path.generic_wstring();
    std::string ret(as<usize>(WideCharToMultiByte(CP_UTF8, 0, wide.data(), as<int>(wide.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), as<int>(wide.size()), ret.data(), as<int>(ret.size()), nullptr, nullptr);
    return ret;
#else
    return path.generic_string();
#endif
}

Expected<Bytes> readFileBytes(const Path& path) {
    return readFile<Bytes>(path);
}

Expected<std::string> readFileString(const Path& path) {
    return readFile<std::string>(path);
}

Expected<OpenFile> OpenFile::open(const Path& path) {
    OpenFile ret;
    ret.file_ = openFile(path, false);
    std::error_code ec;
    ret.size_ = std::filesystem::file_size(path, ec);
    if (!ret.file_ || ec) {
        MLE_E("Failed to open file: {}: {}", path, ec ? ec.message() : lastError());
        return std::unexpected(Result::FAILED_TO_OPEN);
    }
    ret.size_ = sizeOf(ret.file_.get());
    return ret;
}

Expected<usize> OpenFile::read(u64 offset, std::span<u8> out) {
    offset = std::min(offset, size_);
    out = out.first(as<usize>(std::min<u64>(out.size(), size_ - offset)));
    if (!file_) {
        std::copy_n(content_.begin() + as<isize>(begin_ + offset), out.size(), out.begin());
        return out.size();
    }
#ifdef _WIN32
    const bool found = _fseeki64(file_.get(), as<i64>(begin_ + offset), SEEK_SET) == 0;
#else
    const bool found = fseeko(file_.get(), as<off_t>(begin_ + offset), SEEK_SET) == 0;
#endif
    if (!found || std::fread(out.data(), 1, out.size(), file_.get()) != out.size()) {
        MLE_E("Failed to read {} bytes at {} of a file with {}", out.size(), offset, size_);
        return std::unexpected(Result::CORRUPTED);
    }
    return out.size();
}

void OpenFile::cut(u64 offset, u64 size) {
    offset = std::min(offset, size_);
    begin_ += offset;
    size_ = std::min(size, size_ - offset);
}

Result writeFileAtomic(const Path& path, std::span<const u8> bytes, const Path& backup) {
    Path temp = path;
    temp += ".tmp";
    std::error_code ec;

    auto file = openFile(temp, true);
    if (!file) {
        MLE_E("Failed to create file: {}: {}", temp, lastError());
        return Result::FAILED_TO_OPEN;
    }
    const bool written = std::fwrite(bytes.data(), 1, bytes.size(), file.get()) == bytes.size() && flushToDisk(file.get());
    const bool closed = std::fclose(file.release()) == 0;  // The result matters
    if (!written || !closed) {
        MLE_E("Failed to write file: {}: {}", temp, lastError());
        std::filesystem::remove(temp, ec);
        return Result::FAILED_TO_WRITE;
    }

    if (!backup.empty() && std::filesystem::exists(path, ec)) {
        // Not renamed but copied, so path is a whole file at every moment.
        std::filesystem::remove(backup, ec);
        std::filesystem::copy_file(path, backup, ec);
        if (ec) {
            MLE_W("No backup of {}: {}", path, ec.message());
        }
    }
    ec = replaceFile(temp, path);
    if (ec) {
        MLE_E("Failed to replace file: {}: {}", path, ec.message());
        std::filesystem::remove(temp, ec);
        return Result::FAILED_TO_WRITE;
    }
    flushDirToDisk(path.parent_path());
    return Result::OK;
}

Result writeFileAtomic(const Path& path, std::string_view text, const Path& backup) {
    return writeFileAtomic(path, std::span{rAs<const u8*>(text.data()), text.size()}, backup);
}

Expected<FileHnd> createFile(const Path& path) {
    auto file = openFile(path, true);
    if (!file) {
        MLE_E("Failed to create file: {}: {}", path, lastError());
        return std::unexpected(Result::FAILED_TO_OPEN);
    }
    return file;
}

Expected<FileHnd> lockFile(const Path& path) {
    auto file = openFile(path, true);
    if (!file) {
        MLE_E("Failed to create file: {}: {}", path, lastError());
        return std::unexpected(Result::FAILED_TO_OPEN);
    }
    const auto lock = [&](bool wait) {
#ifdef _WIN32
        OVERLAPPED place{};
        return LockFileEx(rAs<HANDLE>(_get_osfhandle(_fileno(file.get()))), LOCKFILE_EXCLUSIVE_LOCK | (wait ? 0 : LOCKFILE_FAIL_IMMEDIATELY), 0, 1, 0,
                          &place) != 0;
#else
        return flock(fileno(file.get()), wait ? LOCK_EX : LOCK_EX | LOCK_NB) == 0;
#endif
    };
    if (!lock(false)) {
        MLE_I("Another program uses {}. This one waits for it", path.parent_path());
        if (!lock(true)) {
            MLE_E("Failed to lock {}: {}", path, lastError());
            return std::unexpected(Result::FAILED_TO_OPEN);
        }
    }
    return file;
}

Expected<std::vector<Path>> getEntriesInDirectory(const Path& path, bool recursive) {
    std::vector<Path> entries;
    std::error_code ec;

    // Not a range-for: its ++ throws on an error, and MLE has no exceptions.
    const auto collect = [&](auto it) {
        for (; !ec && it != decltype(it){}; it.increment(ec)) {
            entries.push_back(it->path());
        }
    };
    if (recursive) {
        collect(std::filesystem::recursive_directory_iterator(path, ec));
    } else {
        collect(std::filesystem::directory_iterator(path, ec));
    }
    if (ec) {
        MLE_E("Failed to list folder {}: {}", path, ec.message());
        return std::unexpected(Result::FAILED_TO_OPEN);
    }
    return entries;
}
}  // namespace mle
