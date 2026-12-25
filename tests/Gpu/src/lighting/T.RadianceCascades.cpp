#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "Stage.h"
#include "kit/card/CardInputs.h"
#include "kit/light/CascadeSlice.h"
#include "kit/light/Cascades.h"
#include "kit/light/Scenes.h"
#include "mle/lighting/RadianceCascades.h"

using namespace cascades;

// The algorithm is tested without a card, in tests/Unit/src/kit. Here the shaders have to find the same, pass by pass.

namespace {
/// The parts of a buffer of a graph as values, when the graph has run
template <typename T>
class Values final {
  public:
    Values() = default;
    Values(Graph& g, const GraphBuffer& from) :
        buffer_(unwrap(Gpu::i().create(BufferCI{.name = "Values", .size = from.size(), .readback = true}))) {
        const auto to = g.import(*buffer_);
        g.copy("Values").from(from).to(to).run([from, to](Pass& p) { copy(p.vk(), p.buffer(from).vk(), 0, p.buffer(to).vk(), 0, from.size()); });
    }
    /// After Gpu::wait()
    [[nodiscard]] std::vector<T> read() const {
        std::vector<T> ret(buffer_->size() / sizeof(T));
        std::memcpy(ret.data(), buffer_->data(), ret.size() * sizeof(T));
        return ret;
    }

  private:
    BufferHnd buffer_;
};

/// One scene, with the light of the CPU and that of the card
struct Both {
    light::Inputs in;
    light::Cascades cpu;
    std::vector<vec4f> solid;
    std::vector<vec4f> source;
    std::vector<vec4f> emission;
    std::vector<vec4f> normal;
    std::array<std::vector<vec4f>, AIR_MIPS> air;
    std::array<std::vector<vec4f>, AIR_MIPS> air_shape;
    std::vector<CascadeProbeData> probes;
    std::array<std::vector<CascadeRayData>, MAX_LEVELS> rays;
    std::vector<vec4f> light;

    Both(std::string_view name, const light::View& view, GiQuality quality) :
        cpu(Settings::of(quality)) {
        const auto scene = unwrap(light::makeScene(name));
        in = light::renderInputs(scene, view);
        cpu.render(in, scene);
        const light::CardInputs inputs{in, scene};
        EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());

        const RadianceCascades cascades{quality};
        GraphCache cache;
        Pixels solid_p;
        Pixels source_p;
        Pixels emission_p;
        Pixels normal_p;
        std::array<Pixels, AIR_MIPS> air_p;
        std::array<Pixels, AIR_MIPS> shape_p;
        Pixels light_p;
        Values<CascadeProbeData> probes_v;
        std::array<Values<CascadeRayData>, MAX_LEVELS> rays_v;
        const u32 levels = Settings::of(quality).levels;
        const auto point = runGraph(cache, [&](Graph& g) {
            const auto out = cascades.draw(g, inputs.import(g)).value();
            solid_p = {g, out.solid};
            source_p = {g, out.source};
            emission_p = {g, out.emission};
            normal_p = {g, out.normal};
            for (u32 i = 0; i < AIR_MIPS; ++i) {
                air_p.at(i) = {g, out.air.mip(i)};
                shape_p.at(i) = {g, out.air_shape.mip(i)};
            }
            light_p = {g, out.light};
            probes_v = {g, out.probes};
            for (u32 i = 1; i < levels; ++i) {
                rays_v.at(i) = {g, out.rays.at(i)};
            }
        });
        solid = solid_p.read(point);
        source = source_p.read(point);
        emission = emission_p.read(point);
        normal = normal_p.read(point);
        for (u32 i = 0; i < AIR_MIPS; ++i) {
            air.at(i) = air_p.at(i).read(point);
            air_shape.at(i) = shape_p.at(i).read(point);
        }
        light = light_p.read(point);
        probes = probes_v.read();
        for (u32 i = 1; i < levels; ++i) {
            rays.at(i) = rays_v.at(i).read();
        }
    }
};

/// How far values are apart: how many are more than allowed, and the worst one
class Apart final {
  public:
    explicit Apart(std::string what) :
        what_(std::move(what)) {}

    void add(f32 got, f32 expected, f32 allowed, const std::string& where) {
        ++all_;
        const f32 off = std::abs(got - expected) / allowed;
        if (off <= 1.0F) {
            return;
        }
        ++wrong_;
        if (!(off <= worst_)) {
            worst_ = off;
            text_ = fmt::format("{}: {} instead of {}, allowed is {}", where, got, expected, allowed);
        }
    }
    void add(vec3f got, vec3f expected, f32 allowed, const std::string& where) {
        for (i32 i = 0; i < 3; ++i) {
            add(got[i], expected[i], allowed, where);
        }
    }
    /// part: of the values that may be wrong, because a rounding has decided something else there
    void expect(f32 part) const {
        EXPECT_LE(as<f32>(wrong_), part * as<f32>(all_)) << what_ << ": " << wrong_ << " of " << all_ << " are wrong. The worst one: " << text_;
    }

  private:
    std::string what_;
    usize all_ = 0;
    usize wrong_ = 0;
    f32 worst_ = 0.0F;
    std::string text_;
};

/// One step of a number with so many bits after the first one
f32 bit(f32 v, i32 bits) {
    return std::ldexp(1.0F, std::max(std::ilogb(std::max(std::abs(v), 1e-9F)), -14) - bits);
}
std::string at(vec2u p) {
    return fmt::format("{}, {}", p.x, p.y);
}

const light::View SMALL{{.distance = 6.3F}, {160, 72}, 24};
/// Texels of two pixels, a grid that sticks to ground which has moved, and a camera that looks flat
const light::View MOVED{{.target = {0.37F, -0.21F, 0.0F}, .pitch = 0.9F, .distance = 14.0F}, {203, 410}, 32};
}  // namespace

class CascadesOnTheCard : public testing::TestWithParam<std::string_view> {};
INSTANTIATE_TEST_SUITE_P(Scenes, CascadesOnTheCard, testing::ValuesIn(light::sceneNames()), [](const auto& info) { return std::string{info.param}; });

TEST_P(CascadesOnTheCard, FindTheSameAsOnTheCpu) {
    for (const auto& [name, view, quality] :
         {std::tuple{"small", SMALL, GiQuality::MEDIUM}, std::tuple{"moved", MOVED, GiQuality::LOW}, std::tuple{"high", SMALL, GiQuality::HIGH}}) {
        SCOPED_TRACE(name);
        const Both both{GetParam(), view, quality};
        const auto& pictures = both.cpu.pictures();
        const Layout& layout = pictures.layout();

        Apart solid{"solid"};
        Apart thick{"thickness"};
        Apart source{"source"};
        Apart emission{"emission"};
        Apart normal{"normal"};
        for (u32 y = 0; y < layout.size.y; ++y) {
            for (u32 x = 0; x < layout.size.x; ++x) {
                const vec2u texel{x, y};
                const usize n = (as<usize>(y) * layout.size.x) + x;
                const auto& s = pictures.solid()[texel];
                const auto& surface = pictures.surface()[texel];
                // Differences of numbers with 24 bits: more than a bit of a half float is lost when they are close to 0
                const f32 near = 1e-6F * pictures.invDepth(texel, vec2f{texel} + 0.5F, pictures.ray(vec2f{texel} + 0.5F).z);
                solid.add(both.solid[n].x, s.inv_depth, bit(s.inv_depth, 10) + near, at(texel));
                // They come from the difference between two pixels
                solid.add(both.solid[n].y, s.slope.x, bit(s.slope.x, 10) + (300.0F * near), at(texel));
                solid.add(both.solid[n].z, s.slope.y, bit(s.slope.y, 10) + (300.0F * near), at(texel));
                thick.add(both.solid[n].w, std::min(s.thick, 65504.0F), 0.002F + bit(s.thick < 1e4F ? s.thick : 1.0F, 10), at(texel));
                source.add(vec3f{both.source[n]}, surface.source, 0.0F + 1e-9F, at(texel));
                emission.add(vec3f{both.emission[n]}, surface.emission, 0.0F + 1e-9F, at(texel));
                normal.add(light::unpackedNormal(vec2f{both.normal[n]}), surface.normal, 0.006F, at(texel));
                normal.add(both.normal[n].w, surface.ground ? 1.0F : 0.0F, 0.1F, at(texel));
            }
        }
        solid.expect(0.002F);
        thick.expect(0.002F);
        source.expect(0.0F);
        emission.expect(0.0F);
        normal.expect(0.002F);

        for (u32 mip = 0; mip < AIR_MIPS; ++mip) {
            Apart light{fmt::format("air, mip {}", mip)};
            Apart shape{fmt::format("place of the air, mip {}", mip)};
            const auto& air = pictures.air(mip);
            for (u32 y = 0; y < air.size().y; ++y) {
                for (u32 x = 0; x < air.size().x; ++x) {
                    const auto& a = air[{x, y}];
                    const usize n = (as<usize>(y) * air.size().x) + x;
                    const vec3f got{both.air.at(mip)[n]};
                    for (i32 i = 0; i < 3; ++i) {
                        light.add(got[i], a.light[i], 2.01F * bit(a.light[i], 5), at({x, y}));
                    }
                    if (const f32 all = light::brightness(a.light); all > 1e-3F && light::brightness(got) > 1e-3F) {
                        const vec4f s = both.air_shape.at(mip)[n] / light::brightness(got);
                        shape.add(s.x * AIR_UNITS, a.height * AIR_UNITS / all, 0.02F, at({x, y}));
                        shape.add(s.y * AIR_UNITS, a.half * AIR_UNITS / all, 0.02F, at({x, y}));
                        shape.add(s.z * AIR_TEXELS, a.at.x * AIR_TEXELS / all, 0.3F, at({x, y}));
                        shape.add(s.w * AIR_TEXELS, a.at.y * AIR_TEXELS / all, 0.3F, at({x, y}));
                    }
                }
            }
            light.expect(0.002F);
            shape.expect(0.01F);
        }

        // The probes of all cascades are one after the other.
        usize first_probe = 0;
        for (u32 i = 0; i < layout.levels; ++i) {
            const auto& grid = both.cpu.grid(i);
            Apart probes{fmt::format("probes of cascade {}", i)};
            Apart normals{fmt::format("normals of the probes of cascade {}", i)};
            for (usize n = 0; n < grid.probes.size(); ++n) {
                const auto& got = both.probes[first_probe + n];
                probes.add(got.pos, grid.probes[n].pos, 2e-4F, std::to_string(n));
                probes.add(got.ground, grid.probes[n].ground, 2e-4F, std::to_string(n));
                normals.add(light::unpackedNormal(((got.normal * 511.0F) + 511.0F) / 1023.0F), grid.probes[n].normal, 0.006F, std::to_string(n));
            }
            probes.expect(0.0F);
            normals.expect(0.002F);
            first_probe += grid.probes.size();
            if (i == 0) {
                continue;
            }

            Apart energy{fmt::format("light of the rays of cascade {}", i)};
            Apart place{fmt::format("places of the lights of cascade {}", i)};
            Apart lying{fmt::format("glowing ground, cascade {}", i)};
            Apart below{fmt::format("ground below cascade {}", i)};
            Apart cover{fmt::format("places of what covers the sky, cascade {}", i)};
            Apart horizon{fmt::format("horizons of cascade {}", i)};
            f32 most = 0.0F;
            for (const auto& ray : grid.rays) {
                for (const auto& light : ray.lights) {
                    most = std::max(most, light::brightness(light.energy));
                }
            }
            for (usize n = 0; n < grid.rays.size(); ++n) {
                const auto& ray = grid.rays[n];
                const auto& got = both.rays.at(i)[n];
                const f32 ground = grid.probes[n / (layout.level.at(i).dirs / 2)].ground;
                const std::string where = fmt::format("ray {}", n);
                const auto compare = [&](const CascadeStoredLight& a, const light::Cascades::Light& b, f32 least, Apart& places) {
                    const vec3f light = unpackLight(a.energy);
                    const f32 all = light::brightness(b.energy);
                    energy.add(light::brightness(light), all, (0.04F * all) + (0.01F * least) + 1e-9F, where);
                    if (all > 0.05F * least && light::brightness(light) > 0.0F) {
                        const vec2f there = glm::unpackHalf2x16(a.at);
                        places.add(there.x, b.at.x, 0.1F + (0.01F * std::abs(b.at.x)), where);
                        places.add(there.y, b.at.y, 0.1F + (0.01F * std::abs(b.at.y)), where);
                        const vec2f height = glm::unpackHalf2x16(a.height);
                        places.add(height.x, b.height - ground, 0.05F, where);
                        places.add(std::abs(height.y), b.spread, 0.1F + (0.02F * b.spread), where);
                        lying.add(std::signbit(height.y) ? 1.0F : 0.0F, b.flat ? 1.0F : 0.0F, 0.1F, where);
                    }
                };
                for (u32 k = 0; k < SLOTS; ++k) {
                    compare(got.lights[k], ray.lights.at(k), most, place);
                }
                compare(got.cover, ray.cover, 1.0F, cover);
                below.add(light::brightness(unpackLight(got.ground)), light::brightness(ray.ground), (0.04F * light::brightness(ray.ground)) + 1e-3F, where);
                const vec2f edge = glm::unpackHalf2x16(got.horizon);
                horizon.add(edge.y, ray.near, 1e-4F + (0.02F * ray.near), where);
                horizon.add(edge.x, ray.near > 0.0F ? ray.height - ground : 0.0F, 0.05F, where);
            }
            energy.expect(0.01F);
            lying.expect(0.01F);
            below.expect(0.01F);
            place.expect(0.02F);
            // Rounding can decide which one of two edges in the same direction it is
            cover.expect(0.2F);
            horizon.expect(0.1F);
        }

        Apart light{"light"};
        Apart far_off{"light that is far off"};
        for (u32 y = 0; y < view.visible().y; ++y) {
            for (u32 x = 0; x < view.visible().x; ++x) {
                const vec2u pixel = vec2u{x, y} + view.guard();
                const vec3f expected = both.cpu.irradiance(pixel, light::unpackedNormal(light::packedNormal(both.in.normal[pixel])));
                const vec3f got = vec3f{both.light[(as<usize>(pixel.y) * view.extent().x) + pixel.x]} * glm::pi<f32>();
                light.add(light::brightness(got), light::brightness(expected), (0.01F * light::brightness(expected)) + 1e-3F, at(pixel));
                far_off.add(light::brightness(got), light::brightness(expected), (0.1F * light::brightness(expected)) + 1e-3F, at(pixel));
            }
        }
        // Far from the normals of the probes, a guess is the difference of large numbers
        light.expect(0.03F);
        far_off.expect(0.002F);
    }
}

// Weak cards and previews
TEST(RadianceCascades, NothingWithoutQualityOrInASmallPicture) {
    const auto scene = unwrap(light::makeScene("furnace"));
    const auto in = light::renderInputs(scene, SMALL);
    const light::CardInputs inputs{in, scene};
    const RadianceCascades off{GiQuality::OFF};
    const RadianceCascades medium{};
    GraphCache cache;
    runGraph(cache, [&](Graph& g) {
        EXPECT_FALSE(off.draw(g, inputs.import(g)).has_value());
        auto small = inputs.import(g);
        ViewData view = small.view;
        view.visible = {63.0F, 200.0F};
        EXPECT_FALSE(medium.draw(g, {.view = view}).has_value());
        EXPECT_TRUE(medium.draw(g, small).has_value());
    });
}

// Half floats end at 65504, and what is endless would spread to all places around it.
TEST(RadianceCascades, VeryBrightLightIsNotEndless) {
    const auto scene = unwrap(light::makeScene("yard"));
    const auto in = light::renderInputs(scene, SMALL);
    const light::CardInputs inputs{in, scene};
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    const RadianceCascades cascades;
    GraphCache cache;
    Pixels light;
    const auto point = runGraph(cache, [&](Graph& g) {
        auto bright = inputs.import(g);
        bright.sky = vec3f{60000.0F, 100.0F, 0.0F};
        light = {g, cascades.draw(g, bright).value().light};
    });
    const auto all = light.read(point);
    const vec2u size = SMALL.extent();
    for (u32 y = SMALL.guard(); y < size.y - SMALL.guard(); ++y) {
        for (u32 x = SMALL.guard(); x < size.x - SMALL.guard(); ++x) {
            const vec4f one = all[(as<usize>(y) * size.x) + x];
            ASSERT_TRUE(one.r > 0.0F && one.r < 65504.0F && one.g > 0.0F && one.g < 1000.0F) << one.r << " and " << one.g << " at " << x << ", " << y;
        }
    }
}

// Whoever turns the camera up sees places where nobody has drawn anything. They are black, and spoil no light of others.
TEST(RadianceCascades, PlacesWithNothingDoNoHarm) {
    const auto scene = unwrap(light::makeScene("yard"));
    const light::View view{{}, {160, 128}, 16};
    const vec2u size = view.extent();
    const u32 edge = size.y / 2;
    const auto lit = [&](bool empty) {
        auto in = light::renderInputs(scene, view);
        for (u32 i = 0; empty && i < size.x * edge; ++i) {
            const vec2u pixel{i % size.x, i / size.x};
            in.depth[pixel] = inf<f32>();
            in.ground[pixel] = inf<f32>();
            in.source[pixel] = vec3f{0.0F};
            in.emission[pixel] = vec3f{0.0F};
            in.media[pixel] = {};
        }
        const light::CardInputs inputs{in, scene};
        EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
        const RadianceCascades cascades;
        GraphCache cache;
        Pixels light;
        const auto point = runGraph(cache, [&](Graph& g) { light = {g, cascades.draw(g, inputs.import(g)).value().light}; });
        return light.read(point);
    };
    const auto whole = lit(false);
    const auto half = lit(true);
    const u32 guard = view.guard();
    Apart far_away{"light far away from what is missing"};
    for (u32 y = guard; y < size.y - guard; ++y) {
        for (u32 x = guard; x < size.x - guard; ++x) {
            const usize n = (as<usize>(y) * size.x) + x;
            const f32 light = light::brightness(vec3f{half[n]});
            ASSERT_TRUE(light >= 0.0F && light < 100.0F) << light << " at " << x << ", " << y;
            ASSERT_EQ(light > 0.0F, y >= edge) << x << ", " << y;
            if (y > size.y - guard - 12) {
                far_away.add(light, light::brightness(vec3f{whole[n]}), 0.25F * light::brightness(vec3f{whole[n]}), at({x, y}));
            }
        }
    }
    far_away.expect(0.1F);
}
