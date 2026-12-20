#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Params.h"
#include "Place.h"
#include "mle/assets/AssetHnd.h"

namespace showcase {
/// MENU: the menu lies over the scene. TOUR: a ride through one scene after the other. PHOTO: somebody flies the camera.
enum class Mode : u8 { MENU, PLAY, TOUR, PHOTO };

/// What stays when one scene goes and the next one comes. Main thread.
class Journey final {
  public:
    MLE_NO_COPY_MOVE(Journey)
    Journey();
    ~Journey();

    /// The names of the pictures of all scenes. They are always there, because a loading screen has no time to wait for its own.
    [[nodiscard]] std::vector<std::string> pictures() const;
    /// A scene begins, and the panel gets its numbers. Those from the command line win in the first one.
    void begin(const Place& place);
    /// These settings of the panel are again as the scene wants them.
    void reset(const std::vector<std::string>& names) const;
    /// The music goes on from scene to scene when the next one wants the same.
    void playMusic(bool is_muffled);

    Params params;
    CVar<SceneId> first_scene{"start.scene", SceneId::THRONE, "The scene that comes first"};
    CVar<Mode> first_mode{"start.mode", Mode::MENU, "What comes first: the menu, a scene to play, or the tour"};
    Mode mode = first_mode.get();
    std::string player_name;
    Topic topic = Topic::SUN;
    bool has_panel = false;
    bool has_performance = false;

  private:
    [[nodiscard]] std::string valueOf(const CVarBase& var) const;

  private:
    std::vector<TextureHnd> pictures_;
    std::map<std::string, std::string> values_;  // Of the scene
    bool has_begun_ = false;
    Track track_ = Track::NOTHING;
    std::optional<MusicState> state_;
    bool is_muffled_ = false;
};
}  // namespace showcase
