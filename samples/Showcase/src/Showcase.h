#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Cameraman.h"
#include "Flying.h"
#include "Journey.h"
#include "Mood.h"
#include "Place.h"
#include "Player.h"
#include "Props.h"
#include "ShowPass.h"
#include "Stage.h"
#include "mle/client/Layer.h"
#include "mle/effects/Effects.h"
#include "mle/input/Input.h"
#include "mle/ui/UI.h"

namespace showcase {
/// One scene, with all that the scenes share: a player, the panel with its numbers, the menu, the tour, and a camera that somebody can fly. When another
/// scene is wanted, it opens that one in its place.
class Showcase final : public Layer {
  public:
    Showcase(std::shared_ptr<Journey> journey, SceneId id);

    Result load(Loading& loading) override;
    Result start() override;
    void simulate(const Step& step) override;
    void update(const FrameTime& time) override;
    void draw(FramePacket& packet) override;
    [[nodiscard]] bool moving() const override { return true; }
    void reload(const std::vector<std::string>& files) override;
    void failed(const std::string& message) override;

  private:
    /// When there is a mistake in the files, everything stays as it was.
    bool readPlace();
    /// What scripts can call as G.<name>
    void giveFunctions();
    void act(Act what);
    void choose(Topic topic);
    /// The picture gets dark, and then the next scene comes.
    void travel(SceneId next, Mode mode);
    void leave(f32 dt);
    void begin(Mode mode);
    void readKeys();
    void fly(f32 dt);
    /// The menu does not cover the game, and no ride goes on.
    [[nodiscard]] bool plays() const { return mode_ == Mode::PLAY && camera_.kind() == Cameraman::Kind::FOLLOW; }
    void moveCamera(f32 dt);
    /// The mouse of the player reaches into the scene.
    [[nodiscard]] Hand hand() const;
    void tellPanel();
    static void tellPerformance();

  private:
    std::shared_ptr<Journey> journey_;
    SceneId id_;
    Place place_;
    std::vector<Wall> walls_;
    std::vector<CircleBody> obstacles_;
    std::vector<CircleBody> in_the_way_;  // Those and what the stage adds
    f32 ground_ = 0.0F;                   // z of the land in the middle of the picture
    Effects effects_;
    Props props_;
    std::unique_ptr<Stage> stage_;
    Flying flying_;
    Player player_;
    Mood mood_;
    Cameraman camera_;
    f32 covered_ = 0.0F;  // By the panel, a part of the height of the picture
    ShowPass pass_;

    Mode mode_ = Mode::MENU;
    std::optional<Mode> wanted_;  // In the next update, because a screen cannot close itself while it calls the game
    bool has_opened_ = false;     // The ride at the beginning was there.
    std::optional<SceneId> next_;
    f32 until_next_ = 0.0F;

    input::ContextHnd keys_;
    input::ContextHnd photo_keys_;
    ui::ScreenHnd curtain_;
    ui::ScreenHnd hud_;
    ui::ScreenHnd panel_;
    ui::ScreenHnd performance_;
    ui::ScreenHnd menu_;
    bool shows_performance_ = false;
    f32 until_tell_ = 0.0F;
};
}  // namespace showcase
