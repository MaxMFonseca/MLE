#include "Recording.h"

#include <algorithm>
#include <expected>
#include <filesystem>
#include <system_error>
#include <utility>

#include "mle/core/SaveFile.h"
#include "mle/utils/Archive.h"

namespace mle::input {
namespace {
constexpr u32 VERSION = 2;
constexpr f32 MAX_DT = 3600.0F;
}  // namespace

Result Recording::save(const Path& path) const {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);  // Writing says what is wrong.
    return SaveFile::write(path, VERSION, toBytes(*this));
}

Expected<Recording> Recording::load(const Path& path) {
    auto file_r = SaveFile::read(path);
    if (!file_r.has_value()) {
        return std::unexpected(file_r.error());
    }
    if (file_r->version != VERSION) {
        return std::unexpected(Result::VERSION_MISMATCH);
    }
    auto ret = fromBytes<Recording>(file_r->bytes);
    // The backup of a save file would be another recording.
    if (file_r->from_backup || !ret || !std::ranges::all_of(ret->updates, [](const Update& update) { return update.dt >= 0.0F && update.dt < MAX_DT; })) {
        return std::unexpected(Result::CORRUPTED);
    }
    return std::move(*ret);
}
}  // namespace mle::input
