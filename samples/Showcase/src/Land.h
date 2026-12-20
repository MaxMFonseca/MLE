#pragma once

#include <optional>
#include <vector>

#include "Params.h"
#include "Place.h"
#include "mle/assets/AssetHnd.h"
#include "mle/math/Heightfield.h"
#include "mle/math/Types2D.h"
#include "mle/scene/LiveMesh.h"
#include "mle/scene/Scene.h"

namespace showcase {
/// Hills that somebody can pull up and dig away while the game runs, and the sea around them, which is at z = 0 everywhere.
///
/// It has two layers: what somebody has made of the land, and above that the plots of the houses. A plot is flat, and as high as the land below it is on
/// average, but never under water. Both are cut into pieces, and only those that change are made again.
class Land final {
  public:
    static constexpr f32 BOTTOM = -2.5F;  ///< Of the sea, and nobody digs deeper.
    static constexpr f32 TOP = 7.0F;
    static constexpr f32 DRY = 0.45F;  ///< The lowest plot

    /// The place needs hills.
    explicit Land(const Place& place);

    /// Up or down, by so many meters in the middle and less around it
    void pull(vec2f at, f32 radius, f32 up);
    /// Closer to this height. `part` 1: at once, in the middle
    void flatten(vec2f at, f32 radius, f32 height, f32 part);
    /// The land goes back to what it was, from the middle to the outside.
    void restore() { restores_ = 0.0F; }
    /// Shows what the others have done since the last one.
    void step(f32 dt, Params::Land& params);
    void show(SceneView& view) const;

    [[nodiscard]] const Heightfield& field() const { return field_; }
    /// Where something is different since the last step but one
    [[nodiscard]] const std::optional<Rectf>& changed() const { return changed_; }
    /// All of it
    [[nodiscard]] Rectf area() const { return {field_.info().origin, vec2f{as<f32>(side_ - 1) * field_.info().cell}}; }
    [[nodiscard]] usize pieces() const { return pieces_.size(); }
    /// So much of a place belongs to a way or to a house, from 0 to 1.
    [[nodiscard]] f32 trodden(vec2f pos) const;
    /// Where somebody sees the land or the sea along a ray
    [[nodiscard]] std::optional<vec3f> under(const Ray3f& ray) const;

  private:
    struct Plot {
        vec2f pos{};
        f32 radius = 0.0F;
        f32 height = 0.0F;
    };
    struct Piece {
        LiveMeshPtr land;
        LiveMeshPtr sea;  // None where everything is dry
    };
    /// What the sea looks like. Its pieces know it.
    struct Look {
        f32 waves = 0.0F;
        f32 foam = 0.0F;
        Color color = Color::WHITE;

        bool operator==(const Look&) const = default;
    };

    [[nodiscard]] usize numberOf(vec2i corner) const { return as<usize>(corner.x) + (as<usize>(corner.y) * as<usize>(side_)); }
    /// Calls it with the number of each corner in a circle, and how much it counts there: 1 in the middle, and 0 at the edge.
    void around(vec2f at, f32 radius, const auto& change);
    void touch(const Recti& corners);
    void restoreSome(f32 dt);
    /// From the two layers to the field, for all corners in dirty_
    void settle();
    [[nodiscard]] f32 averageOf(const Plot& plot) const;
    void makePiece(vec2i number);
    /// The sea and its ground from the edge of the field to the end of the world
    void makeOutside();
    [[nodiscard]] LiveMesh::Point seaPoint(vec3f pos, f32 depth) const;

  private:
    MaterialHnd land_;
    MaterialHnd sea_;
    i32 side_ = 0;             // Corners
    std::vector<f32> first_;   // As the place has it
    std::vector<f32> made_;    // The first layer
    std::vector<u8> trodden_;  // For each corner
    std::vector<Plot> plots_;
    Heightfield field_;
    std::vector<Piece> pieces_;
    Piece outside_;
    std::optional<Recti> dirty_;  // Corners that are not in the field yet
    std::optional<Rectf> changed_;
    std::optional<f32> restores_;  // Seconds since it has begun
    std::optional<Look> look_;
};
}  // namespace showcase
