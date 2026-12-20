#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <span>
#include <vector>

#include "Dsp.h"
#include "SoundFile.h"
#include "Stream.h"
#include "mle/math/Types.h"
#include "mle/utils/containers/SPSCQueue.h"

namespace mle {
/// When music takes over from other music.
enum class MusicSync : u8 {
    NOW,
    BAR,   ///< At the next bar of the old one.
    LOOP,  ///< When the old one gets to its end, or to the end of its loop.
};
}  // namespace mle

namespace mle::audio {
using BusId = u8;
constexpr BusId MASTER = 0;  ///< Everything ends up here.
constexpr u32 MAX_BUSES = 32;
constexpr u32 MAX_VOICES = 512;

/// A voice that was started. Once it has ended, nothing that is done with it does anything.
struct VoiceId {
    u32 slot = 0;
    u32 generation = 0;  ///< 0 is no voice.

    bool operator==(const VoiceId&) const = default;
};

/// Makes a bus quieter while a voice plays, until it ends or is stopped.
struct Duck {
    BusId bus = MASTER;
    f32 gain = 1.0F;  ///< Of the bus. The lowest one counts when several voices do this.
    f32 attack_ms = 20.0F;
    f32 release_ms = 300.0F;
};

/// Lets a voice take over from another one, exact to the sample. At once when that one is not playing or fades out already. When it still waits for its
/// own start, it ends without having been heard, and the new one takes over from the one before, at a bar of that one. A voice that is stopped before
/// its moment has come, or whose file is damaged, takes the other one with it.
struct TakeOver {
    VoiceId from{};
    MusicSync sync = MusicSync::NOW;
    f64 bar_ms = 0.0;    ///< How long a bar of the other one is. Its file starts with a bar.
    f32 fade_ms = 0.0F;  ///< For the other one, from the moment on when this one starts.
};

struct VoiceCI {
    const Sound* sound = nullptr;  ///< Either this, which has to stay until the voice has ended, see Mixer::retire(),
    StreamHnd stream{};            ///< or this. The voice starts when enough of it was read.
    BusId bus = MASTER;
    vec2f gain{1.0F};  ///< Left and right.
    f32 pitch = 1.0F;
    f32 fade_ms = 0.0F;  ///< From silence.
    std::array<f32, SoundInfo::MAX_CHANNELS> stems{1.0F, 1.0F, 1.0F, 1.0F, 1.0F, 1.0F, 1.0F, 1.0F};
    bool loop = false;  ///< Goes round between the loop points. Only for a sound, a stream knows it already.
    u64 start = 0;      ///< The first frame. Only for a sound, a stream knows it already.
    Duck duck{};
    TakeOver take_over{};
};

struct BusCI {
    f32 gain = 1.0F;  ///< The one of the master comes behind the limiter, so loud moments get quieter by it too. It is 1 at most.
    f32 lowpass_hz = LowPass::OFF_HZ;
    bool paused = false;  ///< Its voices and those of the buses below fade out, wait, and later go on where they were.

    bool operator==(const BusCI&) const = default;
};

/// How loud a bus was in the last 40 ms.
struct Meter {
    f32 peak = 0.0F;
    f32 rms = 0.0F;
};

/// Mixes voices into stereo. One thread, the main thread in the engine, decides what plays. Another one takes the result with render(). It is never
/// kept waiting: that function does not allocate, lock or log.
///
/// Nothing jumps. Every change takes 10 ms at least. So does the end of a voice that is stopped, and the start of one that begins in the middle.
class Mixer final {
  public:
    MLE_NO_COPY_MOVE(Mixer)

    Mixer();
    ~Mixer() = default;

    // For the thread that decides. All of this happens together, with the next update().

    /// Returns no voice when all are in use. The last ones are only for streams.
    VoiceId start(VoiceCI ci);
    /// A second call can only make it faster.
    void stop(VoiceId id, f32 fade_ms = 0.0F);
    void setGain(VoiceId id, vec2f gain, f32 ms = 20.0F);
    void setPitch(VoiceId id, f32 pitch, f32 ms = 20.0F);
    void setStems(VoiceId id, std::span<const f32> gains, f32 ms);

    /// From start() until it has ended, so also while it waits or fades out.
    [[nodiscard]] bool isPlaying(VoiceId id) const { return id.generation != 0 && generations_[id.slot] == id.generation; }
    /// The frame in its file.
    [[nodiscard]] u64 position(VoiceId id) const { return isPlaying(id) ? voices_[id.slot].position.load(std::memory_order_relaxed) : 0; }
    /// The same place in seconds. 0 until its stream is open.
    [[nodiscard]] f64 seconds(VoiceId id) const;

    /// Where every bus sends its sound, without circles. The entry of the master does not matter.
    void setParents(std::span<const BusId> parents);
    void setBus(BusId bus, const BusCI& ci, f32 ms);
    /// No sample leaves the mixer above this.
    void setCeiling(f32 ceiling);
    [[nodiscard]] Meter meter(BusId bus) const;

    /// For a sound that nobody will start again. It goes when its last voice has ended.
    void retire(std::unique_ptr<const Sound> sound);

    void update();

    /// Fills `out` with the next frames, left and right next to each other. For the other thread.
    void render(std::span<f32> out);

  private:
    struct Command {
        enum class Type : u8 { START, STOP, GAIN, PITCH, STEMS, PARENT, BUS, CEILING };
        Type type = Type::START;
        u16 target = 0;  // A voice or a bus.
        BusId parent = MASTER;
        bool paused = false;
        f32 ms = 0.0F;
        std::array<f32, SoundInfo::MAX_CHANNELS> values{};
    };
    struct Voice {
        enum class State : u8 { FREE, WAITING, PLAYING, STOPPING };

        VoiceCI ci;  // From START until the voice has ended both threads may read it. Before and after it belongs to the one that decides.
        std::atomic<u64> position = 0;

        // Only for render().
        State state = State::FREE;
        u32 generation = 0;
        const SoundInfo* info = nullptr;
        f64 time = 0.0;      // In frames of the file. Goes on through loops.
        TakeOver take_over;  // From the one that is heard,
        f64 due = -1.0;      // at this time of it.
        f32 hold = 0.0F;     // Frames of a fade. 0 while it waits for its bus or for its stream.
        Ramp fade{0.0F, Ramp::Shape::POWER};
        Ramp left;
        Ramp right;
        Ramp pitch;
        std::array<Ramp, SoundInfo::MAX_CHANNELS> stems;

        [[nodiscard]] bool loops() const { return ci.stream ? ci.stream->loops() : ci.loop; }
        [[nodiscard]] f64 speed() const;
    };
    struct Bus {
        BusId parent = MASTER;
        bool paused = false;
        bool held = false;  // It is paused, or one above it.
        bool used = false;  // Something is in the block.
        StereoBlock block{};
        Ramp gain;
        LowPass low_pass;
        f32 duck = 1.0F;
        f32 duck_to = 1.0F;    // The lowest one that a voice asks for in this block.
        f32 duck_down = 0.0F;  // How far it gets in a block.
        f32 duck_up = 0.0F;
        f32 peak = 0.0F;
        f32 square_sum = 0.0F;
        std::atomic<Meter> meter;
    };

    static constexpr u32 MAX_SPEED = 8;  // Frames of a file per frame that comes out.

    void send(const Command& command) { pending_.push_back(command); }
    [[nodiscard]] bool isUsed(const Sound* sound) const;

    // All of these belong to render().
    void mixBlock();
    void runCommands();
    void runCommand(const Command& command);
    void runVoiceCommand(const Command& command);
    void beginVoice(u32 slot);
    void sortBuses();
    /// Starts those whose moment has come. Returns the frame where the next one is due, or the end of the block.
    u32 startVoices(u32 at);
    void stopVoice(Voice& v, f32 fade_ms);
    void endVoice(Voice& v);
    void mixVoice(Voice& v, u32 begin, u32 end);
    void mixBuses();
    void measure();

    [[nodiscard]] Voice* find(VoiceId id);
    /// Nothing holds it up, and enough of its stream is there.
    [[nodiscard]] bool canPlay(const Voice& v) const;
    /// The time of the old voice at which the new one starts.
    [[nodiscard]] static f64 dueTime(const Voice& old, const TakeOver& how);
    /// Gets samples as numbers from -1 to 1, one row per channel.
    void fetch(const Voice& v, i64 time, u32 count);

  private:
    // The thread that decides
    std::vector<u32> free_slots_;
    std::vector<Command> pending_;
    std::vector<std::unique_ptr<const Sound>> retired_;

    // Both
    std::vector<u32> generations_;  // Of the slots. Like VoiceCI, render() may read it while there is a voice.
    std::vector<Voice> voices_;
    std::array<Bus, MAX_BUSES> buses_;
    SPSCQueue<Command> commands_{4096};
    std::atomic<u64> released_ = 0;  // How many of them render() may take, so that all of an update come together.
    SPSCQueue<u32> ended_{MAX_VOICES};

    // render()
    u64 taken_ = 0;
    std::vector<u32> playing_;  // Slots, never more than it has reserved.
    std::array<BusId, MAX_BUSES> order_{};
    Resampler resampler_;
    std::array<std::array<f32, (BLOCK * MAX_SPEED) + Resampler::TAPS>, SoundInfo::MAX_CHANNELS> source_{};
    std::array<f32, BLOCK> resampled_{};
    Limiter limiter_;
    StereoBlock ready_{};
    u32 ready_at_ = BLOCK;
    u32 blocks_ = 0;
};
}  // namespace mle::audio
