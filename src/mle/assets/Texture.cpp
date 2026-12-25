#include "Texture.h"

#include "Assets.h"

namespace mle {
void Texture::show() {
    if (on_card_.empty()) {
        image_ = (state() == AssetState::FAILED ? Assets::i().failed_picture_ : Assets::i().loading_picture_).get();
    } else {
        image_ = on_card_.front()->image.get();
    }
}
}  // namespace mle
