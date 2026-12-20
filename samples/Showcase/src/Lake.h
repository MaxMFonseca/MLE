#pragma once

#include <vector>

#include "Heart.h"
#include "Params.h"
#include "mle/math/Heightfield.h"
#include "mle/scene/LiveMesh.h"
#include "mle/scene/Scene.h"
#include "mle/utils/RNG.h"

namespace showcase {
/// Shallow water at z = 0 that shows the world upside down. Something small lives in it, and glows wherever the water moves.
class Lake final {
  public:
    explicit Lake(const Heightfield& ground);

    /// Pushes the water down there, by about so many centimeters.
    void push(vec2f at, f32 radius, f32 much);
    void step(f32 dt, const Heightfield& ground, vec2f player, const Heart& heart, Params::Cave& params);
    void show(SceneView& view, Params::Cave& params) const;

    [[nodiscard]] bool isWet(vec2f pos) const;
    /// How much it glows there
    [[nodiscard]] f32 glowAt(vec2f pos) const;
    /// Where a drop has just fallen into it
    [[nodiscard]] const std::vector<vec2f>& drops() const { return drops_; }

  private:
    struct Corner {
        f32 depth = 0.0F;
        f32 height = 0.0F;  // Of the wave
        f32 speed = 0.0F;
        f32 glow = 0.0F;
    };
    /// The light of a part of it
    struct Block {
        vec2f middle{};
        Moving<f32> light{};  // Sum over its corners, in square meters
    };
    [[nodiscard]] usize numberOf(vec2i corner) const { return as<usize>(corner.x) + (as<usize>(corner.y) * as<usize>(size_.x)); }
    [[nodiscard]] vec2f posOf(vec2i corner) const { return origin_ + (vec2f{corner} * CELL); }
    void flow(f32 dt);
    void makeMesh();

  private:
    static constexpr f32 CELL = 0.25F;

    MaterialHnd water_;
    vec2f origin_{};
    vec2i size_{};  // Corners
    std::vector<Corner> corners_;
    std::vector<f32> pull_;  // Of the corners around each corner
    std::vector<u16> triangles_;
    std::vector<LiveMesh::Point> points_;
    std::vector<Block> blocks_;
    vec2i blocks_size_{};
    LiveMeshPtr mesh_;
    RNG rng_{3};
    vec2f player_{};
    f32 until_drop_ = 1.0F;
    std::vector<vec2f> drops_;
};
}  // namespace showcase
