#pragma once

#include <string>

#include "mle/core/CVar.h"
#include "mle/utils/Color.h"

namespace showcase {
using namespace mle;

/// A color by its name in mle/colors.lua. The panel shows the choices as small fields to click at.
class ColorVar final {
  public:
    ColorVar(const std::string& name, std::string first, std::string description);

    [[nodiscard]] Color get() const;

  private:
    CVar<std::string> name_;
};

enum class CrystalColor : u8 { MIXED, ICE, VIOLET, ROSE, EMERALD, AMBER };
enum class Track : u8 { NOTHING, CALM, CHASE, NIGHT, ISLAND, CAVE };
enum class MusicState : u8 { EVERYTHING, QUIET, DANGER };

/// All that the panel can change. Each one is a CVar, so its limits are those of the slider, and the command line and the terminal know it too:
/// --show.sun.hour=6. What stands on which page says topics.lua, and what the first values are says the file of the scene.
struct Params {
    using Slider = CVar<f32>;
    using Switch = CVar<bool>;

    static Slider slider(const char* name, f32 first, f32 min, f32 max, f32 step, const char* description) {
        return {name, first, description, {.min = min, .max = max, .step = step}};
    }
    static CVar<u32> count(const char* name, u32 first, u32 max, u32 step, const char* description) {
        return {name, first, description, {.min = 0, .max = max, .step = step}};
    }

    struct Sun {
        Slider hour = slider("show.sun.hour", 15.0F, 0.0F, 24.0F, 0.25F, "Time of the day");
        Slider speed = slider("show.sun.speed", 0.0F, 0.0F, 4.0F, 0.1F, "Hours that go by in each second");
        Slider turn = slider("show.sun.turn", 35.0F, -180.0F, 180.0F, 5.0F, "Where the sun comes up, in degrees");
        Slider power = slider("show.sun.power", 3.0F, 0.0F, 10.0F, 0.1F, "Light of the sun at noon");
        Slider sky = slider("show.sun.sky", 0.6F, 0.0F, 3.0F, 0.05F, "Light of the sky at noon");
        Slider moon = slider("show.sun.moon", 0.25F, 0.0F, 3.0F, 0.05F, "Light of the moon at midnight");
        CVar<u32> lamps = count("show.sun.lamps", 0, 200, 1, "Lamps that fly around. They throw no shadows");
        Slider lamp_power = slider("show.sun.lamp_power", 1.0F, 0.0F, 10.0F, 0.1F, "Light of each lamp");
        Slider lamp_reach = slider("show.sun.lamp_reach", 4.0F, 0.5F, 12.0F, 0.5F, "Where the light of a lamp ends, in meters");
    } sun;

    struct Fires {
        Slider power = slider("show.fires.power", 1.0F, 0.0F, 4.0F, 0.05F, "Light of all fires and candles");
        Slider flicker = slider("show.fires.flicker", 1.0F, 0.0F, 4.0F, 0.1F, "How restless they are");
        Switch shadows{"show.fires.shadows", true, "Their light throws shadows"};
    } fires;

    struct Fog {
        ColorVar color{"show.fog.color", "slate200", "Color of the fog in white light"};
        Slider density = slider("show.fog.density", 0.0F, 0.0F, 2.0F, 0.01F, "Mist on the ground");
        Slider height = slider("show.fog.height", 0.3F, -1.0F, 3.0F, 0.05F, "Up to here the mist is as dense as that, in meters");
        Slider fade = slider("show.fog.fade", 0.5F, 0.05F, 4.0F, 0.05F, "Above, each so many meters leave a third of it");
        Slider patches = slider("show.fog.patches", 0.8F, 0.0F, 1.0F, 0.05F, "Mist lies in patches. 0: it is the same everywhere");
        Slider wind = slider("show.fog.wind", 0.35F, 0.0F, 3.0F, 0.05F, "How fast the patches drift, in meters per second");
        Slider haze = slider("show.fog.haze", 0.0F, 0.0F, 0.3F, 0.005F, "Fog in the distance, at all heights");
        Slider clear = slider("show.fog.clear", 10.0F, 0.0F, 40.0F, 1.0F, "There is no haze closer to the camera than this, in meters");
        Slider edge = slider("show.fog.edge", 80.0F, 4.0F, 80.0F, 1.0F, "Radius of what can be seen around you, in meters");
    } fog;

    struct Picture {
        Slider exposure = slider("show.picture.exposure", 1.0F, 0.1F, 8.0F, 0.1F, "How bright the picture is");
        Slider bloom = slider("show.picture.bloom", 0.04F, 0.0F, 0.5F, 0.01F, "Part of the light that goes to its surroundings");
        Slider bloom_size = slider("show.picture.bloom_size", 0.7F, 0.0F, 1.0F, 0.05F, "How far that goes");
        Slider temperature = slider("show.picture.temperature", 0.0F, -1.0F, 1.0F, 0.05F, "Cold or warm");
        Slider contrast = slider("show.picture.contrast", 1.0F, 0.5F, 2.0F, 0.05F, "Around middle grey");
        Slider saturation = slider("show.picture.saturation", 1.0F, 0.0F, 2.0F, 0.05F, "Strength of the colors");
        Slider vignette = slider("show.picture.vignette", 0.0F, 0.0F, 1.0F, 0.05F, "How much darker it gets in the corners");
        ColorVar shadows{"show.picture.shadows", "white", "Dark colors are multiplied with this"};
        ColorVar lights{"show.picture.lights", "white", "Bright colors are multiplied with this"};
        Slider outline = slider("show.picture.outline", 0.0F, 0.0F, 16.0F, 0.5F, "Width of the lines around some things, in pixels");
        ColorVar outline_color{"show.picture.outline_color", "amber300", "Color of these lines"};
        Slider hidden = slider("show.picture.hidden", 0.35F, 0.0F, 1.0F, 0.05F, "How well those are seen that stand behind something else");
        Slider blur = slider("show.picture.blur", 0.0F, 0.0F, 60.0F, 1.0F, "Radius of the blur behind menus, in pixels");
    } picture;

    struct Camera {
        Slider pitch = slider("show.camera.pitch", 57.0F, 41.0F, 85.0F, 1.0F, "Degrees between the ground and the way that the camera looks");
        Slider distance = slider("show.camera.distance", 17.0F, 8.0F, 40.0F, 0.5F, "Meters between the camera and you");
        Slider fov = slider("show.camera.fov", 41.0F, 15.0F, 90.0F, 1.0F, "Degrees between the top and the bottom of the picture");
        Slider follow = slider("show.camera.follow", 0.08F, 0.0F, 1.0F, 0.01F, "Seconds in which it makes half of the way to you");
        Slider look_ahead = slider("show.camera.look_ahead", 0.0F, 0.0F, 6.0F, 0.25F, "How far the mouse can move the picture, in meters");
        Slider shake_size = slider("show.camera.shake_size", 0.4F, 0.0F, 2.0F, 0.05F, "How far the strongest shake moves it, in meters");
        Slider shake_time = slider("show.camera.shake_time", 0.6F, 0.1F, 3.0F, 0.1F, "How long a shake lasts, in seconds");
        Slider speed = slider("show.camera.speed", 1.0F, 0.05F, 3.0F, 0.05F, "Speed of the game. Steps are never longer, there are only more or fewer");
    } camera;

    struct Dead {
        CVar<u32> number = count("show.dead.number", 10, 12, 1, "How many get up when the bell rings, but no more than there are graves for");
        CVar<u32> lanterns = count("show.dead.lanterns", 5, 12, 1, "How many of them have a lantern. Each one throws shadows");
        Slider power = slider("show.dead.power", 2.5F, 0.0F, 10.0F, 0.1F, "Light of each lantern");
        Slider speed = slider("show.dead.speed", 1.0F, 0.25F, 2.0F, 0.05F, "How fast they run and dance");
    } dead;

    struct Night {
        CVar<u32> wisps = count("show.night.wisps", 8, 60, 1, "How many cold lights drift over the ground");
        Slider wisp_power = slider("show.night.wisp_power", 0.8F, 0.0F, 6.0F, 0.1F, "Light of each of them");
        Slider wisp_speed = slider("show.night.wisp_speed", 1.0F, 0.0F, 5.0F, 0.1F, "How fast they drift");
        ColorVar wisp_color{"show.night.wisp_color", "cyan400", "Their color"};
        Switch wisp_shadows{"show.night.wisp_shadows", true, "Their light throws shadows"};
        Slider lightning = slider("show.night.lightning", 12.0F, 1.0F, 30.0F, 0.5F, "How bright a lightning is");
    } night;

    struct Land {
        Slider brush = slider("show.land.brush", 3.0F, 1.0F, 8.0F, 0.25F, "Radius of what the mouse pulls up or digs away, in meters");
        Slider strength = slider("show.land.strength", 3.0F, 0.5F, 10.0F, 0.25F, "How fast it does that, in meters per second");
        CVar<u32> trees = count("show.land.trees", 240, 600, 10, "How many trees there can be, but no more than there is land for");
        Slider waves = slider("show.land.waves", 0.07F, 0.0F, 0.3F, 0.01F, "How high the waves of the sea are");
        Slider foam = slider("show.land.foam", 1.0F, 0.0F, 1.0F, 0.05F, "How white the sea is at the beach");
        ColorVar sea{"show.land.sea", "cyan500", "Color of the sea"};
    } land;

    struct Village {
        CVar<u32> people = count("show.village.people", 10, 40, 1, "How many live in the houses");
        CVar<u32> boats = count("show.village.boats", 3, 12, 1, "How many boats sail around");
        CVar<u32> gulls = count("show.village.gulls", 9, 60, 1, "How many gulls there are");
        Slider windows = slider("show.village.windows", 1.0F, 0.0F, 3.0F, 0.05F, "Light of the windows in the evening");
        Slider beam = slider("show.village.beam", 600.0F, 0.0F, 3000.0F, 50.0F, "Light of the lighthouse");
        Slider beam_speed = slider("show.village.beam_speed", 30.0F, 0.0F, 180.0F, 5.0F, "How fast it turns, in degrees per second");
        Slider wind = slider("show.village.wind", 1.0F, 0.0F, 4.0F, 0.1F, "How fast the windmill turns");
    } village;

    struct Cave {
        CVar<CrystalColor> color{"show.cave.color", CrystalColor::MIXED, "Of all crystals. MIXED: each has its own"};
        Slider size = slider("show.cave.size", 1.0F, 0.5F, 2.0F, 0.05F, "How large the crystals are");
        Slider power = slider("show.cave.power", 1.0F, 0.0F, 4.0F, 0.05F, "Their light");
        Slider glimmer = slider("show.cave.glimmer", 1.0F, 0.0F, 4.0F, 0.05F, "Light of mushrooms and fireflies");
        CVar<u32> flies = count("show.cave.flies", 40, 200, 5, "How many fireflies there are");
        Slider water = slider("show.cave.water", 1.0F, 0.0F, 4.0F, 0.05F, "Light of the water, where somebody stirs it");
        ColorVar water_color{"show.cave.water_color", "cyan400", "Its color"};
        Slider mirror = slider("show.cave.mirror", 0.5F, 0.0F, 1.0F, 0.05F, "Size of the picture in the water, compared with the screen. 0: there is none");
    } cave;

    struct Swarm {
        CVar<u32> foes = count("show.swarm.foes", 200, 600, 10, "How many of them there are at most");
        Slider pace = slider("show.swarm.pace", 1.0F, 0.0F, 4.0F, 0.1F, "How fast new ones come");
        Slider light = slider("show.swarm.light", 1.0F, 0.0F, 4.0F, 0.05F, "Light of fireballs, orbs, bolts and gems");
        Switch shadows{"show.swarm.shadows", true, "The light of the orbs throws shadows"};
        Switch safe{"show.swarm.safe", false, "Nobody can hurt you"};
    } swarm;

    struct Sound {
        CVar<Track> track{"show.sound.track", Track::NOTHING, "The music, see res/audio/music.lua"};
        CVar<MusicState> state{"show.sound.state", MusicState::EVERYTHING, "Which stems of it are heard"};
        Slider danger = slider("show.sound.danger", 0.0F, 0.0F, 1.0F, 0.05F, "In the state DANGER: how loud the drums are");
        Slider crossfade = slider("show.sound.crossfade", 0.8F, 0.0F, 4.0F, 0.1F, "Seconds from one track to the next");
        Switch bar{"show.sound.bar", true, "A new track waits for the next bar"};
        Switch muffled{"show.sound.muffled", false, "The snapshot that menus switch on too"};
        Switch hum{"show.sound.hum", false, "Something that hums and goes around you"};
        Slider way = slider("show.sound.way", 3.5F, 0.0F, 20.0F, 0.5F, "Radius of its way, in meters");
        Slider speed = slider("show.sound.speed", 1.0F, 0.0F, 5.0F, 0.1F, "Tenths of a turn in each second");
        Slider pitch = slider("show.sound.pitch", 1.0F, 0.25F, 4.0F, 0.05F, "How high it sounds");
        Slider gain = slider("show.sound.gain", 0.7F, 0.0F, 1.0F, 0.05F, "How loud it is");
    } sound;
};
}  // namespace showcase
