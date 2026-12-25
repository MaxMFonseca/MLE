#include "Images.h"

#include <stb_image.h>

namespace mle::ui {
void Images::Image::load(const std::vector<Files::File>& found) {
    file.reset();
    size = vec2f{0.0F};
    if (found.empty()) {
        return;
    }
    file = found.front();
    int width = 0;
    int height = 0;
    int channels = 0;
    const auto data_r = Files::i().read(*file);
    if (data_r && stbi_info_from_memory(data_r->data(), as<int>(data_r->size()), &width, &height, &channels) != 0) {
        size = {width, height};
    }
}

u32 Images::find(std::string_view name) {
    auto number = numbers_.find(name);
    if (number == numbers_.end()) {
        const auto found = Files::i().find(name);
        if (found.empty()) {
            return 0;
        }
        number = numbers_.emplace(name, as<u32>(images_.size())).first;
        images_.push_back({.name = std::string{name}});
        images_.back().load(found);
    }
    return images_[number->second].size.x > 0.0F ? number->second : 0;
}

bool Images::reload() {
    bool changed = false;
    for (Image& image : images_) {
        const auto found = Files::i().find(image.name);
        const bool is_same = found.empty() ? !image.file : image.file == found.front();
        if (!is_same) {
            const vec2f before = image.size;
            image.load(found);
            changed = changed || image.size != before;
        }
    }
    return changed;
}
}  // namespace mle::ui
