#include "Showcase.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <numbers>

#include "LoadingScreen.h"
#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"
#include "mle/client/Client.h"
#include "mle/core/Console.h"
#include "mle/core/Profiler.h"
#include "mle/lua/Sol.h"
#include "mle/lua/TableReader.h"
#include "mle/render/FramePacket.h"
#include "mle/render/Renderer.h"
#include "mle/utils/Enum.h"
#include "mle/utils/String.h"

namespace showcase {
namespace {
constexpr f32 PANEL_WIDTH = 576.0F;  // Of ui/panel.lua with its distance from the side, in units of the UI
constexpr f32 DARK = 0.35F;          // Seconds until the curtain of ui/curtain.lua is closed
constexpr f32 GLIDE = 1.2F;          // Seconds from one camera to the next
constexpr f32 PHOTO_SPEED = 5.0F;    // Meters per second
constexpr f32 PHOTO_LOOK = 0.004F;   // Radians for each pixel of the mouse
constexpr f32 PHOTO_TURN = 1.8F;     // Radians per second, with a pad

/// scene_1, scene_2, ... of input.lua
std::string keyOf(usize number) {
    return fmt::format("showcase.scene_{}", number + 1);
}
}  // namespace

Showcase::Showcase(std::shared_ptr<Journey> journey, SceneId id) :
    journey_(std::move(journey)),
    id_(id),
    effects_(Client::i().lua()),
    player_(effects_) {
    effects_.load({"dash", "embers"});
    std::ignore = readPlace();
}

bool Showcase::readPlace() {
    const auto table_r = Client::i().lua().require("scenes/" + toLower(enumName(id_)));
    if (!table_r) {
        return false;  // The log says why.
    }
    auto place_r = lua::read<Place>(*table_r);
    if (!place_r) {
        return false;
    }
    stage_.reset();  // It knows the place.
    place_ = std::move(*place_r);
    walls_ = place_.walls();
    obstacles_ = place_.obstacles();
    props_ = Props{place_, effects_};
    stage_ = makeStage(id_, place_, effects_);
    player_.carry(place_.carries.text.empty() ? ModelHnd{} : Assets::i().model(place_.carries.text));
    return true;
}

Result Showcase::load(Loading& loading) {
    if (!stage_) {
        return Result::LUA_ERROR;
    }
    std::vector<std::string> names = props_.assets();
    std::ranges::copy(journey_->pictures(), std::back_inserter(names));
    std::ranges::copy(stage_->assets(), std::back_inserter(names));
    std::ranges::copy(flying_.assets(), std::back_inserter(names));
    std::ranges::copy(player_.assets(), std::back_inserter(names));
    loading.wait(Assets::i().group(names));
    loading.wait(effects_.assets());
    return Result::OK;
}

Result Showcase::start() {
    if (const Result r = Input::i().load("input"); isError(r)) {
        return r;
    }
    keys_ = Input::i().pushContext("showcase");
    giveFunctions();
    journey_->begin(place_);
    next_.reset();
    const auto* const land = stage_->ground();
    player_.put(place_.start, place_.turns * std::numbers::pi_v<f32> / 2.0F, land != nullptr ? land->height(place_.start) : place_.heightAt(place_.start));
    moveCamera(0.0F);
    tellPanel();  // The menu reads it as soon as it is open.
    begin(journey_->mode);
    camera_.update(0.0F);
    tellPanel();
    hud_ = UI::i().open("ui/hud");
    panel_ = UI::i().open("ui/panel");
    curtain_ = UI::i().open("ui/curtain");
    return Result::OK;
}

void Showcase::giveFunctions() {
    auto& game = Client::i().getGameLayerTable();
    game.set_function("travel", [this](const std::string& name) {
        if (const auto id = enumFrom<SceneId>(name)) {
            travel(*id, Mode::PLAY);
        }
    });
    game.set_function("begin", [this](const std::string& name) {
        if (const auto mode = enumFrom<Mode>(name)) {
            wanted_ = mode;
        }
    });
    game.set_function("topic", [this](const std::string& name) {
        if (const auto topic = enumFrom<Topic>(name)) {
            choose(*topic);
        }
    });
    game.set_function("act", [this](const std::string& name) {
        if (const auto what = enumFrom<Act>(name)) {
            act(*what);
        }
    });
    game.set_function("panel", [this](bool is_open) {
        journey_->has_panel = is_open;
        until_tell_ = 0.0F;
    });
    game.set_function("reset", [this](const std::vector<std::string>& names) { journey_->reset(names); });
    game.set_function("rename", [this](const std::string& name) {
        journey_->player_name = name;
        until_tell_ = 0.0F;
    });
}

void Showcase::choose(Topic topic) {
    journey_->topic = topic;
    until_tell_ = 0.0F;
}

void Showcase::act(Act what) {
    switch (what) {
        case Act::SHAKE:
            camera_.shake();
            break;
        case Act::PUSH:
            camera_.push({1.5F, 0.0F});
            break;
        case Act::LIGHT:
        case Act::DARK:
            props_.lightAll(what == Act::LIGHT, player_.pos());
            break;
        case Act::TOAST:
            props_.toast();
            Audio::i().play("show.chime");
            break;
        case Act::BELL:
        case Act::FLASH:
        case Act::RESTORE:
        case Act::DUSK:
        case Act::DAWN:
        case Act::HEART:
        case Act::AGAIN:
            stage_->act(what, journey_->params);
            break;
    }
}

void Showcase::travel(SceneId next, Mode mode) {
    if (next_) {
        return;
    }
    journey_->mode = mode;
    if (next == id_) {
        has_opened_ = false;
        wanted_ = mode;
        return;
    }
    next_ = next;
    until_next_ = DARK;
    until_tell_ = 0.0F;
}

void Showcase::leave(f32 dt) {
    if (!next_ || until_next_ <= 0.0F) {
        return;
    }
    until_next_ -= dt;
    if (until_next_ <= 0.0F) {
        Client::i().open(std::make_unique<Showcase>(journey_, *next_), {.loading = std::make_unique<LoadingScreen>(*next_)});
    }
}

void Showcase::failed(const std::string& message) {
    MLE_E("{} cannot be shown: {}", next_ ? enumName(*next_) : "It", message);
    next_.reset();
    until_tell_ = 0.0F;
}

void Showcase::begin(Mode mode) {
    mode_ = mode;
    journey_->mode = mode;
    until_tell_ = 0.0F;
    menu_ = mode == Mode::MENU ? UI::i().open("ui/menu") : ui::ScreenHnd{};
    photo_keys_ = mode == Mode::PHOTO ? Input::i().pushContext("photo", input::Context::EXCLUSIVE) : input::ContextHnd{};
    Client::i().clock().resume();
    switch (mode) {
        case Mode::MENU:
            camera_.ride(place_.menu, GLIDE, false);
            break;
        case Mode::PLAY:
            if (std::exchange(has_opened_, true)) {
                camera_.follow(GLIDE);
            } else {
                camera_.ride(place_.opening, GLIDE, true);
            }
            break;
        case Mode::TOUR:
            camera_.ride(place_.tour, GLIDE, false);
            stage_->perform(journey_->params);
            break;
        case Mode::PHOTO:
            camera_.fly();
            break;
    }
}

void Showcase::moveCamera(f32 dt) {
    auto& camera = journey_->params.camera;
    vec2f focus = player_.pos();
    const vec2f window{glm::max(Renderer::i().window().size, 1U)};  // It has no size while it is an icon.
    // The panel covers the right side, so the player gets the middle of what is left.
    if (const auto* const panel = UI::i().view("panel"); panel != nullptr) {
        covered_ = PANEL_WIDTH * as<f32>(panel->pixels.x) / panel->size.x / window.y;
    }
    if (journey_->has_panel) {
        focus.x += covered_ * std::tan(glm::radians(camera.fov.get()) * 0.5F) * camera.distance.get();
    }
    const auto& cursor = Input::i().cursor();
    const bool looks = camera.look_ahead.get() > 0.0F && !cursor.over_ui;
    const auto* const land = stage_->ground();
    camera_.step(dt, {focus, land != nullptr ? player_.height() : 0.0F}, looks ? (cursor.pos / window * 2.0F) - 1.0F : vec2f{0.0F}, camera, land);
}

Hand Showcase::hand() const {
    auto& input = Input::i();
    if (!plays() || input.cursor().over_ui) {
        return {.plays = plays()};
    }
    const vec2f window{glm::max(Renderer::i().window().size, 1U)};
    return {.plays = true,
            .ray = camera_.camera().now.ray(input.cursor().pos, window),
            .pulls = input.action("showcase.pull").down,
            .digs = input.action("showcase.dig").down,
            .flattens = input.action("showcase.flat").down};
}

void Showcase::simulate(const Step& step) {
    auto& params = journey_->params;
    if (const f32 speed = params.sun.speed.get(); speed > 0.0F) {
        std::ignore = params.sun.hour.set(std::fmod(params.sun.hour.get() + (speed * step.dt), 24.0F));
    }
    auto& input = Input::i();
    vec2f way{0.0F};
    bool dashes = false;
    if (plays()) {
        way = input.action("showcase.move").axis;
        way /= std::max(glm::length(way), 1.0F);
        dashes = input.action("showcase.dash").pressed();
    }
    in_the_way_ = obstacles_;
    stage_->addObstacles(in_the_way_);
    player_.step(step.dt, way, dashes, {.place = place_, .land = stage_->ground(), .walls = walls_, .obstacles = in_the_way_});
    stage_->touch(hand());
    stage_->step(step.dt, player_.pos(), Player::RADIUS, params);
    if (const auto on = stage_->firesTurn()) {
        props_.lightAll(*on, player_.pos());
    }
    props_.step(step.dt, step.time, stage_->ground());
    flying_.step(step.dt, step.time, place_.middle, place_.reach, player_.pos(), params);
    effects_.step(step.dt);
    // Somebody who looks is not slower in a slow game.
    moveCamera(step.dt / params.camera.speed.get());
}

void Showcase::readKeys() {
    auto& input = Input::i();
    if (mode_ == Mode::PHOTO) {
        if (input.action("photo.back").pressed()) {
            wanted_ = Mode::PLAY;
        }
        if (input.action("photo.freeze").pressed()) {
            auto& clock = Client::i().clock();
            if (clock.stands()) {
                clock.resume();
            } else {
                clock.pause();
            }
        }
        return;
    }
    for (usize i = 0; i < SCENES.size(); ++i) {
        if (input.action(keyOf(i)).pressed()) {
            travel(SCENES.at(i), Mode::PLAY);
        }
    }
    if (input.action("showcase.menu").pressed()) {
        // Such an image covers the panel too, where it was chosen.
        if (auto* const image = Console::i().find("graph.show"); image != nullptr && image->toString() != "off") {
            image->reset();
        } else {
            wanted_ = Mode::MENU;
        }
    }
    if (input.action("showcase.photo").pressed()) {
        wanted_ = Mode::PHOTO;
    }
    if (input.action("showcase.panel").pressed()) {
        journey_->has_panel = !journey_->has_panel;
        until_tell_ = 0.0F;
    }
    const bool skips = input.action("showcase.dash").pressed() || glm::length(input.action("showcase.move").axis) > 0.5F;
    if (mode_ == Mode::TOUR && skips) {
        has_opened_ = true;
        wanted_ = Mode::PLAY;
    } else if (mode_ == Mode::PLAY && skips && camera_.kind() == Cameraman::Kind::RIDE) {
        camera_.follow(GLIDE * 0.5F);
    }
    if (plays() && input.action("showcase.use").pressed()) {
        switch (props_.touch(player_.pos())) {
            case Props::Touched::NOTHING:
                break;
            case Props::Touched::FIRE:
                Audio::i().play("show.click");
                break;
            case Props::Touched::HOST:
                Audio::i().play("show.chime");
                break;
            case Props::Touched::BELL:
                act(Act::BELL);
                break;
            case Props::Touched::HEART:
                act(Act::HEART);
                break;
        }
    }
}

void Showcase::fly(f32 dt) {
    auto& input = Input::i();
    const auto& way = input.action("photo.move").axis;
    const f32 speed = PHOTO_SPEED * (input.action("photo.fast").down ? 4.0F : 1.0F) * dt;
    vec2f look = input.action("photo.turn").axis * (PHOTO_TURN * dt);
    if (input.action("photo.grab").down) {
        look += input.action("photo.look").axis * PHOTO_LOOK;
    }
    camera_.move(vec3f{way, input.action("photo.up").value} * speed, {-look.x, -look.y}, -3.0F * input.action("photo.zoom").value);
}

void Showcase::update(const FrameTime& time) {
    auto& input = Input::i();
    readKeys();
    if (const auto wanted = std::exchange(wanted_, std::nullopt); wanted && !next_) {
        begin(*wanted);
    }
    leave(time.dt);
    if (mode_ == Mode::PHOTO) {
        fly(time.dt);
    }
    const bool rode = camera_.kind() == Cameraman::Kind::RIDE;
    camera_.update(time.dt);
    if (mode_ == Mode::TOUR && camera_.done()) {
        travel(SCENES.at((std::to_underlying(id_) + 1) % SCENES.size()), Mode::TOUR);
    }
    if (rode && camera_.kind() == Cameraman::Kind::FOLLOW) {
        until_tell_ = 0.0F;
    }

    if (input.action("engine.performance").pressed()) {
        journey_->has_performance = !journey_->has_performance;
        until_tell_ = 0.0F;
    }
    if (journey_->has_performance != std::exchange(shows_performance_, journey_->has_performance)) {
        tellPerformance();
        performance_ = journey_->has_performance ? UI::i().open("ui/performance") : ui::ScreenHnd{};
    }
    Client::i().clock().setSpeed(journey_->params.camera.speed.get());
    Audio::i().setListener({.focus = plays() ? player_.pos() : vec2f{camera_.camera().now.pos}});
    journey_->playMusic(mode_ == Mode::MENU);
    mood_ = Mood::of(journey_->params);
    if (const auto* const land = stage_->ground(); land != nullptr) {
        const auto& eye = camera_.camera().now;
        const Ray3f ray{eye.pos, eye.turn * vec3f{0.0F, 1.0F, 0.0F}};
        const auto distance = land->raycast(ray);
        ground_ = std::lerp(ground_, distance ? std::max(ray.at(*distance).z, 0.0F) : 0.0F, 1.0F - std::exp2(-time.dt / 0.3F));
    }

    until_tell_ -= time.dt;
    if (until_tell_ <= 0.0F) {
        until_tell_ = 0.25F;  // Numbers that change all the time cannot be read any faster.
        tellPanel();
    }
}

void Showcase::tellPanel() {
    auto& ui = UI::i();
    ui.set("scene", id_);
    ui.set("scenes", std::vector<SceneId>{SCENES.begin(), SCENES.end()});
    ui.set("curtain", next_.has_value());
    ui.set("mode", mode_);
    ui.set("riding", camera_.kind() == Cameraman::Kind::RIDE);
    ui.set("frozen", Client::i().clock().stands());
    ui.set("topic", journey_->topic);
    ui.set("topics", place_.topics);
    ui.set("panel", journey_->has_panel);
    ui.set("player_name", journey_->player_name);
    ui.set("reach", plays() ? props_.inReach(player_.pos()) : std::nullopt);
    ui.set("stage", [&](lua::TableWriter& w) { stage_->tell(w); });
    if (journey_->has_performance) {
        tellPerformance();
    }
}

void Showcase::tellPerformance() {
    struct Line {
        usize id;
        std::string name;
        usize depth;
        f32 ms;
        f32 worst;
    };
    std::vector<Line> lines;
    for (const auto& thread : Profiler::i().rows()) {
        for (const auto& row : thread.rows) {
            if (row.depth <= 1 && row.avg_ms >= 0.02F) {
                lines.push_back({.id = lines.size(),
                                 .name = row.depth == 0 ? thread.name + ": " + row.name : row.name,
                                 .depth = row.depth,
                                 .ms = std::round(row.avg_ms * 100.0F) / 100.0F,
                                 .worst = std::round(row.worst_ms * 10.0F) / 10.0F});
            }
        }
    }
    UI::i().set("performance", lines, [](lua::TableWriter& w, const Line& line) {
        w.put("id", line.id);
        w.put("name", line.name);
        w.put("depth", line.depth);
        w.put("ms", line.ms);
        w.put("worst", line.worst);
    });
}

void Showcase::draw(FramePacket& packet) {
    auto& params = journey_->params;
    auto& view = packet.reuse<SceneView>();
    view.models.clear();
    view.lamps.clear();
    view.held_lamps.clear();
    view.marks.clear();
    view.camera = camera_.camera();
    view.heights = place_.heights;
    view.ground = ground_;
    view.mirror.reset();
    mood_.show(view, player_.pos());
    effects_.draw(view);  // Others add their light to that of the effects.

    auto& extras = packet.reuse<Extras>();
    extras.outlined.clear();
    const Color line = params.picture.outline_color.get();
    extras.outline = {.line = line, .hidden = line.withA(params.picture.hidden.get())};
    extras.width = params.picture.outline.get();
    extras.blur = mood_.blur;
    props_.show(view, extras, params);
    stage_->show(view, player_.pos(), params);
    flying_.show(view, params);
    player_.show(view);
    packet.draw(pass_, PassPlace::BEFORE_UI);

    if (!journey_->player_name.empty() && plays()) {
        const vec3f above{0.0F, 0.0F, 2.0F};
        Moving<vec3f> head{player_.place().before.position + above};
        head.move(player_.place().now.position + above);
        UI::i().painter().at(head, {0.0F, -8.0F}).text(journey_->player_name, {.size = 20.0F, .bold = true});
    }
    packet.moving = true;
}

void Showcase::reload(const std::vector<std::string>& files) {
    if (std::ranges::any_of(files, [](const std::string& file) { return file.starts_with("scenes/"); }) && readPlace()) {
        journey_->begin(place_);
    }
    effects_.reload(files);
}
}  // namespace showcase
