#pragma once

#include "mle/utils/Utils.h"

namespace mle {
class Graph;
class GraphImage;
struct FramePacket;

/// Where something of the game goes in the picture.
enum class PassPlace : u8 {
    BEFORE_UI,  ///< The UI lies over it.
    AFTER_UI,   ///< It lies over everything.
};

/// Something that a game draws by itself. A layer has it as a member and puts it into each packet, so it is only drawn together with its layer:
///
/// void World::draw(FramePacket& packet) {
///     packet.add(FogData{.height = fog_height_});
///     packet.draw(fog_, PassPlace::BEFORE_UI);
/// }
///
/// void Fog::add(Graph& g, const FramePacket& packet, GraphImage target) {
///     const auto* data = packet.find<FogData>();
///     g.graphics("Fog").color(target, Keep{}).run([=, this](Pass& p) { ... });
/// }
class GamePass {
  public:
    MLE_NO_COPY_MOVE(GamePass)

    GamePass() = default;
    /// On the main thread, together with the layer.
    virtual ~GamePass() = default;

    /// Adds its passes to the frame. Render thread, so the layer must not touch what this uses: everything new comes with the packet. It runs once for
    /// each picture, which can be several times with the same packet, or never. `target` is the picture so far, in sRGB. Its extent is the size to draw
    /// for, because packet.window can be of another moment while the window changes.
    virtual void add(Graph& g, const FramePacket& packet, GraphImage target) = 0;
    /// Instead of add() while there is no picture, for example of a minimized window. The game may go on, so whoever has a PacketQueue calls receive() here
    /// too. Otherwise all of it comes at once with the next picture.
    virtual void skip([[maybe_unused]] const FramePacket& packet) {}
};
}  // namespace mle
