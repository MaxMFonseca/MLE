#pragma once

#include <atomic>
#include <memory>
#include <string>

#include "Pool.h"
#include "mle/cook/File.h"
#include "mle/gpu/Image.h"

namespace mle::assets {
/// The data of a cook::Part, where it is needed: skeletons and clips for the processor, and the rest in memory of the card. All parts with the same content
/// share one of these, whatever file they are in.
class CardPart final {
  public:
    MLE_NO_COPY_MOVE(CardPart)

    /// Without the largest mips of a picture, when `skipped` is not 0
    explicit CardPart(const cook::Part& part, u32 skipped = 0);
    ~CardPart();

    /// Sends the data on its way, once. Any thread.
    void send(const cook::Part& part, Bytes data, Pool& pool, const std::string& name);

    enum class State : u8 {
        ON_ITS_WAY,
        READY,    ///< Since Gpu::beginFrame()
        NO_ROOM,  ///< The memory of the card is full.
        FAILED,   ///< The card can never have it, for example because it is too large.
    };
    [[nodiscard]] State state() const;

    const u64 hash;
    const u32 skipped;
    const u64 bytes;  ///< On the card

    // Whoever has seen READY can use these.
    ImageHnd image;                     ///< Of a picture
    Pool::Place place;                  ///< Of a mesh
    std::shared_ptr<const Bytes> copy;  ///< Of skeletons and clips

  private:
    Result sendData(const cook::Part& part, Bytes data, Pool& pool);
    Result sendImage(const cook::TextureInfo& info, Bytes data, const std::string& name);

    std::atomic<bool> is_sent_ = false;
    Result result_ = Result::OK;  // Of that
    UploadId upload_;
};
using CardPartHnd = std::shared_ptr<CardPart>;
}  // namespace mle::assets
