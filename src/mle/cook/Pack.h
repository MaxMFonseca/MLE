#pragma once

#include <string>
#include <vector>

#include "File.h"
#include "mle/core/Package.h"

namespace mle::cook {
struct PackInfo {
    std::vector<Path> folders;  ///< The folder of a game, the one with its cooked files and the one with its compiled shaders, the lowest first
    Path to;                    ///< "game.zip"
    Quality quality = Quality::BEST;
    u64 max_size = ZipWriter::MAX_SIZE;  ///< When everything together is larger, there are more: game.part2.zip, game.part3.zip
};

/// Makes a zip file with everything that players need: cooked files, compiled shaders and all other files, but no sources and no settings of the
/// cooker. What shaders include is in there too, for the shaders of mods. In layers.txt it takes the place of the folders. Returns what is
/// wrong, and then there is no zip file: a source without a cooked file, with an old one, or with one that is only fast.
[[nodiscard]] std::vector<std::string> packFolders(const PackInfo& info);
}  // namespace mle::cook
