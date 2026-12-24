#include "ShaderCache.h"

#include "Shader.h"
#include "mle/core/Assert.h"
#include "mle/core/Logger.h"
#include "mle/core/Paths.h"
#include "mle/utils/File.h"

namespace mle {
const Shader& ShaderCache::get(const std::string& name) {
    auto found = shaders_.find(name);
    if (found != shaders_.end()) {
        return *found->second;
    }

    Path path = Paths::i().res() / ResPath::SHADERS;
    path /= name;
    path += ".spv";

    MLE_I("Loading shader: {}", path.string());
    auto bytes = unwrap(readFileBytes(path));
    ShaderHnd shader{new Shader()};

    shader->init(bytes, Shader::stageFromExtension(path));

    auto emplace_r = shaders_.emplace(name, std::move(shader));

    return *emplace_r.first->second;
}

void ShaderCache::shutdown() {
    MLE_I("Shutting down shader cache");
    shaders_.clear();
}
}  // namespace mle
