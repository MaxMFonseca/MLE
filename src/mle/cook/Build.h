#pragma once

#include <string>
#include <vector>

#include "File.h"

namespace mle::cook {
struct BuildInfo {
    Path from;  ///< A folder or a zip file with sources. Its rules are in the file cook.lua in there.
    Path to;    ///< A folder for nothing else. It gets files that end with .cooked, and three hidden ones: .lock, .hashes and .sources.
    Quality quality = Quality::FAST;
};

struct BuildResult {
    usize sources = 0;
    usize cooked = 0;
    usize removed = 0;
    std::vector<std::string> errors;  ///< One for each source that cannot be cooked. The others are there.
};

/// Cooks a whole folder: enemies/Pack1.glb becomes enemies/Pack1.glb.cooked in the other one. The pictures of models are in shared/ there,
/// see Part::isShared(), so a palette that all of them have takes its space only once. It only cooks what has changed, and removes what
/// has no source any more. A source with a mistake keeps the cooked file that it had before.
///
/// It needs the service Jobs, for all processor cores. Several programs may do this at the same time, and nothing is lost when one of them is
/// stopped: it has written whole files only, and the next one goes on from there.
BuildResult buildFolder(const BuildInfo& info);
}  // namespace mle::cook
