#include "Report.h"

#include "mle/core/Logger.h"
#include "mle/lua/Convert.h"
#include "mle/lua/Lua.h"

namespace mle::audio {
void Report::unknown(std::string_view what, std::string_view name, std::span<const std::string> names) const {
    const auto text = fmt::format("there is no {} \"{}\"{}", what, name, lua::detail::suggest(name, names));
    if (lua != nullptr) {
        lua->reportError(lua->currentPlace().prefix() + text);
    } else {
        MLE_E("{}", text);
    }
}
}  // namespace mle::audio
