#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <functional>
#include <random>
#include <thread>

#include "Glb.h"
#include "mle/cook/Archive.h"
#include "mle/cook/Builder.h"

namespace {
using cook::ClipInfo;
using cook::File;
using cook::MeshInfo;
using cook::SkeletonInfo;
using cook::TextureInfo;

using Random = std::mt19937;

constexpr int COUNT = 10'000;

/// Changes up to three bytes. Now and then the end is missing too.
Bytes damaged(Bytes bytes, Random& random) {
    for (u32 left = 1 + (random() % 3); left > 0 && !bytes.empty(); --left) {
        bytes[random() % bytes.size()] = as<u8>(random());
    }
    if (random() % 10 == 0) {
        bytes.resize(random() % (bytes.size() + 1));
    }
    return bytes;
}

/// Puts something else in the place of a number.
std::string withOtherNumber(std::string text, Random& random) {
    constexpr std::array<std::string_view, 16> OTHERS{"0",     "1",          "-1",       "2",   "255",  "65536", "2147483647", "4294967295",
                                                      "1e999", "4294967296", "-1000000", "0.5", "1e30", "[]",    "nan",        "18446744073709551615"};
    const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    auto begin = random() % text.size();
    while (!is_digit(text[begin]) || text[begin - 1] == '"' || text[begin - 1] == '_') {
        begin = (begin + 1) % text.size();
    }
    auto end = begin;
    while (is_digit(text[end]) || text[end] == '.' || text[end] == '-') {
        ++end;
    }
    return text.replace(begin, end - begin, OTHERS.at(random() % OTHERS.size()));
}

/// Reads everything that a game would read. The address sanitizer sees whether something is outside of the file.
class Usage final {
  public:
    explicit Usage(const File& file) :
        file_(file) {
        for (const auto& part : file.parts()) {
            if (const auto data = file.data(part); !data.empty()) {  // Without the whole file, there is only the front.
                std::visit([&](const auto& info) { use(info, data); }, part.info);
            }
        }
        sums_ += std::bit_cast<u32>(sum_);  // So that the compiler does not leave out the reading.
    }

  private:
    void use(const MeshInfo& info, std::span<const u8> data) {
        const auto arrays = info.data(data);
        const usize joints = info.skeleton == cook::NONE ? 0 : std::get<SkeletonInfo>(file_.parts()[info.skeleton].info).joints.size();
        for (const auto& submesh : info.submeshes) {
            for (const auto& lod : submesh.lods) {
                for (const u16 index : arrays.indices.subspan(lod.first_index, lod.indices)) {
                    const usize v = submesh.first_vertex + index;
                    sum_ += arrays.positions[v].x + as<f32>(arrays.attributes[v].color.r);
                    EXPECT_TRUE(joints == 0 || arrays.skin[v].joints.w < joints);
                }
            }
        }
    }
    void use(const SkeletonInfo& info, std::span<const u8> data) { sum_ += info.data(data).rest.back().position.x + info.data(data).inverse_bind.back()[2].w; }
    void use(const ClipInfo& info, std::span<const u8> data) {
        std::vector<cook::Transform> pose(info.joints);
        for (const f32 time : {-1.0F, 0.0F, 0.5F, 1e30F}) {
            info.sample(info.data(data), time * info.duration, pose);
            sum_ += pose[0].position.x;
        }
    }
    void use(const TextureInfo& info, std::span<const u8> data) {
        for (u32 mip = 0; mip < info.mips; ++mip) {
            sum_ += as<f32>(data.subspan(info.offset(mip), info.bytes(mip)).back());
        }
    }
    void use(const cook::MaterialInfo& /*info*/, std::span<const u8> /*data*/) {}

    const File& file_;
    f32 sum_ = 0.0F;
    static inline std::atomic<u32> sums_;
};

/// Calls fn COUNT times with random numbers of its own, on some threads, because every thread may cook and read files.
void manyTimes(const std::function<void(Random&)>& fn) {
    std::atomic<u32> next = 0;
    const auto work = [&] {
        for (u32 seed = next++; seed < COUNT; seed = next++) {
            Random random{seed};
            fn(random);
        }
    };
    std::vector<std::thread> threads(std::clamp(std::thread::hardware_concurrency(), 2U, 8U));
    std::ranges::generate(threads, [&] { return std::thread{work}; });
    std::ranges::for_each(threads, &std::thread::join);
}
}  // namespace

/// Whatever is in the file of a stranger, cook() says what is wrong with it, or makes a file that can be used.
TEST(DamagedModels, Sources) {
    const auto original = orc(12, {20, 12});
    const std::vector<vec4u8> pixels(240, {200, 100, 50, 25});
    const std::vector<std::pair<std::string, Bytes>> pictures{{"orc.png", png({20, 12}, pixels)}, {"orc.jpg", jpeg({20, 12}, pixels)}};
    std::atomic<int> good = 0;
    std::atomic<int> bad = 0;
    manyTimes([&](Random& random) {
        Sources sources;
        std::string name = "orc.glb";
        switch (random() % 5) {
            case 0:
                sources.files[name] = damaged(original.bytes(), random);
                break;
            case 1: {
                const Bytes bin{original.bin.begin(), original.bin.end()};
                const auto other = damaged(bin, random);
                sources.files[name] = Glb::pack(original.json(), {other.begin(), other.end()});
                break;
            }
            case 2: {
                const auto& [picture, bytes] = pictures[random() % 2];
                name = picture;
                sources.files[name] = damaged(bytes, random);
                break;
            }
            default: {
                auto json = original.json();
                for (u32 left = 1 + (random() % 3); left > 0; --left) {
                    json = withOtherNumber(json, random);
                }
                sources.files[name] = Glb::pack(json, original.bin);
            }
        }
        const auto bytes_r = sources.cook(name);
        if (!bytes_r) {
            ++bad;
            EXPECT_TRUE(bytes_r.error().starts_with(name)) << bytes_r.error();
            return;
        }
        ++good;
        const auto file_r = File::open(*bytes_r);
        ASSERT_TRUE(file_r.has_value()) << file_r.error();
        const Usage usage{*file_r};
    });
    fmt::print("{} damaged sources: {} can be cooked, {} have an error\n", COUNT, good.load(), bad.load());
    EXPECT_TRUE(good > COUNT / 10 && bad > COUNT / 10) << "The damage has to be of all kinds";
}

TEST(DamagedModels, CookedFiles) {
    const auto original = Cooked{orc(12, {20, 12})};
    std::atomic<int> good = 0;
    std::atomic<int> bad = 0;
    manyTimes([&](Random& random) {
        Bytes bytes;
        if (random() % 4 == 0) {
            bytes = damaged(original.bytes, random);
        } else {
            // Somebody who knows the format can make the hashes right again.
            cook::Builder builder;
            const auto parts = original.file.parts();
            const auto broken = random() % parts.size();
            for (usize i = 0; i < parts.size(); ++i) {
                const auto data = original.file.data(parts[i]);
                Bytes copy{data.begin(), data.end()};
                auto info = parts[i].info;
                if (i == broken) {
                    copy = random() % 2 == 0 ? damaged(copy, random) : copy;
                    cook::Writer facts;
                    facts(info);
                    const auto other_facts = damaged(facts.bytes(), random);
                    cook::Reader reader{other_facts};
                    reader(info);
                }
                builder.add(parts[i].name, std::move(info), std::move(copy));
            }
            bytes = builder.finish(random(), cook::Quality::FAST, {{.name = "orc.glb", .hash = 1}});
        }
        const auto file_r = File::open(bytes);
        (file_r ? good : bad) += 1;
        if (file_r) {
            const Usage usage{*file_r};
        }
    });
    fmt::print("{} damaged cooked files: {} can be used, {} have an error\n", COUNT, good.load(), bad.load());
    EXPECT_TRUE(good > COUNT / 50 && bad > COUNT / 10) << "The damage has to be of all kinds";
}
