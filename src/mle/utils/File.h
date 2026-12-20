#pragma once

#include <cstdio>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "mle/core/Result.h"
#include "mle/utils/Types.h"

namespace mle {
Expected<Bytes> readFileBytes(const Path& path);
Expected<std::string> readFileString(const Path& path);

struct FileCloser {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using FileHnd = std::unique_ptr<std::FILE, FileCloser>;

/// A file that is read in parts, like music. One thread at a time may use it.
class OpenFile final {
  public:
    static Expected<OpenFile> open(const Path& path);
    explicit OpenFile(Bytes content) :
        size_(content.size()),
        content_(std::move(content)) {}

    [[nodiscard]] u64 size() const { return size_; }
    /// Fills `out` from a place in the file on. Returns the number of bytes, which is only smaller than asked for at the end of the file.
    [[nodiscard]] Expected<usize> read(u64 offset, std::span<u8> out);

    /// From now on only this part of the file counts.
    void cut(u64 offset, u64 size);

  private:
    OpenFile() = default;

    FileHnd file_;
    u64 begin_ = 0;
    u64 size_ = 0;
    Bytes content_;  // Without a file, everything is in here.
};

/// Replaces the file in one step: after a crash or power cut it has the old content or the new one, never half of it.
/// With a backup path, the file that was there before is copied to it. When writing fails, the file stays as it was.
/// Two threads must not write the same file at the same time.
Result writeFileAtomic(const Path& path, std::span<const u8> bytes, const Path& backup = {});
Result writeFileAtomic(const Path& path, std::string_view text, const Path& backup = {});

/// A new, empty file that is written in parts, like a recording. What was there before is gone. Logs why it cannot be made.
Expected<FileHnd> createFile(const Path& path);

/// Locks a file, which is made for this, as long as the result exists. Another program that does the same waits.
Expected<FileHnd> lockFile(const Path& path);

Expected<std::vector<Path>> getEntriesInDirectory(const Path& path, bool recursive = false);
}  // namespace mle
