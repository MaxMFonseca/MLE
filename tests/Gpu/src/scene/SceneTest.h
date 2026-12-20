#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "../assets/AssetsTest.h"
#include "../lighting/Stage.h"
#include "mle/core/Allocations.h"
#include "mle/core/Console.h"
#include "mle/scene/Scene.h"
#include "mle/utils/RNG.h"

inline std::string materialOf(const Look& look) {
    const f32 strength = std::max({look.emission.r, look.emission.g, look.emission.b, 1.0F});
    const vec3f emission = look.emission / strength;
    return fmt::format(R"("name":"Look","emissiveFactor":[{},{},{}],"extensions":{{"KHR_materials_emissive_strength":{{"emissiveStrength":{}}}}},)"
                       R"("pbrMetallicRoughness":{{"baseColorFactor":[{},{},{},1],"metallicFactor":{},"roughnessFactor":{}}})",
                       emission.r, emission.g, emission.b, strength, look.albedo.r, look.albedo.g, look.albedo.b, look.metal, look.roughness);
}

/// The images of a scene as numbers
struct SceneShot {
    vec2u size{};
    std::map<std::string, std::vector<vec4f>> images;

    [[nodiscard]] vec4f at(const std::string& image, vec2u pixel) const { return images.at(image).at((usize{pixel.y} * size.x) + pixel.x); }
    [[nodiscard]] vec3f normal(vec2u pixel) const {
        const vec2f p = (vec2f{at("normal", pixel)} * 1023.0F - 511.0F) / 511.0F;
        const f32 z = 1.0F - std::abs(p.x) - std::abs(p.y);
        const f32 below = std::max(-z, 0.0F);
        return glm::normalize(vec3f{p.x >= 0.0F ? p.x - below : p.x + below, p.y >= 0.0F ? p.y - below : p.y + below, z});
    }
    /// Since the last picture, in pixels. 0 for what stands.
    [[nodiscard]] vec2f motion(vec2u pixel) const { return {at("extra", pixel).z, at("extra", pixel).w}; }
};
inline bool near(vec3f a, vec3f b, f32 tolerance = 0.03F) {
    return glm::distance(a, b) < tolerance;
}

class SceneTest : public AssetsTest {
  public:
    SceneTest() { indirect("OFF"); }
    ~SceneTest() override { indirect("MEDIUM"); }

  protected:
    static void indirect(std::string_view quality) {
        auto* setting = Console::i().find("gfx.indirect_light");
        ASSERT_NE(setting, nullptr);
        ASSERT_EQ(setting->setFromString(quality), Result::OK);
    }

    ModelHnd model(const std::string& name, const Glb& glb) {
        writeModel(name, glb);
        tell();
        const auto ret = Assets::i().model(name);
        settle();
        EXPECT_TRUE(ret.ready());
        return ret;
    }

    /// A box in both worlds: a model in the scene, and a shape on the stage that needs no models
    void box(vec3f center, vec3f size, u32 look, const quat& turn = glm::identity<quat>(), bool is_ground = false) {
        stage_.box(center, size, looks_.at(look), turn);
        if (is_ground) {
            ground_.box(center, size, looks_.at(look), turn);
        }
        scene_.models.push_back({
            .model = boxes_.at(look),
            .place = cook::Transform{.position = center, .rotation = turn, .scale = size},
            .occluder = looks_.at(look).occluder,
            .is_ground = is_ground,
        });
    }
    void addLook(const Look& look) {
        boxes_.push_back(model(fmt::format("box{}.glb", looks_.size()), cube(materialOf(look))));
        looks_.push_back(look);
    }
    /// Ground from -100 to 100, and many boxes of a few kinds, some of them outside of the picture
    void addBoxes(u64 seed, u32 count) {
        RNG rng{seed};
        for (u32 i = 0; i < 5; ++i) {
            addLook({.albedo = {rng.rngf(), rng.rngf(), rng.rngf()},
                     .emission = i == 1 ? vec3f{3.0F, 1.5F, 0.5F} : vec3f{0.0F},
                     .roughness = rng.rngf(0.3F, 1.0F),
                     .metal = i == 2 ? 0.8F : 0.0F,
                     .occluder = i == 3 ? OCCLUDER_NORMAL : OCCLUDER_SOLID});
        }
        box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
        for (u32 i = 0; i < count; ++i) {
            const vec3f axis = glm::normalize(vec3f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), 0.5F});
            box({rng.rngf(-24.0F, 24.0F), rng.rngf(-14.0F, 14.0F), rng.rngf(0.0F, 2.0F)}, {rng.rngf(0.3F, 1.5F), rng.rngf(0.3F, 1.5F), rng.rngf(0.3F, 1.5F)},
                i % 5, glm::angleAxis(rng.rngf(0.0F, 3.0F), axis));
        }
    }

    /// A box from -0.5 to 0.5 with 0 to 1 in z, like the one of the models
    static LiveMeshPtr liveBox(const MaterialHnd& material, vec3f size = vec3f{1.0F}) {
        std::vector<LiveMesh::Point> points;
        std::vector<u16> indices;
        for (glm::length_t axis = 0; axis < 3; ++axis) {
            for (const f32 side : {-1.0F, 1.0F}) {
                vec3f normal{0.0F};
                normal[axis] = side;
                vec3f right{0.0F};
                right[(axis + 1) % 3] = 1.0F;
                const vec3f up = glm::cross(normal, right);
                const auto first = as<u16>(points.size());
                for (const vec2f at : {vec2f{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}) {
                    points.push_back({.pos = (normal + (right * at.x) + (up * at.y)) * 0.5F * size, .normal = normal});
                }
                for (const int corner : {0, 1, 2, 0, 2, 3}) {
                    indices.push_back(as<u16>(first + corner));
                }
            }
        }
        return std::make_shared<const LiveMesh>(LiveMesh::CI{.name = "Box", .material = material, .points = points, .indices = indices});
    }
    /// The pictures of scene_, for a window of this size
    [[nodiscard]] SceneShot shoot(vec2u size, f32 alpha = 1.0F, f64 time = 0.0) {
        SceneShot ret;
        std::map<std::string, Pixels> pixels;
        if (!remembers_) {
            renderer_.last_view_proj_.reset();
            renderer_.last_still_.reset();
        }
        const auto point = drawFrame([&](Graph& g) {
            auto out = renderer_.draw(g, scene_, alpha, size, time);
            ret.size = out.gbuffer.depth.extent();
            view_ = out.view;
            pixels["albedo"] = {g, out.gbuffer.albedo};
            pixels["normal"] = {g, out.gbuffer.normal};
            pixels["emission"] = {g, out.gbuffer.emission};
            pixels["extra"] = {g, out.gbuffer.extra};
            pixels["depth"] = {g, out.gbuffer.depth};
            pixels["ground"] = {g, out.ground_depth};
            pixels["lit"] = {g, out.lit};
            renderer_.drawAir(g, out);
            pixels["seen"] = {g, out.lit};
            pixels["still"] = {g, renderer_.stillDepth(g, out).all};
            const auto picture = renderer_.finish_.develop(g, out.view, out.lit, scene_.grading);
            renderer_.drawWarnings(g, out, picture);
            pixels["picture"] = {g, picture};
        });
        for (const auto& [name, image] : pixels) {
            ret.images[name] = image.read(point);
        }
        return ret;
    }
    /// What the picture has to be, drawn without a scene. Call it after shoot(), because it takes the view from there.
    [[nodiscard]] SceneShot expected(std::optional<GiQuality> quality = {}) {
        SceneShot ret;
        std::map<std::string, Pixels> pixels;
        DirectLight direct;
        LampShadows lamp_shadows;
        const auto point = drawFrame([&](Graph& g) {
            const auto gbuffer = stage_.draw(g, view_);
            stage_.cast(g, view_, scene_.lamps, lamp_shadows);
            const auto shadow = stage_.cast(g, view_, {.sun_dir = scene_.day.sun_dir, .heights = scene_.heights});
            const auto light = direct.draw(g, {.gbuffer = gbuffer,
                                               .view = view_,
                                               .day = scene_.day,
                                               .lamps = scene_.lamps,
                                               .shadow = shadow,
                                               .lamp_shadows = &lamp_shadows,
                                               .source = true,
                                               .ambient = !quality});
            ret.size = gbuffer.depth.extent();
            pixels["albedo"] = {g, gbuffer.albedo};
            pixels["normal"] = {g, gbuffer.normal};
            pixels["emission"] = {g, gbuffer.emission};
            pixels["extra"] = {g, gbuffer.extra};
            pixels["depth"] = {g, gbuffer.depth};
            pixels["lit"] = {g, light.lit};
            if (quality) {
                const RadianceCascades cascades{*quality};
                const auto out = cascades.draw(g, {.view = view_,
                                                   .distance = DISTANCE,
                                                   .ground_moved = renderer_.ground_.moved(),
                                                   .sun_dir = glm::normalize(scene_.day.sun_dir),
                                                   .sky = lightColor(scene_.day.sky_color, scene_.day.sky_power),
                                                   .far_ground = lightColor(scene_.day.ground_color, scene_.day.ground_power),
                                                   .lights = scene_.lights,
                                                   .depth = gbuffer.depth,
                                                   .ground_depth = ground_.draw(g, view_).depth,
                                                   .normal = gbuffer.normal,
                                                   .emission = gbuffer.emission,
                                                   .extra = gbuffer.extra,
                                                   .source = light.source.value_or(GraphImage{})});
                ASSERT_TRUE(out.has_value());
                pixels["indirect"] = {g, out->light};
            }
        });
        for (const auto& [name, image] : pixels) {
            ret.images[name] = image.read(point);
        }
        if (quality) {
            for (usize i = 0; i < ret.images["lit"].size(); ++i) {
                const vec4f albedo = ret.images["albedo"][i];
                // Only what somebody sees has some. The guard band gets that of the closest place, because bloom looks at it.
                const vec2u edge{as<u32>(view_.guard)};
                const vec2u from = glm::clamp(vec2u{i % ret.size.x, i / ret.size.x}, edge, ret.size - edge - 1U);
                const vec2u pixel{i % ret.size.x, i / ret.size.x};
                const vec3f color = aroundColor(vec3f{Color{vec4f{vec3f{albedo}, 1.0F}}.toLinear()}, ret, pixel);
                ret.images["lit"][i] += vec4f{color * albedo.a * vec3f{ret.at("indirect", from)}, 0.0F};
            }
        }
        return ret;
    }

    /// The same as in mle/light.glsl: at its edges metal is less colorful.
    [[nodiscard]] vec3f aroundColor(vec3f albedo, const SceneShot& shot, vec2u pixel) const {
        const f32 metal = shot.at("extra", pixel).x;
        const f32 depth = shot.at("depth", pixel).x;
        if (metal == 0.0F || depth == 0.0F) {
            return albedo;
        }
        const vec4f p = view_.view_proj_inv * vec4f{((vec2f{pixel} + 0.5F) / vec2f{shot.size} * 2.0F) - 1.0F, depth, 1.0F};
        const f32 cosine = std::max(glm::dot(shot.normal(pixel), glm::normalize(view_.eye - (vec3f{p} / p.w))), 0.05F);
        const f32 roughness = std::max(shot.at("normal", pixel).z, 0.1F);
        const vec3f straight = glm::mix(vec3f{0.04F}, albedo, metal);
        const vec3f flat = (1.0F - straight) * (std::lerp(0.05F, 1.0F, std::pow(1.0F - (roughness * roughness), 2.0F)) * std::pow(1.0F - cosine, 5.0F));
        return glm::mix(albedo, straight + flat, metal);
    }

    /// Where that is in the images of the last shoot(), with the guard band around what somebody sees. "picture" has none.
    [[nodiscard]] vec2u pixelOf(vec3f pos) const { return vec2u{scene_.camera.now.project(pos, view_.visible).value_or(vec2f{0.0F}) + view_.guard}; }
    /// How many of 1000 pixels are different. `tolerance` counts for bright pixels as a part of them.
    static f32 wrong(const SceneShot& a, const SceneShot& b, const std::string& image, f32 tolerance) {
        EXPECT_EQ(a.size, b.size);
        u32 count = 0;
        u32 all = 0;
        for (u32 y = 0; y < a.size.y; ++y) {
            for (u32 x = 0; x < a.size.x; ++x) {
                const vec4f is = a.at(image, {x, y});
                const vec4f should = b.at(image, {x, y});
                ++all;
                count += glm::distance(is, should) > tolerance * std::max(1.0F, glm::length(should)) ? 1 : 0;
            }
        }
        return 1000.0F * as<f32>(count) / as<f32>(all);
    }

    static constexpr f32 DISTANCE = 23.75F;
    Setting no_taa_{"gfx.taa", "false"};  // It moves the camera by parts of a pixel. SceneTaaTest has it.
    bool remembers_ = false;  // Each picture knows the last one, as in a game. Otherwise tests can change everything between two of them.
    std::vector<Look> looks_;
    std::vector<ModelHnd> boxes_;
    Stage stage_;
    Stage ground_;
    SceneView scene_{.camera = gameCamera(),
                     .day = {.sun_dir = {0.4F, -0.5F, 0.9F},
                             .sun_color = Color{"#fff0c0"},
                             .sun_power = 0.9F,
                             .sky_color = Color{"#a0c0ff"},
                             .sky_power = 0.3F,
                             .ground_color = Color{"#806040"},
                             .ground_power = 0.2F},
                     .heights = {0.0F, 5.0F}};
    ViewData view_{};  // Of the last shoot()
    Scene renderer_;

    template <typename F>
    GpuPoint drawFrame(const F& declare) {
        return runFrame([&](GpuFrame& frame) {
            Assets::i().beginDrawing();
            Graph g{frame, cache_};
            declare(g);
            g.execute();
        });
    }

  private:
    GraphCache cache_;
};
