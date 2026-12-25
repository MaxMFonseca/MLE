#pragma once

#include <expected>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "File.h"
#include "Rules.h"

namespace mle::cook {
struct Picture {
    vec2u size{0};
    std::vector<vec4u8> pixels;
};

/// PNG or JPEG
std::expected<Picture, std::string> readPicture(std::span<const u8> bytes);

/// Makes a picture smaller when it has to be, and then its mips, all in linear light, and compresses them.
std::pair<TextureInfo, Bytes> cookTexture(const Picture& picture, const Options& options, Quality quality);

/// The number for some light from 0 to 1 in a picture with colors
u8 toSrgb(f32 linear);
}  // namespace mle::cook
