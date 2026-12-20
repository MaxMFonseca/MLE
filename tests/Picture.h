#pragma once

#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>

#include "TestUtils.h"
#include "mle/gpu/Gpu.h"
#include "mle/gpu/Readback.h"
#include "mle/render/Renderer.h"
#include "mle/utils/File.h"

/// What a frame looks like: the bytes red, green, blue and 255 of each pixel, row by row from the top, as in a PNG file.
struct Picture {
    vec2u extent{};
    Bytes pixels{};

    [[nodiscard]] std::array<u8, 4> at(u32 x, u32 y) const {
        const usize i = ((as<usize>(y) * extent.x) + x) * 4;
        return {pixels.at(i), pixels.at(i + 1), pixels.at(i + 2), pixels.at(i + 3)};
    }
};

/// The last picture of a renderer without a window and a thread. Empty when there is none.
inline Picture lastPicture() {
    const auto* image = Renderer::i().picture();
    if (image == nullptr) {
        return {};
    }
    Picture ret{.extent = image->extent(), .pixels = unwrap(readback(*image))};
    for (usize i = 0; i < ret.pixels.size(); i += 4) {
        std::swap(ret.pixels[i], ret.pixels[i + 2]);
        ret.pixels[i + 3] = 255;  // Whatever is in there, a window does not show it.
    }
    return ret;
}

/// Compares it with <folder>/<name>.png, for EXPECT_PICTURE.
inline ::testing::AssertionResult isPicture(const Picture& picture, const Path& folder, const std::string& name, u32 tolerance) {
    const Path right_file = folder / (name + ".png");
    Picture right;
    if (const auto file_r = readFileBytes(right_file); file_r.has_value()) {
        vec2i extent{};
        int channels = 0;
        const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{
            stbi_load_from_memory(file_r->data(), as<int>(file_r->size()), &extent.x, &extent.y, &channels, STBI_rgb_alpha), &stbi_image_free};
        if (pixels != nullptr) {
            right.extent = vec2u{extent};
            right.pixels.assign(pixels.get(), pixels.get() + (as<usize>(extent.x) * as<usize>(extent.y) * 4));
        }
    }

    Picture difference = picture;
    u32 largest = 0;
    usize count = 0;
    if (right.extent == picture.extent) {
        for (usize i = 0; i < picture.pixels.size(); i += 4) {
            u32 of_pixel = 0;
            for (usize c = i; c < i + 3; ++c) {
                const u32 d = as<u32>(std::abs(as<int>(picture.pixels[c]) - as<int>(right.pixels[c])));
                of_pixel = std::max(of_pixel, d);
                constexpr u32 BRIGHTER = 16;  // Or nobody would see small ones.
                difference.pixels[c] = as<u8>(std::min(d * BRIGHTER, 255U));
            }
            largest = std::max(largest, of_pixel);
            count += of_pixel > tolerance ? 1 : 0;
        }
        if (count == 0 && picture.extent.x > 0) {
            return ::testing::AssertionSuccess();
        }
    }

    const Path out = testDir() / "pictures";
    std::filesystem::create_directories((out / name).parent_path());
    const auto save = [&](const Picture& what, const char* ending) {
        const Path path = out / (name + ending);
        std::error_code ec;
        std::filesystem::remove(path, ec);
        if (what.extent.x > 0) {
            std::ignore = savePng(path, Fmt::RGBA8, what.extent, what.pixels);
        }
        return path;
    };
    const Path is = save(picture, ".is.png");
    auto ret = ::testing::AssertionFailure();
    if (picture.extent.x == 0) {
        return ret << "There is no picture to compare with \"" << name << "\".";
    }
    if (right.extent.x == 0) {
        ret << "There is no picture " << right_file.string() << ".";
    } else if (right.extent != picture.extent) {
        ret << "\"" << name << "\" has " << picture.extent.x << "x" << picture.extent.y << " pixels, and should have " << right.extent.x << "x"
            << right.extent.y << ".";
        save(right, ".should_be.png");
    } else {
        ret << "\"" << name << "\" is another picture: " << count << " of " << picture.pixels.size() / 4 << " pixels differ by more than " << tolerance
            << ", at most by " << largest << " of 255.";
        save(right, ".should_be.png");
        ret << "\n  the difference, 16 times brighter: " << save(difference, ".difference.png").string();
    }
    return ret << "\n  drawn by " << Gpu::i().card().name() << ": " << is.string() << "\n  When it is right, copy it to " << right_file.string();
}

/// The last picture is the one in tests/pictures/<name>.png. Each color of each pixel may differ by `tolerance` of 255: 2 is right for most, because no two
/// drivers round alike. When a test fails, there are files with both pictures and with the difference, and the message says where. A new picture
/// comes about in the same way: let the test fail, look at the file, and copy it. The target needs MLE_PICTURES, the path of the folder.
#define EXPECT_PICTURE(name, tolerance) EXPECT_TRUE(isPicture(lastPicture(), MLE_PICTURES, name, tolerance))
