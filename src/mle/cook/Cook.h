#pragma once

#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>

#include "File.h"
#include "Rules.h"

namespace mle::cook {
/// Gives the content of a source by its name in the tree, never the cooked form of it. When there is no such file, it says NOT_FOUND and logs
/// nothing: cook() also asks for files that may be missing.
using ReadFn = std::function<Expected<Bytes>(const std::string& name)>;

/// Whether cook() knows this kind of file: .glb, .gltf, .png, .jpg and .jpeg
[[nodiscard]] bool canCook(std::string_view name);

/// Takes a picture of a model that is not in the cooked file itself, see Part::isShared(). Its hash and its facts are there already.
using ShareFn = std::function<void(const Part& part, std::span<const u8> data)>;

/// Makes a cooked file from enemies/Pack1.glb, the files that this one needs, and enemies/Pack1.glb.lua if there is one, see File, Rules and
/// FileSettings. The same input always gives the same bytes. It logs what is odd in a source, and the error says what is wrong in one line or
/// more. Every thread may call it, also at the same time.
std::expected<Bytes, std::string> cook(const std::string& name, const ReadFn& read, const Rules& rules, Quality quality, const ShareFn& share = {});

/// The number that File::Source has for a source with this content. It is never 0.
[[nodiscard]] u64 hashOfSource(std::span<const u8> content);
/// Gives this number for a source by its name, or 0 when there is no such file.
using HashFn = std::function<u64(const std::string& name)>;

/// Whether cook() would make the same file again. A file with a better quality is fine too. The front of the file is enough.
[[nodiscard]] bool isCurrent(const File& file, const HashFn& hash, const Rules& rules, Quality quality);
}  // namespace mle::cook
