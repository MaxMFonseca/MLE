#pragma once

#include <cgltf.h>

#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "Cook.h"

namespace mle::cook {
/// In glTF, y is up and the front of a model looks along z. In the engine z is up, and the front looks along -y, as in Blender: (x, y, z)
/// becomes (x, -z, y). Everything that a model has comes through here once, so nothing else knows about it.
constexpr mat4f TO_ENGINE{{1.0F, 0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F, 0.0F}, {0.0F, -1.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F, 1.0F}};

/// A glTF file with everything that belongs to it. It is checked, so nothing in it leads outside of the data or in a circle.
class Gltf final {
  public:
    /// The name is the one in the tree, because other files are named relative to it.
    static std::expected<Gltf, std::string> load(const std::string& name, Bytes bytes, const ReadFn& read);

    const cgltf_data* operator->() const { return data_.get(); }
    [[nodiscard]] const cgltf_data* get() const { return data_.get(); }
    [[nodiscard]] const std::string& name() const { return name_; }

    /// Every node that is in a scene, and simply every node when there is no scene
    [[nodiscard]] const std::vector<const cgltf_node*>& nodes() const { return nodes_; }
    /// From a node to the whole model, in the axes of the engine
    [[nodiscard]] mat4f toModel(const cgltf_node& node) const { return to_model_[cgltf_node_index(data_.get(), &node)]; }
    /// Relative to its parent
    [[nodiscard]] static Transform transformOf(const cgltf_node& node);
    [[nodiscard]] static mat4f matrixOf(const cgltf_node& node);

    /// All values as vectors of f32, or nothing when they are something else. Those that are not sane() are 0.
    template <typename T>
    [[nodiscard]] static std::vector<T> values(const cgltf_accessor* accessor) {
        std::vector<T> ret;
        const usize numbers = accessor != nullptr ? cgltf_num_components(accessor->type) : 0;
        if (numbers * sizeof(f32) == sizeof(T) && accessor->count > 0) {
            ret.resize(accessor->count);
            unpack(*accessor, {rAs<f32*>(ret.data()), ret.size() * numbers});
        }
        return ret;
    }
    /// Whole numbers for the corners of triangles, or nothing when they are something else
    [[nodiscard]] static std::vector<u32> indices(const cgltf_accessor& accessor);
    /// The bytes of a PNG or JPEG file
    [[nodiscard]] std::expected<Bytes, std::string> image(const cgltf_image& image, const ReadFn& read) const;

  private:
    /// Of a sparse accessor: the values that replace others, and the places of those
    struct Changes {
        cgltf_accessor values;
        cgltf_accessor places;
    };
    static Changes changesOf(const cgltf_accessor& accessor);
    static void unpack(const cgltf_accessor& accessor, std::span<f32> out);
    std::expected<void, std::string> loadBuffers(const ReadFn& read);
    /// Fills nodes_ and to_model_.
    std::expected<void, std::string> orderNodes();
    [[nodiscard]] std::expected<Bytes, std::string> readUri(std::string uri, const ReadFn& read) const;

    struct Free {
        void operator()(cgltf_data* data) const { cgltf_free(data); }
    };

    std::string name_;
    Bytes bytes_;  // data_ refers to these two.
    std::vector<Bytes> buffers_;
    std::unique_ptr<cgltf_data, Free> data_;
    std::vector<const cgltf_node*> nodes_;
    std::vector<mat4f> to_model_;  // Of every node
};
}  // namespace mle::cook
