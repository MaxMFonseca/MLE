#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mle/core/Files.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
/// The pictures that elements and texts show, and how large they are.
class Images final {
  public:
    MLE_NO_COPY_MOVE(Images)

    Images() :
        images_(1) {}

    /// The number of a picture, 0 when there is no such file, or when it is no picture.
    u32 find(std::string_view name);
    [[nodiscard]] const std::string& name(u32 image) const { return images_[image].name; }
    [[nodiscard]] vec2f size(u32 image) const { return images_[image].size; }  ///< In pixels

    /// Looks at all files again that have changed. Returns whether a picture has another size than before.
    bool reload();

  private:
    struct Image {
        std::string name{};
        std::optional<Files::File> file{};
        vec2f size{0.0F};  // 0 when the file is gone or no picture

        void load(const std::vector<Files::File>& found);
    };

  private:
    std::vector<Image> images_;  // By their number, 0 is none.
    std::map<std::string, u32, std::less<>> numbers_;
};
}  // namespace mle::ui
