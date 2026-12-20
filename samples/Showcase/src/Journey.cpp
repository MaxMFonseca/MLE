#include "Journey.h"

#include <algorithm>
#include <iterator>

#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"
#include "mle/core/Console.h"
#include "mle/core/Logger.h"
#include "mle/utils/Enum.h"
#include "mle/utils/String.h"

namespace showcase {
namespace {
constexpr std::string_view OURS = "show.";
}  // namespace

Journey::Journey() {
    std::ranges::transform(SCENES, std::back_inserter(pictures_),
                           [](SceneId id) { return Assets::i().texture(fmt::format("scenes/{}.jpg", toLower(enumName(id)))); });
}

Journey::~Journey() {
    Audio::i().music().stop();
    Audio::i().setSnapshot("muffled", false);
}

std::vector<std::string> Journey::pictures() const {
    std::vector<std::string> ret;
    std::ranges::transform(pictures_, std::back_inserter(ret), [](const TextureHnd& picture) { return picture.name(); });
    return ret;
}

std::string Journey::valueOf(const CVarBase& var) const {
    const auto found = values_.find(var.name());
    return found != values_.end() ? found->second : var.defaultToString();
}

void Journey::begin(const Place& place) {
    values_ = place.values;
    for (const auto& [name, value] : values_) {
        if (!name.starts_with(OURS) || Console::i().find(name) == nullptr) {
            MLE_E("The scene has a value for '{}', and the panel has no such setting", name);
        }
    }
    for (const auto& name : Console::i().search(OURS)) {
        auto* const var = Console::i().find(name);
        if (var == nullptr || !name.starts_with(OURS) || (!has_begun_ && var->toString() != var->defaultToString())) {
            continue;
        }
        if (const Result r = var->setFromString(valueOf(*var)); isError(r)) {
            MLE_E("'{}' cannot be {}: {}", name, valueOf(*var), r);
        }
    }
    has_begun_ = true;
}

void Journey::reset(const std::vector<std::string>& names) const {
    for (const auto& name : names) {
        if (auto* const var = Console::i().find(name); var != nullptr && name.starts_with(OURS)) {
            std::ignore = var->setFromString(valueOf(*var));
        }
    }
}

void Journey::playMusic(bool is_muffled) {
    auto& music = Audio::i().music();
    auto& sound = params.sound;
    if (const auto state = sound.state.get(); state_ != state) {
        state_ = state;
        music.setState(toLower(enumName(state)));
    }
    music.setParam("danger", sound.danger.get());
    if (const auto track = sound.track.get(); track_ != track) {
        track_ = track;
        const f32 fade_ms = sound.crossfade.get() * 1000.0F;
        if (track == Track::NOTHING) {
            music.stop(fade_ms);
        } else {
            music.play(toLower(enumName(track)), {.crossfade_ms = fade_ms, .sync = sound.bar.get() ? MusicSync::BAR : MusicSync::NOW});
        }
    }
    if (const bool muffled = is_muffled || sound.muffled.get(); is_muffled_ != muffled) {
        is_muffled_ = muffled;
        Audio::i().setSnapshot("muffled", muffled);
    }
}
}  // namespace showcase
