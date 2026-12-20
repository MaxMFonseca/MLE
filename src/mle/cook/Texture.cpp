#include "Texture.h"

#include <bc7enc.h>
#include <spdlog/fmt/fmt.h>
#include <stb_dxt.h>
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <bit>
#include <memory>

#include "Builder.h"
#include "mle/core/Assert.h"

// This file has the optimiser in every build, see CMakeLists.txt.

namespace mle::cook {
namespace {
/// The curve of sRGB, whose exponent is 2.4. std::pow() would not give the same bits on every system.
constexpr f64 linearOf(f64 srgb) {
    if (srgb <= 0.04045) {
        return srgb / 12.92;
    }
    const f64 x = (srgb + 0.055) / 1.055;
    f64 root = 1.0;  // The fifth one, by Newton
    for (int i = 0; i < 32; ++i) {
        const f64 power = root * root * root * root;
        root -= ((power * root) - x) / (5.0 * power);
    }
    return x * x * root * root;
}

constexpr auto LINEAR = [] {
    std::array<f32, 256> ret{};
    for (usize i = 0; i < ret.size(); ++i) {
        ret[i] = as<f32>(linearOf(as<f64>(i) / 255.0));
    }
    return ret;
}();
/// From here on the next number is closer.
constexpr auto BORDERS = [] {
    std::array<f32, 256> ret{};
    for (usize i = 0; i < ret.size(); ++i) {
        ret[i] = i < 255 ? as<f32>(linearOf((as<f64>(i) + 0.5) / 255.0)) : inf<f32>();
    }
    return ret;
}();
/// Where to begin to look for the number
constexpr auto GUESSES = [] {
    std::array<u8, 4096> ret{};
    u8 number = 0;
    for (usize i = 0; i < ret.size(); ++i) {
        while (as<f32>(i) / as<f32>(ret.size()) >= BORDERS[number]) {
            ++number;
        }
        ret[i] = number;
    }
    return ret;
}();

/// Between the numbers of a picture and values that can be mixed
class Mixing final {
  public:
    explicit Mixing(const Options& options) :
        options_(options) {}

    [[nodiscard]] vec4f open(vec4u8 pixel) const {
        if (options_.use == TextureUse::COLOR) {
            const f32 alpha = as<f32>(pixel.a) / 255.0F;
            return vec4f{vec3f{LINEAR[pixel.r], LINEAR[pixel.g], LINEAR[pixel.b]} * weight(alpha), alpha};
        }
        const vec4f number = vec4f{pixel} / 255.0F;
        return options_.use == TextureUse::NORMAL ? (number * 2.0F) - 1.0F : number;
    }
    [[nodiscard]] vec4u8 close(vec4f mixed) const {
        if (options_.use == TextureUse::COLOR) {
            const vec3f color = vec3f{mixed} / (options_.premultiplied ? 1.0F : weight(mixed.a));
            return {toSrgb(color.r), toSrgb(color.g), toSrgb(color.b), number(mixed.a)};
        }
        if (options_.use == TextureUse::NORMAL) {
            const f32 length = glm::length(vec3f{mixed});
            const vec3f normal = length > 0.0F ? vec3f{mixed} / length : vec3f{0.0F, 0.0F, 1.0F};
            return {number((normal.x * 0.5F) + 0.5F), number((normal.y * 0.5F) + 0.5F), number((normal.z * 0.5F) + 0.5F), 255};
        }
        return {number(mixed.r), number(mixed.g), number(mixed.b), number(mixed.a)};
    }

  private:
    static u8 number(f32 v) { return as<u8>((v * 255.0F) + 0.5F); }
    /// What cannot be seen must not change the color of its neighbors. Only when nothing around can be seen, all count the same.
    [[nodiscard]] f32 weight(f32 alpha) const { return options_.premultiplied ? alpha : alpha + 0.001F; }

    Options options_;
};

struct Mixed {
    vec2u size{0};
    std::vector<vec4f> pixels;
};

/// Splits a pixel of a line with `from` pixels between the one or two of a shorter line with `to` that it is in, by area.
struct Share {
    usize first = 0;
    f32 in_first = 0.0F;
    f32 in_second = 0.0F;

    Share(u64 i, u64 from, u64 to) :
        first(as<usize>(i * to / from)) {
        const u64 begin = i * to;
        const u64 border = std::min(begin + to, (first + 1) * from);
        in_first = as<f32>(border - begin) / as<f32>(from);
        in_second = as<f32>(begin + to - border) / as<f32>(from);
    }
};

/// Every new pixel is the mean of what it covers. `row` gives the pixels of a row.
template <typename RowFn>
Mixed shrink(vec2u from, vec2u to, const RowFn& row) {
    Mixed ret{.size = to, .pixels = std::vector<vec4f>(usize{to.x} * to.y, vec4f{0.0F})};
    std::vector<Share> columns;
    columns.reserve(from.x);
    for (u32 x = 0; x < from.x; ++x) {
        columns.emplace_back(x, from.x, to.x);
    }
    std::vector<vec4f> line(usize{to.x} + 1);
    const auto add_line = [&](usize y, f32 part) {
        for (usize x = 0; part > 0.0F && x < to.x; ++x) {
            ret.pixels[(y * to.x) + x] += line[x] * part;
        }
    };
    for (u32 y = 0; y < from.y; ++y) {
        std::ranges::fill(line, vec4f{0.0F});
        const auto pixels = row(y);
        for (usize x = 0; x < from.x; ++x) {
            line[columns[x].first] += pixels[x] * columns[x].in_first;
            line[columns[x].first + 1] += pixels[x] * columns[x].in_second;
        }
        const Share share{y, from.y, to.y};
        add_line(share.first, share.in_first);
        add_line(share.first + 1, share.in_second);
    }
    return ret;
}

TextureFormat formatOf(vec2u size, const Options& options) {
    constexpr usize TINY = usize{64} * 64;  // Blocks are visible in small pictures, and save nothing.
    const bool is_color = options.use == TextureUse::COLOR;
    if (!options.compressed || usize{size.x} * size.y <= TINY) {
        return is_color ? TextureFormat::RGBA8_SRGB : TextureFormat::RGBA8;
    }
    switch (options.use) {
        case TextureUse::COLOR:
            return TextureFormat::BC7_SRGB;
        case TextureUse::NORMAL:
            return TextureFormat::BC5;
        case TextureUse::DATA:
            return TextureFormat::BC7;
        case TextureUse::MASK:
            return TextureFormat::BC4;
    }
    MLE_UNREACHABLE;
}

class Bc7 final {
  public:
    explicit Bc7(Quality quality) {
        [[maybe_unused]] static const bool READY = (bc7enc_compress_block_init(), true);  // Fills some tables
        bc7enc_compress_block_params_init(&params_);
        bc7enc_compress_block_params_init_linear_weights(&params_);
        const bool best = quality == Quality::BEST;
        params_.m_max_partitions_mode = best ? BC7ENC_MAX_PARTITIONS1 : 0;
        params_.m_uber_level = best ? BC7ENC_MAX_UBER_LEVEL : 0;
        params_.m_try_least_squares = best ? BC7ENC_TRUE : BC7ENC_FALSE;
        params_.m_mode_partition_estimation_filterbank = best ? BC7ENC_FALSE : BC7ENC_TRUE;
    }
    void encode(const std::array<vec4u8, 16>& pixels, u8* out) const { bc7enc_compress_block(out, pixels.data(), &params_); }

  private:
    bc7enc_compress_block_params params_{};
};

/// Appends a mip to the data of a texture.
void encode(const Picture& picture, TextureFormat format, const Bc7& bc7, Bytes& data) {
    const auto [width, height] = std::pair{picture.size.x, picture.size.y};
    if (format == TextureFormat::RGBA8 || format == TextureFormat::RGBA8_SRGB) {
        append(data, picture.pixels);
        return;
    }
    const usize block_size = format == TextureFormat::BC4 ? 8 : 16;
    const usize begin = as<usize>(aligned(data.size()));
    data.resize(begin + (((width + 3) / 4) * usize{(height + 3) / 4} * block_size));
    u8* out = data.data() + begin;
    for (u32 y = 0; y < height; y += 4) {
        for (u32 x = 0; x < width; x += 4, out += block_size) {
            std::array<vec4u8, 16> block{};
            for (u32 i = 0; i < 16; ++i) {  // The border goes on where the picture ends.
                block[i] = picture.pixels[(usize{std::min(y + (i / 4), height - 1)} * width) + std::min(x + (i % 4), width - 1)];
            }
            if (format == TextureFormat::BC4 || format == TextureFormat::BC5) {
                std::array<u8, 32> numbers{};
                const usize channels = block_size / 8;
                for (usize i = 0; i < 16; ++i) {
                    numbers[i * channels] = block[i].r;
                    numbers[(i * channels) + channels - 1] = channels == 1 ? block[i].r : block[i].g;
                }
                channels == 1 ? stb_compress_bc4_block(out, numbers.data()) : stb_compress_bc5_block(out, numbers.data());
            } else {
                bc7.encode(block, out);
            }
        }
    }
}
}  // namespace

u8 toSrgb(f32 linear) {
    const f32 x = std::clamp(linear, 0.0F, 1.0F);
    u8 ret = GUESSES[std::min(as<usize>(x * as<f32>(GUESSES.size())), GUESSES.size() - 1)];
    while (x >= BORDERS[ret]) {
        ++ret;
    }
    return ret;
}

std::expected<Picture, std::string> readPicture(std::span<const u8> bytes) {
    // stb_image knows more formats and takes many damaged files for one of these.
    constexpr std::array<u8, 8> PNG{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    constexpr std::array<u8, 3> JPEG{0xFF, 0xD8, 0xFF};
    const bool is_png = bytes.size() > 32 && std::ranges::equal(bytes.first(PNG.size()), PNG);
    const bool is_jpeg = bytes.size() > 32 && std::ranges::equal(bytes.first(JPEG.size()), JPEG);
    if (!is_png && !is_jpeg) {
        return std::unexpected("is neither a PNG nor a JPEG file");
    }
    const std::unexpected<std::string> failed{"is damaged, or a kind of PNG or JPEG that MLE cannot read"};
    const int size = as<int>(std::min<usize>(bytes.size(), max<int>()));
    vec2i extent{0};
    int channels = 0;
    if (stbi_info_from_memory(bytes.data(), size, &extent.x, &extent.y, &channels) == 0) {
        return failed;
    }
    if (const int longer = std::max(extent.x, extent.y); longer > as<int>(TextureInfo::MAX_SIZE)) {
        return std::unexpected(fmt::format("is {} x {} pixels large, but only {} are possible", extent.x, extent.y, TextureInfo::MAX_SIZE));
    }
    // Neither format can pack a picture better than this, so a wrong size in a damaged file does not take all the memory.
    constexpr std::array<u32, 8> PNG_CHANNELS{1, 1, 3, 1, 2, 1, 4, 1};  // For each type of color
    const u64 bits_per_pixel = is_png ? bytes[24] * PNG_CHANNELS[bytes[25] % PNG_CHANNELS.size()] : 8;
    if (as<u64>(extent.x) * as<u64>(extent.y) * bits_per_pixel / 8 > as<u64>(bytes.size()) * 1032) {
        return std::unexpected("is damaged: it is too short for its size");
    }
    // For each scan of a JPEG, however short it is, stb goes through the whole picture. Programs that write them make about ten.
    constexpr usize MAX_SCANS = 100;
    usize scans = 0;
    for (usize i = 1; is_jpeg && i < bytes.size(); ++i) {
        scans += bytes[i - 1] == 0xFF && bytes[i] == 0xDA ? 1 : 0;
    }
    if (scans > MAX_SCANS) {
        return std::unexpected(fmt::format("has {} scans, but only {} are possible", scans, MAX_SCANS));
    }
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{
        stbi_load_from_memory(bytes.data(), size, &extent.x, &extent.y, &channels, STBI_rgb_alpha), &stbi_image_free};
    if (!pixels) {
        return failed;
    }
    const auto* const begin = rAs<const vec4u8*>(pixels.get());
    return Picture{.size = vec2u{extent}, .pixels{begin, begin + (as<usize>(extent.x) * as<usize>(extent.y))}};
}

std::pair<TextureInfo, Bytes> cookTexture(const Picture& picture, const Options& options, Quality quality) {
    const Mixing mixing{options};
    const vec2u from = picture.size;
    const u32 longer = std::max(from.x, from.y);
    const auto size_for = [&](u32 max_size) {
        const auto side = [&](u32 s) { return as<u32>(((u64{s} * max_size) + (longer / 2)) / longer); };
        return longer <= max_size ? from : glm::max(vec2u{side(from.x), side(from.y)}, 1U);
    };

    TextureInfo info{.premultiplied = options.use == TextureUse::COLOR && options.premultiplied};
    const vec2u size = size_for(options.max_texture);
    info.width = size.x;
    info.height = size.y;
    info.mips = options.mips ? as<u32>(std::bit_width(std::max(size.x, size.y))) : 1;
    info.format = formatOf(size, options);

    // Only one row of the picture is open at a time, because all of them would take four times as much memory as the picture.
    std::vector<vec4f> opened(from.x);
    const auto row_of_picture = [&](usize y) {
        std::ranges::transform(std::span{picture.pixels}.subspan(y * from.x, from.x), opened.begin(), [&](vec4u8 pixel) { return mixing.open(pixel); });
        return std::span<const vec4f>{opened};
    };
    Mixed mixed;
    const auto row_of_mixed = [&](usize y) { return std::span<const vec4f>{mixed.pixels}.subspan(y * mixed.size.x, mixed.size.x); };

    const Bc7 bc7{quality};
    Bytes data;
    data.reserve(info.offset(info.mips));
    for (u32 mip = 0; mip < info.mips; ++mip) {
        Picture closed{.size = info.size(mip), .pixels = std::vector<vec4u8>(usize{info.size(mip).x} * info.size(mip).y)};
        const bool is_original = closed.size == from;
        if (!is_original) {
            mixed = mixed.pixels.empty() ? shrink(from, closed.size, row_of_picture) : shrink(mixed.size, closed.size, row_of_mixed);
        }
        for (usize y = 0; y < closed.size.y; ++y) {
            const auto row = is_original ? row_of_picture(y) : row_of_mixed(y);
            std::ranges::transform(row, closed.pixels.begin() + as<isize>(y * closed.size.x), [&](vec4f pixel) { return mixing.close(pixel); });
        }
        encode(closed, info.format, bc7, data);
    }
    return {info, std::move(data)};
}
}  // namespace mle::cook
