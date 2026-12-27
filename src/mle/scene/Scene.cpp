#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>

#include "mle/assets/Assets.h"
#include "mle/core/CVar.h"
#include "mle/core/Logger.h"
#include "mle/game/GameClock.h"
#include "mle/gpu/Gpu.h"
#include "mle/render/FramePacket.h"
#include "mle/utils/Hash.h"

namespace mle {
namespace {
CVar<GiQuality> indirect_setting_{"gfx.indirect_light",
                                  GiQuality::MEDIUM,
                                  "Light that things send to each other: LOW, MEDIUM, HIGH or ULTRA. OFF: it is the same everywhere",
                                  {.saved = true}};

constexpr auto* VERT = "mle/shaders/scene.vert";

/// For unpackUnorm4x8() of a shader
u32 packColor(const Color& color) {
    const vec4u c{glm::round(glm::clamp(vec4f{color}, 0.0F, 1.0F) * 255.0F)};
    return c.r | (c.g << 8U) | (c.b << 16U) | (c.a << 24U);
}
/// What is not finite counts as 0.
u32 packFlash(const vec4f& flash) {
    return packColor(Color{glm::mix(flash, vec4f{0.0F}, glm::isnan(flash) || glm::isinf(flash))});
}
/// So far below the surface of a mirror things are still drawn, or there would be a line between them and their image. What is not higher than that above it
/// is not drawn at all, like the water itself.
constexpr f32 WATER_LINE = 0.02F;
bool isBelow(const AABB& box, const ViewData& view) {
    return box.max().z <= view.lowest + (2.0F * WATER_LINE);
}
}  // namespace

void GroundMotion::next(const ViewData& view, f32 ground) {
    const vec3f forward = -vec3f{view.view_inv[2]};
    const f32 distance = (ground - view.eye.z) / forward.z;
    if (!(distance > 0.0F) || !std::isfinite(distance)) {
        middle_.reset();
        return;
    }
    if (middle_) {
        const vec4f p = view.view_proj * vec4f{*middle_, 1.0F};
        const vec2f pixels = vec2f{p} / p.w * 0.5F * view.size;
        // After a jump nobody sees the old place any more, and very large numbers would stay in the sum for ever.
        if (p.w > 0.0F && glm::all(glm::lessThan(glm::abs(pixels), view.size))) {
            moved_ += pixels;
        }
    }
    distance_ = distance;
    middle_ = view.eye + (forward * distance);
}

Scene::Shaders::Shaders(const std::string& frag) {
    using enum MaterialLook::Alpha;
    for (const auto alpha : {OPAQUE, MASK, BLEND}) {
        for (const bool two_sides : {false, true}) {
            const auto cull = two_sides ? Cull::NONE : Cull::BACK;
            const auto constants = [&](u32 kind) { return ShaderConstants{{"KIND", kind}, {"ALPHA", std::to_underlying(alpha)}}; };
            const auto add = [&](Each& to, const GraphicsCI& ci) { to.at(std::to_underlying(alpha)).at(two_sides ? 1 : 0) = Pipelines::i().add<ScenePC>(ci); };
            add(clear, {.name = "Scene.Clear",
                        .vert = VERT,
                        .frag = frag,
                        .constants = constants(SURFACE_CLEAR),
                        .colors = {DirectLight::LIT},
                        .blend = Blend::PREMULTIPLIED,
                        .depth = GBuffer::DEPTH,
                        .depth_write = false,
                        .cull = cull});
            if (alpha == BLEND) {
                continue;  // Such a material is never solid.
            }
            add(solid, {.name = "Scene.Surface",
                        .vert = VERT,
                        .frag = frag,
                        .constants = constants(SURFACE_SOLID),
                        .colors = GBuffer::colors(),
                        .depth = GBuffer::DEPTH,
                        .cull = cull});
            const bool holes = alpha == MASK;
            const auto only_depth = holes ? constants(SURFACE_DEPTH) : ShaderConstants{};
            add(shadow, {.name = "Scene.Shadow", .vert = VERT, .frag = holes ? frag : "", .constants = only_depth, .depth = Fmt::D32F, .depth_clamp = true});
            add(depth, {.name = "Scene.Depth", .vert = VERT, .frag = holes ? frag : "", .constants = only_depth, .depth = GBuffer::DEPTH, .cull = cull});
            add(front, {.name = "Scene.Front",
                        .vert = VERT,
                        .frag = frag,
                        .constants = constants(SURFACE_DEPTH),
                        .colors = {DirectLight::LIT},
                        .color_write = false,
                        .depth = GBuffer::DEPTH,
                        .cull = cull});
        }
    }
}

const Material& Scene::Shape::material(const cook::MeshInfo::Submesh& submesh) const {
    return live != nullptr ? *live->material().get() : model->material(submesh.material);
}

bool Scene::Shape::isClear(const cook::MeshInfo::Submesh& submesh) const {
    return material(submesh).look().alpha == MaterialLook::Alpha::BLEND;
}

void Scene::prepare(const Shape& shape) {
    for (const auto& submesh : shape.geometry().mesh->submeshes) {
        const auto& surface = shape.material(submesh).look().surface;
        if (surface && !others_.contains(surface->shader)) {
            others_.emplace(surface->shader, Shaders{surface->shader});
        }
    }
}

const GraphicsPipeline<ScenePC>* Scene::pipeline(const MaterialLook& look, Shaders::Each Shaders::* kind) {
    const auto find = [&](const Shaders& all) { return &(all.*kind).at(std::to_underlying(look.alpha)).at(look.both_sides ? 1 : 0); };
    if (const auto own = look.surface ? others_.find(look.surface->shader) : others_.end(); own != others_.end()) {
        const auto* const ret = find(own->second);
        if (ret->ready()) {
            return ret;
        }
        if (look.alpha == MaterialLook::Alpha::BLEND && ret->compiling()) {
            return nullptr;
        }
    }
    return find(standard_);
}

GiQuality Scene::wantedQuality() {
    return indirect_setting_.get();
}

void Scene::pose(const SceneModel& one, const Model& model, f32 alpha, f32 last, Thing& thing) {
    const auto& info = *model.skeleton();
    // From each joint to the model, and those numbers for the card
    const auto at = [&](f32 when, std::vector<mat4f>& all) -> SceneJointPtr {
        const auto& joints = info.joints;
        pose_.resize(joints.size());
        one.anim.sample(when, info, pose_);
        one.over.sampleOver(when, info, one.over_from, pose_);
        const usize first = all.size();
        for (usize i = 0; i < joints.size(); ++i) {
            all.push_back((joints[i].parent == cook::NONE ? mat4f{1.0F} : all[first + joints[i].parent]) * pose_[i].matrix());
        }
        if (model.geometry().skin == 0) {
            return 0;
        }
        thing.box = AABB::empty();
        const auto memory = Gpu::i().frame().alloc<SceneJoint>(joints.size());
        for (usize i = 0; i < joints.size(); ++i) {
            const auto& bind = model.inverseBind()[i];
            const mat4f joint = all[first + i] * glm::transpose(mat4f{bind[0], bind[1], bind[2], vec4f{0, 0, 0, 1}});
            thing.box.expand(model.geometry().mesh->unposed.transformed(joint));  // With several joints, a vertex is somewhere between them.
            const mat4f rows = glm::transpose(joint);
            memory.cpu[i] = {.x = rows[0], .y = rows[1], .z = rows[2]};
        }
        return memory.gpu;
    };
    if (last != alpha) {
        thing.last_joints = at(last, last_joints_);
    }
    thing.joints = at(alpha, joints_);  // After the other one, so the box is that of now.
    if (last == alpha) {
        thing.last_joints = thing.joints;
        last_joints_.insert(last_joints_.end(), joints_.end() - as<isize>(info.joints.size()), joints_.end());
    }
}

mat4f Scene::inHand(u32 held_by, u32 joint) const {
    const Holder& by = holders_[held_by];
    return by.to_world * (joint < by.joints ? joints_[by.first_joint + joint] : mat4f{1.0F});
}

mat4f Scene::wasInHand(u32 held_by, u32 joint) const {
    const Holder& by = holders_[held_by];
    return by.last_to_world * (joint < by.joints ? last_joints_[by.first_joint + joint] : mat4f{1.0F});
}

void Scene::collect(const SceneView& scene, f32 alpha, f32 last) {
    things_.clear();
    batches_.clear();
    joints_.clear();
    last_joints_.clear();
    holders_.clear();
    for (const auto& one : scene.models) {
        const Shape shape{.model = one.live ? nullptr : one.model.get(), .live = one.live.get()};
        prepare(shape);
        Thing thing{.shape = shape,
                    .to_world = one.place.at(alpha).matrix(),
                    .box = shape.live != nullptr ? shape.live->bounds() : shape.model->bounds(),
                    .last_to_world = one.place.at(last).matrix(),
                    .occluder = one.is_lamp ? OCCLUDER_NONE : one.occluder,
                    .is_ground = one.is_ground,
                    .is_lamp = one.is_lamp,
                    .holds_lamp = one.holds_lamp,
                    .only_shadow = one.only_shadow,
                    .opacity = std::isfinite(one.opacity) ? std::clamp(one.opacity, 0.0F, 1.0F) : 1.0F,
                    .order = one.order};
        std::ranges::transform(one.colors, thing.colors.begin(), packColor);
        thing.flash = packFlash(one.flash);
        if (one.held_by < holders_.size()) {
            thing.to_world = inHand(one.held_by, one.joint) * thing.to_world;
            thing.last_to_world = wasInHand(one.held_by, one.joint) * thing.last_to_world;
        } else if (one.held_by != NO_INDEX) {
            MLE_E_EVERY(10s, "{} is held by the model {}, which does not come before it", one.live ? one.live->name() : one.model.name(), one.held_by);
            thing.to_world = mat4f{std::numeric_limits<f32>::quiet_NaN()};  // It is left out, and so is what it holds.
        }
        const usize first = joints_.size();
        if (shape.model != nullptr && shape.model->skeleton() != nullptr) {
            pose(one, *shape.model, alpha, last, thing);
        }
        holders_.push_back({.to_world = thing.to_world, .last_to_world = thing.last_to_world, .first_joint = first, .joints = joints_.size() - first});
        thing.box = thing.box.transformed(thing.to_world);
        const vec3f size = thing.box.size();
        if (std::isfinite(size.x + size.y + size.z)) {
            things_.push_back(thing);
        }
    }
    lamps_ = scene.lamps;
    for (const HeldLamp& one : scene.held_lamps) {
        if (one.held_by < holders_.size()) {
            lamps_.push_back(one.lamp);
            lamps_.back().pos = vec3f{inHand(one.held_by, one.joint) * vec4f{one.lamp.pos, 1.0F}};
        }
    }
    std::ranges::sort(things_, {}, [](const Thing& thing) { return std::tuple{!thing.is_ground, thing.shape}; });
    compare();
}

void Scene::compare() {
    std::swap(stood_, stands_);
    stands_.clear();
    for (Thing& thing : things_) {
        if (thing.joints == 0) {
            const u64 place = hash64({rAs<const u8*>(&thing.to_world), sizeof(thing.to_world)}, thing.shape.geometry().number);
            thing.moves = !std::ranges::binary_search(stood_, place);
            stands_.push_back(place);
        }
    }
    std::ranges::sort(stands_);
}

void Scene::find(std::span<const Thing> things, const mat4f& view_proj) {
    seen_.clear();
    const Frustum frustum{view_proj};
    for (const Thing& thing : things) {
        if (thing.opacity == 1.0F && frustum.intersects(thing.box)) {
            seen_.push_back(&thing);
        }
    }
}

Scene::Batches Scene::batches() {
    Batches ret{.first = batches_.size()};
    if (seen_.empty()) {
        return ret;
    }
    const auto memory = Gpu::i().frame().alloc<SceneInstance>(seen_.size());
    ret.instances = memory.gpu;
    u32 count = 0;
    for (const Thing* thing : seen_) {
        if (ret.count == 0 || batches_.back().shape != thing->shape) {
            batches_.push_back({.shape = thing->shape, .first = count});
            ++ret.count;
        }
        memory.cpu[count++] = toInstance(*thing);
        ++batches_.back().count;
    }
    return ret;
}

u64 Scene::contentsOf(const Thing& thing) {
    if (thing.joints != 0) {
        return LampShadows::ALWAYS;
    }
    u64 ret = 0;
    const auto add = [&ret]<typename T>(const T& value) {
        static_assert(std::has_unique_object_representations_v<T> || std::is_same_v<T, mat4f> || std::is_same_v<T, MaterialData>);
        ret = hash64({rAs<const u8*>(&value), sizeof(T)}, ret);
    };
    const Geometry& geometry = thing.shape.geometry();
    add(thing.to_world * geometry.to_model);
    add(geometry.number);
    for (const auto& submesh : geometry.mesh->submeshes) {
        const Material& material = thing.shape.material(submesh);
        add(material.look().alpha);
        if (material.look().alpha == MaterialLook::Alpha::MASK) {  // The holes
            if (material.look().surface) {
                return LampShadows::ALWAYS;  // They can be somewhere else in each picture.
            }
            add(material.data());
        }
    }
    return std::max(ret, LampShadows::ALWAYS + 1);
}

u64 Scene::contents() const {
    u64 ret = LampShadows::ALWAYS + 1;
    for (const Thing* thing : seen_) {
        if (thing->contents == LampShadows::ALWAYS) {
            return LampShadows::ALWAYS;
        }
        ret += thing->contents;  // Their order says nothing.
    }
    return ret;
}

void Scene::drawLampShadows(Graph& g, const ViewData& view, f32 dt) {
    lamp_shadows_.begin(g, lamps_, view, dt);
    const LampShadows::Side* before = nullptr;
    for (const auto& side : lamp_shadows_.sides()) {
        if (before == nullptr || before->layer / LampShadows::SIDES != side.layer / LampShadows::SIDES) {
            near_.clear();
            const Sphere reach{side.lamp.pos, side.lamp.reach};
            const Sphere glowing{side.lamp.pos, side.lamp.size};
            for (Thing& thing : things_) {
                const bool holds_it = thing.holds_lamp && thing.box.intersects(glowing);
                if (thing.opacity == 1.0F && !thing.is_lamp && !holds_it && thing.box.intersects(reach)) {
                    near_.push_back(&thing);
                    if (thing.contents == LampShadows::ALWAYS) {
                        thing.contents = contentsOf(thing);
                    }
                }
            }
        }
        before = &side;
        seen_.clear();
        const Frustum frustum{side.view_proj};
        std::ranges::copy_if(near_, std::back_inserter(seen_), [&](const Thing* thing) { return frustum.intersects(thing->box); });
        if (!lamp_shadows_.change(side, contents())) {
            continue;
        }
        ViewData lamp = view;  // Like for the sun
        lamp.view_proj = side.view_proj;
        g.graphics("Scene.LampShadow", side.layer).depth(side.map, Clear{}).run([this, lamp, batches = batches()](Pass& p) {
            p.view(lamp);
            draw(p, batches, &Shaders::shadow);
        });
    }
}

SceneInstance Scene::toInstance(const Thing& thing) {
    const mat4f rows = glm::transpose(thing.to_world * thing.shape.geometry().to_model);
    const mat4f last = glm::transpose(thing.last_to_world * thing.shape.geometry().to_model);
    return {.x = rows[0],
            .y = rows[1],
            .z = rows[2],
            .occluder = thing.occluder,
            .has_joints = thing.joints != 0 ? 1U : 0U,
            .joints = thing.joints,
            .colors = {thing.colors[0], thing.colors[1], thing.colors[2], thing.colors[3]},
            .opacity = thing.opacity,
            .glow = thing.is_lamp ? 0.0F : 1.0F,
            .moves = thing.moves ? 1.0F : 0.0F,
            .flash = thing.flash,
            .last_x = last[0],
            .last_y = last[1],
            .last_z = last[2],
            .last_joints = thing.last_joints};
}

void Scene::collect(const ParticlesView& particles, const ViewData& view, f32 alpha) {
    particles_.clear();
    const Frustum seen{view.view_proj};
    const vec3f right{view.view_inv[0]};
    const vec3f up{view.view_inv[1]};
    const vec3f forward = -vec3f{view.view_inv[2]};
    for (const Particle& one : particles.alive) {
        const f32 age = one.age - ((1.0F - alpha) * particles.dt);
        const EffectPart& part = *one.part;
        const bool is_loading = part.picture && !part.picture.ready();
        if (age < 0.0F || age >= one.life || is_loading) {
            continue;
        }
        const f32 way = age / one.life;
        const auto [pos, vel] = one.at(age);
        const f32 half = 0.5F * one.size * glm::mix(part.size.x, part.size.y, way);
        const f32 opacity = glm::mix(part.opacity.x, part.opacity.y, way) * glm::mix(part.color.from.a, part.color.to.a, way);
        const vec3f flat = vel - (forward * glm::dot(vel, forward));  // As the camera sees it
        const f32 speed = glm::length(flat);
        const f32 longer = part.stretch > 0.0F && speed > 1e-4F ? 0.5F * part.stretch * speed : 0.0F;
        const f32 reach = 1.5F * (half + longer);
        if (!(half > 0.0F && opacity > 0.0F) || pos.z < view.lowest || !seen.intersects(AABB{pos - reach, pos + reach})) {
            continue;
        }
        const f32 turn = one.turn + (one.spin * age);
        vec3f top = (up * std::cos(turn)) + (right * std::sin(turn));
        if (longer > 0.0F) {
            top = flat / speed;
        }
        const vec3f color = glm::mix(vec3f{part.color.from}, vec3f{part.color.to}, way) * one.color * part.glow;
        const u32 frame = std::min(as<u32>(way * as<f32>(part.frames)), part.frames - 1);
        const bool has_picture = as<bool>(part.picture);
        particles_.push_back({.color = {color, opacity},
                              .pos = pos,
                              .cover = part.cover,
                              .right = glm::cross(forward, top) * half,
                              .lit = part.lit,
                              .up = top * (half + longer),
                              .soft = std::max(half, 0.01F),
                              .picture = has_picture ? part.picture->tex() : 0,
                              .frame = as<f32>(frame) / as<f32>(part.frames),
                              .frame_width = 1.0F / as<f32>(part.frames),
                              .is_premultiplied = has_picture && part.picture->info().premultiplied ? 1U : 0U});
    }
}

Scene::ClearMemory Scene::collectClear(const ViewData& view) {
    clear_parts_.clear();
    ClearMemory ret{.first = clear_draws_.size()};
    const Frustum seen{view.view_proj};
    const vec3f forward = -vec3f{view.view_inv[2]};
    for (const Thing& thing : things_) {
        const auto& submeshes = thing.shape.geometry().mesh->submeshes;
        const auto add = [&](u32 submesh) {
            clear_parts_.push_back({.thing = &thing, .submesh = submesh, .distance = glm::dot(thing.box.center() - view.eye, forward)});
        };
        if (thing.opacity == 0.0F || thing.only_shadow || isBelow(thing.box, view) || !seen.intersects(thing.box)) {
            continue;
        }
        if (thing.opacity < 1.0F) {
            add(NO_INDEX);
            continue;
        }
        for (u32 i = 0; i < submeshes.size(); ++i) {
            if (thing.shape.isClear(submeshes[i])) {
                add(i);
            }
        }
    }
    for (u32 i = 0; i < particles_.size(); ++i) {
        clear_parts_.push_back({.submesh = i, .distance = glm::dot(particles_[i].pos - view.eye, forward)});
    }
    if (clear_parts_.empty()) {
        return ret;
    }
    std::ranges::sort(clear_parts_, {}, [](const ClearPart& part) {
        return std::tuple{part.thing == nullptr ? 0 : part.thing->order, -part.distance, part.thing, part.submesh};
    });
    const auto things = Gpu::i().frame().alloc<SceneInstance>(clear_parts_.size() - particles_.size() + 1);
    const auto particles = Gpu::i().frame().alloc<ParticleData>(particles_.size() + 1);
    u32 thing_count = 0;
    u32 particle_count = 0;
    for (const ClearPart& part : clear_parts_) {
        const bool is_particle = part.thing == nullptr;
        const ClearDraw one{.shape = is_particle ? std::nullopt : std::optional{part.thing->shape},
                            .submesh = is_particle ? 0 : part.submesh,
                            .first = is_particle ? particle_count : thing_count,
                            .count = 1};
        if (is_particle) {
            particles.cpu[particle_count++] = particles_[part.submesh];
        } else {
            things.cpu[thing_count++] = toInstance(*part.thing);
        }
        const bool is_like_the_last =
            clear_draws_.size() > ret.first && one.submesh != NO_INDEX && clear_draws_.back().shape == one.shape && clear_draws_.back().submesh == one.submesh;
        if (is_like_the_last) {
            ++clear_draws_.back().count;
        } else {
            clear_draws_.push_back(one);
        }
    }
    ret.things = things.gpu;
    ret.particles = particles.gpu;
    ret.count = clear_draws_.size() - ret.first;
    return ret;
}

void Scene::draw(Pass& p, SceneInstancePtr instances, const Shape& shape, const cook::MeshInfo::Submesh& submesh, u32 first, u32 count,
                 Shaders::Each Shaders::* kind) {
    const Geometry& geometry = shape.geometry();
    const Material& material = shape.material(submesh);
    const auto* const pipeline = this->pipeline(material.look(), kind);
    if (pipeline == nullptr) {
        return;
    }
    p.indices(geometry.indices, 0, vk::IndexType::eUint16);
    p.bind(*pipeline, {.instances = instances,
                       .positions = geometry.positions,
                       .attributes = geometry.attributes,
                       .skin = geometry.skin,
                       .materials = Assets::i().materials(),
                       .material = material.index(),
                       .pad = 0});
    const auto& lod = submesh.lods.front();
    p.drawIndexed(lod.indices, count, geometry.first_index + lod.first_index, as<i32>(submesh.first_vertex), first);
}

void Scene::draw(Pass& p, const Batches& batches, Shaders::Each Shaders::* kind) {
    for (const Batch& batch : std::span{batches_}.subspan(batches.first, batches.count)) {
        for (const auto& submesh : batch.shape.geometry().mesh->submeshes) {
            if (!batch.shape.isClear(submesh)) {
                draw(p, batches.instances, batch.shape, submesh, batch.first, batch.count, kind);
            }
        }
    }
}

void Scene::draw(Pass& p, SceneInstancePtr instances, const ClearDraw& one, Shaders::Each Shaders::* kind) {
    if (!one.shape) {
        return;
    }
    const Shape& shape = *one.shape;
    const auto& submeshes = shape.geometry().mesh->submeshes;
    if (one.submesh != NO_INDEX) {
        draw(p, instances, shape, submeshes[one.submesh], one.first, one.count, kind);
        return;
    }
    for (const bool clear : {false, true}) {  // First the walls, and then their windows
        for (const auto& submesh : submeshes) {
            if (shape.isClear(submesh) == clear && (!clear || kind != &Shaders::front)) {
                draw(p, instances, shape, submesh, one.first, one.count, kind);
            }
        }
    }
}

Scene::Out Scene::draw(Graph& g, const SceneView& scene, f32 alpha, vec2u size, f64 time, Clock::time_point at) {
    // After a long break nothing has to be made up for.
    const auto since = std::clamp<std::chrono::duration<f32>>(at - std::exchange(drawn_at_, at), 0s, 100ms);
    const f32 dt = at != Clock::time_point{} ? since.count() : GameClock::STEP_SECONDS;
    constexpr u32 GUARD = 16;  // In texels of the cascades. So far outside of the picture something still gives light and is in its way.
    if (const auto wanted = wantedQuality(); std::exchange(quality_, wanted) != wanted) {
        cascades_.setQuality(wanted);
    }
    const bool has_cascades = quality_ != GiQuality::OFF && cascades::isPossible(size);
    Out out;
    out.view = viewData(scene.camera.at(alpha), {.visible = size,
                                                 .guard = has_cascades ? GUARD * cascades::Layout::texelFor(size) : 0,
                                                 .exposure = scene.exposure,
                                                 .time = as<f32>(time),
                                                 .fog = scene.fog});
    ground_.next(out.view, scene.ground);
    out.view.last_view_proj = std::exchange(last_still_, out.view.view_proj).value_or(out.view.view_proj);
    out.still = out.view;
    out.dt = dt;
    out.has_taa = Finish::hasTaa();
    const auto steps = as<f32>((time - std::exchange(last_time_, time)) * as<f64>(GameClock::STEPS_PER_SECOND));
    if (out.has_taa) {
        // On a fast screen, a packet is drawn more than once. Only the first time counts for Finish::taa(), and each of those looks at another place.
        number_ += dt > 0.0F ? 1 : 0;
        out.view = Finish::shaken(out.view, number_);
    }
    const auto last_view_proj = std::exchange(last_view_proj_, out.view.view_proj);
    // After a jump of the time nothing has moved, and without TAA nobody asks how far.
    collect(scene, alpha, out.has_taa && steps > 0.0F && steps < 10.0F ? alpha - steps : alpha);
    const auto first_thing = std::ranges::find(things_, false, &Thing::is_ground);
    const std::span ground{things_.begin(), first_thing};
    const std::span others{first_thing, things_.end()};

    out.gbuffer = GBuffer{g, out.view};
    out.ground_depth = g.image("GroundDepth", {.format = GBuffer::DEPTH, .extent = out.gbuffer.depth.extent()});
    const auto surfaces = [&](Literal name, std::span<const Thing> things, const GraphLoad& load) {
        auto pass = g.graphics(name);
        out.gbuffer.draw(pass, load);
        find(things, out.view.view_proj);
        std::erase_if(seen_, [](const Thing* thing) { return thing->only_shadow; });
        pass.run([this, view = out.view, batches = batches()](Pass& p) {
            p.view(view);
            draw(p, batches, &Shaders::solid);
        });
    };
    surfaces("Scene.Ground", ground, Clear{});
    g.copy(out.gbuffer.depth, out.ground_depth);
    marks_.collect(scene.marks, alpha);
    glows_.clear();
    std::ranges::transform(scene.glows, std::back_inserter(glows_), [alpha](const auto& glow) { return glow.at(alpha); });
    marks_.paint(g, out.view, out.gbuffer, out.ground_depth);
    surfaces("Scene.Things", others, Keep{});

    std::optional<SunShadow> shadow;
    if (scene.day.sun_power > 0.0F) {
        shadow.emplace(g, out.still, SunShadow::CI{.sun_dir = scene.day.sun_dir, .heights = scene.heights});
        ViewData sun = out.view;  // Surfaces of a game have the same holes there, also when these depend on the camera.
        sun.view_proj = shadow->view_proj;
        find(things_, sun.view_proj);
        std::erase_if(seen_, [](const Thing* thing) { return thing->is_lamp; });
        g.graphics("Scene.Shadow").depth(shadow->map, Clear{}).run([this, sun, batches = batches()](Pass& p) {
            p.view(sun);
            draw(p, batches, &Shaders::shadow);
        });
    }
    drawLampShadows(g, out.view, dt);
    DirectLight::In direct{.gbuffer = out.gbuffer,
                           .view = out.view,
                           .day = scene.day,
                           .lamps = lamps_,
                           .shadow = shadow,
                           .lamp_shadows = &lamp_shadows_,
                           .source = has_cascades,
                           .ambient = false};
    const auto light = direct_.draw(g, direct);
    out.lights = light.lights;
    out.lit = light.lit;

    std::optional<GraphImage> indirect;
    std::optional<LightAround> floating;
    if (light.source) {
        const auto cascades = cascades_.draw(g, {.view = out.view,
                                                 .distance = ground_.distance(),
                                                 .ground_moved = ground_.moved(),
                                                 .sun_dir = SunShadow::direction(scene.day.sun_dir),
                                                 .sky = safeLight(scene.day.sky_color, scene.day.sky_power),
                                                 .far_ground = safeLight(scene.day.ground_color, scene.day.ground_power),
                                                 .lights = scene.lights,
                                                 .glows = glows_,
                                                 .depth = out.gbuffer.depth,
                                                 .ground_depth = out.ground_depth,
                                                 .normal = out.gbuffer.normal,
                                                 .emission = out.gbuffer.emission,
                                                 .extra = out.gbuffer.extra,
                                                 .source = *light.source,
                                                 .last_view_proj = last_view_proj,
                                                 .dt = dt});
        if (cascades) {
            indirect = cascades->light;
            floating = cascades->aroundFloating();
            out.lights.setAround(*floating);
            direct.around = cascades->around();
        }
    }
    auto pass = g.graphics("Indirect").color(out.lit, Keep{});
    out.gbuffer.sample(pass);
    out.lights.sample(pass);
    if (indirect) {
        pass.sample(*indirect);
    }
    pass.run([this, out, indirect](Pass& p) {
        ViewData view = out.lights.view(p);
        view.gbuffer = out.gbuffer.ids(p);
        p.view(view);
        p.bind(indirect_, {.light = indirect ? p.tex(*indirect) : 0});
        p.draw(3);
    });
    if (last_view_proj && !out.has_taa) {
        out.lit = finish_.steady(g, {.view = out.view, .gbuffer = out.gbuffer, .lit = out.lit, .dt = dt});
    }
    if (const auto air = fog_light_.draw(g, {.lights = out.lights, .ground = scene.ground, .time = as<f32>(time)})) {
        out.lights.setAir(*air);
    }
    clear_draws_.clear();
    out.mirror = drawMirror(g, scene, alpha, out, direct, floating);
    collect(scene.particles, out.view, alpha);  // For drawAir()
    return out;
}

std::optional<Scene::InWater> Scene::drawMirror(Graph& g, const SceneView& scene, f32 alpha, const Out& out, const DirectLight::In& light,
                                                std::optional<LightAround> floating) {
    if (!scene.mirror) {
        return {};
    }
    const Camera camera = scene.camera.at(alpha);
    const f32 height = scene.mirror->place.max().z;
    const vec2f size = glm::round(out.view.visible * std::min(scene.mirror->scale, 1.0F));
    const bool is_seen = camera.pos.z > height && Frustum{out.view.view_proj}.intersects(scene.mirror->place);
    if (!is_seen || !(size.x >= 1.0F && size.y >= 1.0F)) {
        return {};
    }
    // Waves at the edge of the picture show something that is a bit outside.
    ViewData view = viewData(camera.mirrored(height), {.visible = size, .guard = as<u32>(size.y) / 16, .exposure = out.view.exposure, .time = out.view.time});
    view.lowest = height - WATER_LINE;
    const GBuffer gbuffer{g, view};
    auto pass = g.graphics("Mirror.Things");
    gbuffer.draw(pass, Clear{});
    find(things_, view.view_proj);
    std::erase_if(seen_, [&](const Thing* thing) { return thing->only_shadow || isBelow(thing->box, view); });
    pass.run([this, view, batches = batches()](Pass& p) {
        p.view(view);
        draw(p, batches, &Shaders::solid);
    });
    auto around = light.around;
    if (around) {
        around->view_proj = out.view.view_proj;
    }
    auto lit = direct_.draw(g, {.gbuffer = gbuffer,
                                .view = view,
                                .day = light.day,
                                .lamps = light.lamps,
                                .shadow = light.shadow,
                                .lamp_shadows = light.lamp_shadows,
                                .around = around});
    if (floating) {
        floating->view_proj = out.view.view_proj;
        lit.lights.setAround(*floating);
    }
    collect(scene.particles, view, alpha);
    drawClear(g, lit.lights, gbuffer.depth, lit.lit, {});
    return InWater{.view_proj = view.view_proj, .lit = lit.lit, .depth = gbuffer.depth};
}

void Scene::drawAir(Graph& g, Out& out) {
    finish_.fog(g, out.lights, out.gbuffer.depth, out.lit);
    drawClear(g, out.lights, out.gbuffer.depth, out.lit, out.mirror);
    if (out.has_taa) {
        out.lit = finish_.taa(g, {.view = out.view, .gbuffer = out.gbuffer, .lit = out.lit, .dt = out.dt});
    }
}

Scene::StillDepth Scene::stillDepth(Graph& g, Out& out) {
    if (out.still_depth) {
        return *out.still_depth;
    }
    if (!out.has_taa) {
        return out.still_depth.emplace(StillDepth{.all = out.gbuffer.depth, .ground = out.ground_depth});
    }
    const auto image = [&](Literal name) { return g.image(name, {.format = GBuffer::DEPTH, .extent = out.gbuffer.depth.extent()}); };
    const StillDepth ret{.all = image("StillDepth"), .ground = image("StillGround")};
    const auto add = [&](Literal name, std::span<const Thing> things, const GraphLoad& load) {
        find(things, out.still.view_proj);
        std::erase_if(seen_, [](const Thing* thing) { return thing->only_shadow; });
        g.graphics(name).depth(ret.all, load).run([this, view = out.still, batches = batches()](Pass& p) {
            p.view(view);
            draw(p, batches, &Shaders::depth);
        });
    };
    const auto first_thing = std::ranges::find(things_, false, &Thing::is_ground);
    add("Scene.StillGround", {things_.begin(), first_thing}, Clear{});
    g.copy(ret.all, ret.ground);
    add("Scene.StillThings", {first_thing, things_.end()}, Keep{});
    return out.still_depth.emplace(ret);
}

void Scene::drawWarnings(Graph& g, Out& out, const GraphImage& picture) {
    if (marks_.warnings() > 0) {
        const auto depth = stillDepth(g, out);
        marks_.warn(g, out.still, depth.all, depth.ground, picture);
    }
}

void Scene::drawClear(Graph& g, const Lights& lights, const GraphImage& solid, const GraphImage& lit, const std::optional<InWater>& mirror) {
    const auto memory = collectClear(lights.view());
    if (memory.count == 0) {
        return;
    }
    const auto draws = std::span{clear_draws_}.subspan(memory.first, memory.count);
    // A whole thing that is see-through hides its own inner sides, and for that it has to write its depth. Nobody else may see that.
    const bool has_whole = std::ranges::contains(draws, NO_INDEX, &ClearDraw::submesh);
    GraphImage depth = solid;
    if (has_whole) {
        depth = g.image("ClearDepth", {.format = GBuffer::DEPTH, .extent = depth.extent()});
        g.copy(solid, depth);
    }
    auto pass = g.graphics("Scene.Clear").color(lit, Keep{});
    if (has_whole) {
        pass.depth(depth, Keep{}).sample(solid);
    } else {
        pass.depthRead(depth);
    }
    lights.sample(pass);
    if (mirror) {
        pass.sample(mirror->lit).sample(mirror->depth);
    }
    pass.run([this, lights, solid, memory, mirror](Pass& p) {
        ViewData view = lights.view(p);
        if (mirror) {
            view.mirror = {.view_proj = mirror->view_proj, .picture = p.tex(mirror->lit), .depth = p.tex(mirror->depth)};
        }
        p.view(view);
        for (const ClearDraw& one : std::span{clear_draws_}.subspan(memory.first, memory.count)) {
            if (!one.shape) {
                p.bind(particle_, {.particles = memory.particles, .depth = p.tex(solid), .pad = 0});
                p.draw(6, one.count, 0, one.first);
                continue;
            }
            if (one.submesh == NO_INDEX) {
                draw(p, memory.things, one, &Shaders::front);
            }
            draw(p, memory.things, one, &Shaders::clear);
        }
    });
}

void Scene::add(Graph& g, const FramePacket& packet, GraphImage target) {
    const auto* const scene = packet.find<SceneView>();
    if (scene == nullptr) {
        return;
    }
    const f64 steps = std::max(as<f64>(packet.time.step) - 1.0 + as<f64>(packet.alpha), 0.0);
    auto out = draw(g, *scene, packet.alpha, Finish::innerSize(target.extent()), steps / as<f64>(GameClock::STEPS_PER_SECOND), packet.time.at);
    drawAir(g, out);
    auto picture = finish_.develop(g, out.view, out.lit, scene->grading);
    drawWarnings(g, out, picture);
    picture = finish_.antialias(g, picture);
    picture = finish_.upscale(g, picture, target.extent());
    g.graphics("Scene.Picture").sample(picture).color(target, Keep{}).run([this, picture](Pass& p) {
        p.bind(picture_, {.picture = p.tex(picture)});
        p.draw(3);
    });
}
}  // namespace mle
