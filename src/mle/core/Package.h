#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "mle/utils/File.h"

namespace mle {
/// A file in a folder or in a zip file.
struct PackedFile {
    enum class How : u8 { LOOSE, STORED, DEFLATED };

    std::string path;  ///< Where it is in there: "weapons/cinder_bow.lua"
    u64 stamp = 0;     ///< The time of a loose file, the checksum of a packed one.
    u64 size = 0;      ///< When this and the stamp are the same as before, the content is too.

    How how = How::LOOSE;  ///< The rest is only for packed ones.
    u64 offset = 0;
    u64 packed_size = 0;

    bool operator==(const PackedFile&) const = default;
};

/// What is in a folder or a zip file.
struct Package {
    std::vector<PackedFile> files;      ///< Sorted by path
    std::vector<std::string> problems;  ///< Of single files, for example "Mein Bogen.png cannot be used, ..."

    bool operator==(const Package&) const = default;
};

/// Whether a file or folder with this name belongs to another program, like .git, .DS_Store and __MACOSX. These are left out without a message.
[[nodiscard]] bool isForeign(std::string_view name);

/// Looks into a folder or a zip file, or says what is wrong with it. Every thread may call these functions.
[[nodiscard]] std::expected<Package, std::string> listPackage(const Path& package);

[[nodiscard]] Expected<OpenFile> openPackedFile(const Path& package, const PackedFile& file);
/// All of it. Fails when the checksum of a packed file is wrong.
[[nodiscard]] Expected<Bytes> readPackedFile(const Path& package, const PackedFile& file);
}  // namespace mle
