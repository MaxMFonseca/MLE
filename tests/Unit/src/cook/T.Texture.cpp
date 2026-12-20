#include <bc7decomp.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <random>

#include "Glb.h"

namespace {
using cook::TextureFormat;
using cook::TextureInfo;

/// The eight numbers of a BC4 block, and which one each pixel has
std::array<u8, 16> decodeBc4(const u8* block) {
    std::array<int, 8> numbers{block[0], block[1]};
    const bool has_six = numbers[0] > numbers[1];
    for (int i = 2; i < 8; ++i) {
        const int steps = has_six ? 7 : 5;
        numbers.at(as<usize>(i)) = i - 1 < steps ? (((steps - i + 1) * numbers[0]) + ((i - 1) * numbers[1])) / steps : i == 6 ? 0 : 255;
    }
    u64 bits = 0;
    std::memcpy(&bits, block + 2, 6);
    std::array<u8, 16> ret{};
    for (usize i = 0; i < 16; ++i) {
        ret.at(i) = as<u8>(numbers.at((bits >> (i * 3)) & 7U));
    }
    return ret;
}

/// The pixels of a mip as a shader reads them, before anything is done with sRGB
std::vector<vec4u8> pixelsOf(const Cooked& cooked, u32 mip = 0) {
    const auto& info = cooked.info<TextureInfo>();
    const auto* const part = cooked.part<TextureInfo>();
    const auto data = cooked.file.data(*part).subspan(info.offset(mip), info.bytes(mip));
    const vec2u size = info.size(mip);
    std::vector<vec4u8> ret(usize{size.x} * size.y);
    if (info.format == TextureFormat::RGBA8 || info.format == TextureFormat::RGBA8_SRGB) {
        std::memcpy(ret.data(), data.data(), data.size());
        return ret;
    }
    const usize block_size = info.format == TextureFormat::BC4 ? 8 : 16;
    for (u32 y = 0; y < size.y; ++y) {
        for (u32 x = 0; x < size.x; ++x) {
            const u8* const block = data.data() + (((usize{y / 4} * ((size.x + 3) / 4)) + (x / 4)) * block_size);
            const usize i = (y % 4 * 4) + (x % 4);
            auto& pixel = ret[(usize{y} * size.x) + x];
            if (info.format == TextureFormat::BC4 || info.format == TextureFormat::BC5) {
                pixel = {decodeBc4(block)[i], info.format == TextureFormat::BC5 ? decodeBc4(block + 8)[i] : 0, 0, 255};
            } else {
                std::array<bc7decomp::color_rgba, 16> colors;
                EXPECT_TRUE(bc7decomp::unpack_bc7(block, colors.data()));
                const auto& c = colors.at(i);
                pixel = {c.r, c.g, c.b, c.a};
            }
        }
    }
    return ret;
}

/// By the formula of the standard
f32 toLinear(u8 srgb) {
    const f32 s = as<f32>(srgb) / 255.0F;
    return s <= 0.04045F ? s / 12.92F : std::pow((s + 0.055F) / 1.055F, 2.4F);
}
int toSrgb(f32 linear) {
    return as<int>(std::lround(255.0F * (linear <= 0.0031308F ? linear * 12.92F : (1.055F * std::pow(linear, 1.0F / 2.4F)) - 0.055F)));
}

std::vector<vec4u8> paint(vec2u size, const std::function<vec4u8(u32 x, u32 y)>& pixel) {
    std::vector<vec4u8> ret;
    for (u32 y = 0; y < size.y; ++y) {
        for (u32 x = 0; x < size.x; ++x) {
            ret.push_back(pixel(x, y));
        }
    }
    return ret;
}

Cooked cookPicture(vec2u size, const std::vector<vec4u8>& pixels, std::string_view settings = "", cook::Quality quality = cook::Quality::FAST) {
    Sources sources{.files = {{"a.png", png(size, pixels)}}};
    sources.write("a.png.lua", fmt::format("return {{ {} }}", settings));
    return Cooked{sources.cook("a.png", {}, quality)};
}

/// Soft colors with a hard edge, and a transparency that has nothing to do with them
vec4u8 leaf(u32 x, u32 y) {
    const auto wave = [](f32 v) { return as<u8>(127.5F + (110.0F * std::sin(v))); };
    const f32 u = as<f32>(x) * 0.09F;
    const f32 v = as<f32>(y) * 0.07F;
    return (x + (2 * y)) % 97 < 30 ? vec4u8{30, 90, 20, wave(u - v)} : vec4u8{wave(u), wave(v), wave(u + v), wave(v * 0.5F)};
}

/// How close two pictures are, in decibels. Fifty cannot be seen, thirty can.
f32 closeness(const std::vector<vec4u8>& a, const std::vector<vec4u8>& b) {
    f64 sum = 0.0;
    for (usize i = 0; i < a.size(); ++i) {
        const vec4f d = vec4f{a[i]} - vec4f{b[i]};
        sum += as<f64>(glm::dot(d, d));
    }
    return as<f32>(10.0 * std::log10(255.0 * 255.0 * 4.0 * as<f64>(a.size()) / std::max(sum, 1e-9)));
}
}  // namespace

/// A black and white checker is as bright as half of white, and that is 188 in sRGB, not 128.
TEST(CookTexture, MipsAreMixedInLinearLight) {
    const auto checker = paint({8, 8}, [](u32 x, u32 y) { return (x + y) % 2 == 0 ? vec4u8{255} : vec4u8{0, 0, 0, 255}; });
    const auto cooked = cookPicture({8, 8}, checker);
    const auto& info = cooked.info<TextureInfo>();
    ASSERT_EQ(info.mips, 4U);
    EXPECT_EQ(pixelsOf(cooked, 0), checker);
    for (u32 mip = 1; mip < 4; ++mip) {
        for (const auto pixel : pixelsOf(cooked, mip)) {
            EXPECT_EQ(pixel, vec4u8(188, 188, 188, 255));
        }
    }
    const auto as_data = cookPicture({8, 8}, checker, "use = \"data\"");
    EXPECT_EQ(pixelsOf(as_data, 3)[0], vec4u8(128, 128, 128, 255)) << "Numbers are no light.";
}

/// Every pixel counts for its area, also when a side is odd.
TEST(CookTexture, TheLastMipIsTheMeanOfAll) {
    std::mt19937 random{1};  // NOLINT(bugprone-random-generator-seed) Every run is the same.
    for (const vec2u size : {vec2u{5, 3}, vec2u{1, 9}, vec2u{31, 17}, vec2u{64, 1}}) {
        const auto pixels = paint(size, [&](u32, u32) { return vec4u8{random(), random(), random(), 255}; });
        const auto cooked = cookPicture(size, pixels);
        vec3f mean{0.0F};
        for (const auto& p : pixels) {
            mean += vec3f{toLinear(p.r), toLinear(p.g), toLinear(p.b)} / as<f32>(pixels.size());
        }
        const auto& info = cooked.info<TextureInfo>();
        EXPECT_EQ(info.size(info.mips - 1), vec2u(1, 1));
        const auto last = pixelsOf(cooked, info.mips - 1)[0];
        for (glm::length_t i = 0; i < 3; ++i) {
            EXPECT_NEAR(last[i], toSrgb(mean[i]), 1) << fmt::format("{}", size);
        }
    }
}

/// Drawing a small version of a picture looks like the small version of the drawn picture, whatever is behind it and whatever color the
/// pixels have that nobody sees.
TEST(CookTexture, PremultipliedEdgesHaveNoLines) {
    constexpr vec2u SIZE{64, 64};
    const auto disc = paint(SIZE, [](u32 x, u32 y) {
        const f32 distance = glm::distance(vec2f{x, y}, vec2f{30.3F, 33.1F});
        const auto alpha = as<u8>(std::clamp(26.0F - distance, 0.0F, 1.0F) * 255.0F);
        return alpha > 0 ? vec4u8{250, 240, 200, alpha} : vec4u8{0, 255, 0, 0};
    });
    const auto cooked = cookPicture(SIZE, disc);
    const auto& info = cooked.info<TextureInfo>();
    EXPECT_TRUE(info.premultiplied);
    for (const f32 behind : {0.0F, 1.0F}) {
        for (u32 mip = 0; mip < info.mips; ++mip) {
            const auto small = pixelsOf(cooked, mip);
            const u32 step = 1U << mip;
            for (u32 i = 0; i < small.size(); ++i) {
                vec3f expected{0.0F};
                for (u32 k = 0; k < step * step; ++k) {
                    const auto p = disc[((((i / (SIZE.x / step)) * step) + (k / step)) * SIZE.x) + ((i % (SIZE.x / step)) * step) + (k % step)];
                    const f32 alpha = as<f32>(p.a) / 255.0F;
                    expected += ((vec3f{toLinear(p.r), toLinear(p.g), toLinear(p.b)} * alpha) + (behind * (1.0F - alpha))) / as<f32>(step * step);
                }
                const auto p = small[i];
                const auto actual = vec3f{toLinear(p.r), toLinear(p.g), toLinear(p.b)} + (behind * (1.0F - (as<f32>(p.a) / 255.0F)));
                EXPECT_LT(glm::distance(actual, expected), 0.012F) << "mip " << mip << " pixel " << i;
            }
        }
    }
}

/// The same for a picture that is not multiplied: what nobody sees must not color its neighbors.
TEST(CookTexture, HiddenColorsStayHidden) {
    const auto pixels = paint({32, 32}, [](u32 x, u32 y) { return (x * x) + (y * y) < 500 ? vec4u8{200, 100, 50, 255} : vec4u8{0, 255, 0, 0}; });
    const auto cooked = cookPicture({32, 32}, pixels, "premultiplied = false");
    for (u32 mip = 0; mip < cooked.info<TextureInfo>().mips; ++mip) {
        for (const auto pixel : pixelsOf(cooked, mip)) {
            if (pixel.a > 10) {
                EXPECT_TRUE(std::abs(pixel.r - 200) <= 2 && std::abs(pixel.g - 100) <= 2 && std::abs(pixel.b - 50) <= 2) << fmt::format("{}", pixel);
            }
        }
    }
}

TEST(CookTexture, CompressedPicturesLookTheSame) {
    constexpr vec2u SIZE{130, 98};  // No multiple of four
    const auto picture = paint(SIZE, leaf);
    const auto fast = cookPicture(SIZE, picture, "premultiplied = false");
    const auto best = cookPicture(SIZE, picture, "premultiplied = false", cook::Quality::BEST);
    EXPECT_EQ(fast.info<TextureInfo>().format, TextureFormat::BC7_SRGB);
    EXPECT_GT(closeness(pixelsOf(fast), picture), 38.0F);
    EXPECT_GT(closeness(pixelsOf(best), picture), closeness(pixelsOf(fast), picture) + 0.5F);

    const auto mask = cookPicture(SIZE, picture, "use = \"mask\"");
    EXPECT_EQ(mask.info<TextureInfo>().format, TextureFormat::BC4);
    f32 worst = 0.0F;
    const auto numbers = pixelsOf(mask);
    for (usize i = 0; i < picture.size(); ++i) {
        worst = std::max(worst, std::abs(as<f32>(numbers[i].r) - as<f32>(picture[i].r)));
    }
    EXPECT_LT(worst, 20.0F);
}

TEST(CookTexture, NormalsStayOneUnitLong) {
    constexpr vec2u SIZE{128, 128};
    const auto normal_at = [](u32 x, u32 y) { return glm::normalize(vec3f{0.6F * std::sin(as<f32>(x) * 0.2F), 0.6F * std::cos(as<f32>(y) * 0.13F), 1.0F}); };
    const auto pack = [](vec3f n) { return vec4u8{glm::round(vec4f{(n * 0.5F) + 0.5F, 1.0F} * 255.0F)}; };
    const auto cooked = cookPicture(SIZE, paint(SIZE, [&](u32 x, u32 y) { return pack(normal_at(x, y)); }), "use = \"normal\"");
    EXPECT_EQ(cooked.info<TextureInfo>().format, TextureFormat::BC5);
    const auto pixels = pixelsOf(cooked);
    f32 sum = 0.0F;
    for (u32 i = 0; i < pixels.size(); ++i) {
        const vec2f xy = (vec2f{pixels[i]} / 255.0F * 2.0F) - 1.0F;
        const vec3f n{xy, std::sqrt(std::max(1.0F - glm::dot(xy, xy), 0.0F))};
        sum += std::acos(std::min(glm::dot(n, normal_at(i % SIZE.x, i / SIZE.x)), 1.0F));
    }
    EXPECT_LT(glm::degrees(sum / as<f32>(pixels.size())), 0.6F) << "On average";

    // Half of the pixels lean to the left and half to the right, so the mean one goes up, and is not shorter for that.
    const auto roof = cookPicture({2, 2}, paint({2, 2}, [&](u32 x, u32) { return pack(glm::normalize(vec3f{x == 0 ? -1 : 1, 0, 1})); }), "use = \"normal\"");
    EXPECT_EQ(pixelsOf(roof, 1)[0], vec4u8(128, 128, 255, 255));
}

TEST(CookTexture, SettingsDecideAboutSizeAndFormat) {
    constexpr vec2u SIZE{300, 100};
    const auto picture = paint(SIZE, leaf);
    const auto small = cookPicture(SIZE, picture, "max_texture = 128");
    const auto& info = small.info<TextureInfo>();
    EXPECT_EQ(vec3u(info.width, info.height, info.mips), vec3u(128, 43, 8));
    const auto plain = cookPicture(SIZE, picture, "format = \"rgba8\", mips = false, premultiplied = false");
    EXPECT_EQ(plain.info<TextureInfo>().format, TextureFormat::RGBA8_SRGB);
    EXPECT_EQ(plain.info<TextureInfo>().mips, 1U);
    EXPECT_EQ(pixelsOf(plain), picture) << "Then nothing changes at all.";
}

TEST(CookTexture, BrokenPicturesAreErrors) {
    const auto good = png({40, 40}, paint({40, 40}, leaf));
    const auto error = [](Bytes bytes) { return Sources{.files = {{"ui/a.png", std::move(bytes)}}}.error("ui/a.png"); };
    EXPECT_EQ(error(good), "nothing");
    EXPECT_EQ(error({good.begin(), good.begin() + 500}), "ui/a.png is damaged, or a kind of PNG or JPEG that MLE cannot read");
    EXPECT_EQ(error({}), "ui/a.png is neither a PNG nor a JPEG file");
    EXPECT_EQ(error(Bytes(100, 'x')), "ui/a.png is neither a PNG nor a JPEG file");
    auto large = good;
    large[18] = 0x80;  // 32,808 pixels wide
    EXPECT_EQ(error(large), "ui/a.png is 32808 x 40 pixels large, but only 8192 are possible");
    large[18] = 0x1F;
    large[22] = 0x1F;  // 250 MB
    EXPECT_EQ(error(large), "ui/a.png is damaged: it is too short for its size");
}

TEST(CookTexture, ReadsJpegFiles) {
    const std::vector<vec4u8> red(1024, vec4u8{200, 30, 10, 255});
    const Cooked cooked{Sources{.files = {{"photo.JPG", jpeg({32, 32}, red)}}}.cook("photo.JPG")};
    EXPECT_GT(closeness(pixelsOf(cooked), red), 35.0F);
}

/// A JPEG can say that there is another small improvement for its picture, again and again, and each one takes as long as the whole picture.
TEST(CookTexture, JpegFilesWithManyScansAreRefused) {
    const auto error = [](usize improvements) {
        const auto part = [](u8 type, const Bytes& content) {
            Bytes ret{0xFF, type, 0, as<u8>(content.size() + 2)};
            ret.insert(ret.end(), content.begin(), content.end());
            return ret;
        };
        Bytes numbers(65, 1);
        numbers[0] = 0;
        Bytes jpeg{0xFF, 0xD8};
        std::vector<Bytes> parts{part(0xDB, numbers), part(0xC2, {8, 0, 8, 0, 8, 1, 1, 0x11, 0})};  // 8 x 8 pixels, progressive
        for (const u8 table : {0x00, 0x10}) {
            Bytes code(18);
            code[0] = table;
            code[1] = 1;
            parts.push_back(part(0xC4, code));
        }
        for (usize i = 0; i <= improvements; ++i) {
            parts.push_back(part(0xDA, i == 0 ? Bytes{1, 1, 0, 0, 0, 0} : Bytes{1, 1, 0, 1, 63, 0}));
            parts.back().push_back(0);
        }
        parts.push_back({0xFF, 0xD9});
        std::ranges::for_each(parts, [&](const Bytes& p) { jpeg.insert(jpeg.end(), p.begin(), p.end()); });
        return Sources{.files = {{"a.jpg", jpeg}}}.error("a.jpg");
    };
    EXPECT_EQ(error(99), "nothing");
    EXPECT_EQ(error(100), "a.jpg has 101 scans, but only 100 are possible");
}
