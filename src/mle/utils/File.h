#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "mle/core/Result.h"
#include "mle/utils/Types.h"

namespace mle {
Expected<Bytes> readFileBytes(const Path& path);
Expected<std::string> readFileString(const Path& path);

/// Replaces the file in one step: after a crash or power cut it has the old content or the new one, never half of it.
/// With a backup path, the file that was there before is copied to it. When writing fails, the file stays as it was.
/// Two threads must not write the same file at the same time.
Result writeFileAtomic(const Path& path, std::span<const u8> bytes, const Path& backup = {});
Result writeFileAtomic(const Path& path, std::string_view text, const Path& backup = {});

Expected<std::vector<Path>> getEntriesInDirectory(const Path& path, bool recursive = false);
}  // namespace mle
