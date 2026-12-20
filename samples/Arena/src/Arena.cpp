#include "Arena.h"

#include <algorithm>

#include "mle/client/Client.h"
#include "mle/core/CVar.h"
#include "mle/net/LocalLine.h"
#include "mle/net/UdpLine.h"
#include "mle/render/Renderer.h"

namespace arena {
namespace {
const TopDownCamera::CI VIEW{
    .pitch = 1.0F,
    .distance = 17.0F,
    .fov = 0.72F,
    .look_ahead = 1.0F,
    .shake_size = 0.25F,
    .shake_time = 0.35F,
    .limits = Rectf{-3.0F, -0.8F, 6.0F, 2.3F},
};

CVar<bool> host_setting_{"host", false, "Others in your network can join, and with an open port those from outside too"};
CVar<std::string> join_{"join", "", "Joins the fight of somebody else: an address like 192.168.0.7, or a name"};
}  // namespace

Arena::Arena() :
    effects_(Client::i().lua()),
    seed_(RNG{}.next()),
    view_(VIEW) {
    effects_.load({"embers", "hit", "dash"});
    std::ignore = readFiles();
}

Result Arena::readFiles() {
    auto content = Content::read(Client::i().lua());
    if (!content) {
        return Result::LUA_ERROR;  // The log says why.
    }
    content_ = std::move(content);
    net_content_ = NetContent::ofThisGame();
    look_ = Look{content_->rules, content_->room, effects_};
    return Result::OK;
}

Result Arena::load(Loading& loading) {
    if (!content_) {
        return Result::LUA_ERROR;
    }
    if (const auto name = join_.get(); !name.empty()) {
        loading.step("Looking for " + name, 0.0F);
        const auto server_r = NetAddress::find(name, PORT);
        if (!server_r) {
            return server_r.error();
        }
        server_ = *server_r;
    }
    loading.wait(look_.assets());
    loading.wait(effects_.assets());
    return Result::OK;
}

Result Arena::start() {
    if (const Result r = Input::i().load("input"); isError(r)) {
        return r;
    }
    keys_ = Input::i().pushContext("arena");
    begin();
    hud_ = UI::i().open("hud");
    return Result::OK;
}

void Arena::begin() {
    visit_.reset();
    host_.reset();  // The port has to be free for the next one.
    if (!content_) {
        return;  // load() has said so.
    }
    Visit::CI visit{.net = {.content = net_content_}, .content = &*content_, .is_near = !server_};
    if (server_) {
        visit.net.server = *server_;
        if (auto line_r = UdpLine::open(0)) {
            visit.net.line = std::move(*line_r);
        } else {
            visit.net.line = std::move(LocalLine::pair().first);  // Nobody answers there, and the player hears that.
        }
    } else {
        auto [here, there] = LocalLine::pair();
        visit.net.line = std::move(here);
        Host::CI host{.content = *content_, .net = {.content = net_content_}, .seed = ++seed_};
        host.net.lines.push_back(std::move(there));
        if (host_setting_.get()) {
            if (auto line_r = UdpLine::open(PORT)) {
                host.net.lines.push_back(std::move(*line_r));
            }
        }
        host_ = std::make_unique<Host>(std::move(host));
    }
    visit_ = std::make_unique<Visit>(std::move(visit));
    for (int i = 0; i < 10 && host_ && !visit_->isThere(); ++i) {
        turn({});  // To join the own server takes some messages.
    }
    look_.step({});  // Those of the last fight are gone.
    look_.step(visit_->seen());
    seen_ = visit_->player().id;
    view_.jump();
    view_.follow({visit_->pos(), 0.0F});
    view_.update(0.0F);
    camera_ = view_.camera();
    tellHud();
}

void Arena::turn(const Order& order) {
    const auto now = NetClock::now();
    visit_->send(order, now);
    if (host_) {
        host_->step(now);
    }
    visit_->hear(now);
}

void Arena::reload(const std::vector<std::string>& files) {
    if ((std::ranges::contains(files, "rules.lua") || std::ranges::contains(files, "room.lua")) && !isError(readFiles())) {
        begin();
    }
    effects_.reload(files);
}

Order Arena::order() const {
    auto& input = Input::i();
    // The place on the ground below the cursor
    const Ray3f ray = camera_.now.ray(input.cursor().pos, vec2f{Renderer::i().window().size});
    const vec2f aim{ray.at(ray.direction().z < -0.01F ? -ray.origin().z / ray.direction().z : 0.0F)};
    const auto& attack = input.action("arena.attack");
    return {.move = input.action("arena.move").axis, .aim = aim, .attack = attack.down || attack.pressed(), .dash = input.action("arena.dash").pressed()};
}

void Arena::simulate(const Step& step) {
    if (Input::i().action("arena.quit").pressed()) {
        Client::i().requestStop();
    }
    if (Input::i().action("arena.again").pressed()) {
        if (!visit_->isThere()) {
            begin();
        } else if (visit_->state().lost) {
            visit_->again();
        }
    }
    seconds_ = step.time;
    turn(order());
    look_.step(visit_->seen());  // Also when nobody answers any more, or everything would go on trembling between its last two places.
    effects_.step(step.dt);
    if (std::exchange(seen_, visit_->player().id) != visit_->player().id) {
        view_.jump();
    }
    const vec2f screen{Renderer::i().window().size};
    view_.follow({visit_->pos(), 0.0F});
    view_.lookAhead((Input::i().cursor().pos / screen * 2.0F) - 1.0F);
    view_.shake(visit_->takeShake());
    view_.update(step.dt);
    camera_.move(view_.camera());
    tellHud();
}

void Arena::tellHud() const {
    auto& ui = UI::i();
    const Player& player = visit_->player();
    const OwnState& state = visit_->state();
    ui.set("health", player.health / player.kind->health);
    ui.set("dash", player.dash_pause / Player::DASH_PAUSE);
    ui.set("wave", state.wave);
    ui.set("left", state.left);
    ui.set("kills", state.kills);
    ui.set("dead", visit_->isThere() && !player.alive());
    ui.set("lost", state.lost);
    ui.set("away", visit_->isOver() ? visit_->reason() : visit_->isThere() ? "" : "Joining ...");
}

void Arena::draw(FramePacket& packet) {
    auto& view = packet.reuse<SceneView>();
    view.models.clear();
    view.lamps.clear();
    view.marks.clear();
    view.camera = camera_;
    look_.show(view, seconds_);
    effects_.draw(view);
    // Night: hardly any light but that of the fires.
    view.day = {.sun_power = 0.0F, .sky_color = Color{"#5070b0"}, .sky_power = 0.03F, .ground_color = Color{"#5070b0"}, .ground_power = 0.004F};
    view.exposure = 3.2F;
    view.heights = {0.0F, 4.0F};
    packet.draw(scene_, PassPlace::BEFORE_UI);
    look_.paint(UI::i().painter(), seen_);
    packet.moving = true;
}
}  // namespace arena
