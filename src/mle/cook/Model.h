#pragma once

#include <expected>
#include <string>

#include "Builder.h"
#include "Cook.h"

namespace mle::cook {
/// Adds everything in a glTF file to a cooked file: skeletons, clips, textures, materials and meshes. The options have the ones of the settings.
std::expected<void, std::string> cookModel(const std::string& name, Bytes bytes, const FileSettings& settings, const Options& options, Quality quality,
                                           const ReadFn& read, Builder& out);
}  // namespace mle::cook
