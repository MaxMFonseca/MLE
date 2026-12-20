#pragma once

#include <span>

#include "Result.h"
#include "mle/utils/File.h"

namespace mle {
/// Save games that survive crashes and bad disks. The content and its versions belong to the game.
///
/// Each write keeps the file before it as <name>.bak. Reading checks a checksum and falls back to that one.
/// Every thread may use it.
class SaveFile final {
  public:
    struct Loaded {
        u32 version{};
        Bytes bytes;
        bool from_backup{};  ///< The newest save was damaged or missing. Tell the player.
    };

    /// VERSION_MISMATCH: a newer engine wrote the file that is there. It is not replaced.
    static Result write(const Path& path, u32 version, std::span<const u8> bytes);
    /// NOT_FOUND: there is no save at all. CORRUPTED: neither file can be used.
    /// VERSION_MISMATCH: a newer engine wrote it.
    static Expected<Loaded> read(const Path& path);
};
}  // namespace mle
