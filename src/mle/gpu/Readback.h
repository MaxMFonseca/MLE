#pragma once

#include "Buffer.h"
#include "Image.h"

namespace mle {
// Data from the card, for tests, tools and screenshots. Whatever takes a buffer or image blocks until the card has finished everything that
// was uploaded and submitted so far, so never call it in a running game. Any thread.

/// size 0: everything from the offset on.
Expected<Bytes> readback(const Buffer& buffer, u64 offset = 0, u64 size = 0);
/// One mip and layer in the order of imageBytes(). The image has to be in this layout, and stays in it.
Expected<Bytes> readback(const Image& image, u32 mip = 0, u32 layer = 0, vk::ImageLayout layout = Image::UPLOADED);

/// Pixels in the order of imageBytes() as a file. Only R8, RGBA8 and BGRA8, with sRGB or without. Does not need the card.
Result savePng(const Path& path, Fmt format, vec2u extent, Bytes pixels);
/// The first mip and layer of an image.
Result savePng(const Path& path, const Image& image, vk::ImageLayout layout = Image::UPLOADED);
}  // namespace mle
