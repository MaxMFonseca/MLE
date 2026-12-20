#pragma once

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Ground.h"
#include "mle/math/Types3D.h"

namespace mle::light {
/// How far down something blocks light. The camera only sees its upper side, so a renderer has to be told.
enum class Occluder : u8 {
    THIN,    ///< Light passes below it: tree crowns.
    NORMAL,  ///< Things that float.
    SOLID,   ///< Everything down to the ground: walls, enemies, and the ground itself.
    NONE,    ///< Too loose to matter: grass, bushes. It gets light, but blocks none and sends none.
};

/// The height that stands for an occluder class, in world units. SOLID is endless. The camera sees the upper half of things, so this is only
/// for the rest: pi / 8 of their size makes them look as large as they are from the side.
[[nodiscard]] f32 thickness(Occluder occluder);

/// Turns a vector around the z axis, by as much as the x axis has to turn to point to `facing`.
[[nodiscard]] vec3f turn(vec3f v, vec2f facing);
[[nodiscard]] vec3f turnBack(vec3f v, vec2f facing);

struct Material {
    vec3f albedo{0.5F};
    vec3f emission{0.0F};  ///< Light that the camera sees.
    f32 gi_scale = 1.0F;   ///< The part of the emission that lights other things.
    Occluder occluder = Occluder::SOLID;
    bool moves = false;  ///< It was somewhere else in the last picture.
};

enum class Shape : u8 { ELLIPSOID, BOX, CYLINDER };

/// Something solid. Cylinders stand upright.
struct Object {
    Shape shape = Shape::BOX;
    vec3f center{0.0F};
    vec3f half{0.5F};          ///< Half of the size along its own axes.
    vec2f facing{1.0F, 0.0F};  ///< Where its own x axis points. Length 1.
    Material material{};

    /// Distances at which a ray enters and leaves it, the first one not below 0. In lengths of dir.
    [[nodiscard]] std::optional<NearFar> intersect(vec3f origin, vec3f dir) const;
    /// For a place on the surface.
    [[nodiscard]] vec3f normal(vec3f pos) const;
    [[nodiscard]] f32 boundingRadius() const;
};

/// A glowing ellipsoid that blocks nothing: fire, magic, the light of a lamp.
/// From far away it gives intensity * cos / distance^2, however large it is.
struct Glow {
    vec3f center{0.0F};
    vec3f half{0.2F};
    vec3f intensity{1.0F};

    [[nodiscard]] vec3f density() const;  ///< Radiance for each unit of length inside.
    /// Distances at which a ray enters and leaves it, the first one not below 0. dir has length 1.
    [[nodiscard]] std::optional<NearFar> intersect(vec3f origin, vec3f dir) const;
};

/// A classic light without a size. It counts as direct light, so only what surfaces send on is in the results of this kit.
struct Lamp {
    vec3f pos{0.0F};
    vec3f intensity{1.0F};
    f32 reach = 10.0F;  ///< It fades to nothing here.
};

struct Hit {
    f32 t = inf<f32>();              ///< Distance. Infinite when nothing was hit.
    const Object* object = nullptr;  ///< None is the ground.

    [[nodiscard]] bool any() const { return t < inf<f32>(); }
};

/// A world that knows exactly what a ray hits. z points up. All light is linear, radiance if nothing else is said.
class Scene final {
  public:
    std::string name;
    Ground ground;
    Material soil;                                ///< Of the whole ground, before paint() changes it.
    std::function<void(vec2f, Material&)> paint;  ///< Optional: another material at some places of the ground.
    std::vector<Glow> glows;
    std::vector<Lamp> lamps;
    vec3f sun_dir{0.0F, 0.0F, 1.0F};  ///< Points to the sun. Length 1.
    vec3f sun{0.0F};                  ///< Irradiance of a surface that faces it.
    vec3f sky{0.0F};                  ///< What a ray sees that hits nothing.

  public:
    void add(const Object& object);
    [[nodiscard]] std::span<const Object> objects() const { return objects_; }

    // Rays have a direction of length 1.
    /// What a camera sees.
    [[nodiscard]] Hit see(vec3f origin, vec3f dir) const;
    /// What light hits. That is the same, but without things that block no light.
    [[nodiscard]] Hit cast(vec3f origin, vec3f dir, f32 t_max = inf<f32>()) const;
    /// Whether cast() hits something. Faster.
    [[nodiscard]] bool blocked(vec3f origin, vec3f dir, f32 t_max = inf<f32>()) const;
    [[nodiscard]] Material material(const Hit& hit, vec3f pos) const;
    [[nodiscard]] vec3f normal(const Hit& hit, vec3f pos) const;

    /// Light of the sun and the lamps that arrives at a surface, with shadows.
    [[nodiscard]] vec3f direct(vec3f pos, vec3f normal) const;
    /// What a surface sends in all directions to light other things: its own light, and the direct light it reflects.
    [[nodiscard]] vec3f source(vec3f pos, vec3f normal, const Material& material) const;
    /// source() of open ground far away. Stands for all ground that is not in the picture.
    [[nodiscard]] vec3f farGround() const;

    /// Rays start this far above a surface, so they don't hit it.
    static constexpr f32 GAP = 1e-3F;

  private:
    /// Makes a hit closer when the object is in front of it.
    void addHit(Hit& hit, const Object& object, vec3f origin, vec3f dir) const;

  private:
    std::vector<Object> objects_;
    std::vector<vec4f> bounds_;  // Center and squared radius of a sphere around each object. No ray gets into those of Occluder::NONE.
};
}  // namespace mle::light
