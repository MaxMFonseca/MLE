#include <algorithm>
#include <array>
#include <map>
#include <ranges>
#include <span>
#include <thread>

#include "AssetsTest.h"
#include "mle/utils/RNG.h"
#include "mle/utils/Stopwatch.h"

namespace {
/// Counts everything again, the slow way, and compares it with what Assets believes.
void expectRightBooks() {
    auto& assets = Assets::i();
    const std::scoped_lock lock{assets.mutex_};
    std::map<const assets::CardPart*, i64> users;
    usize unused = 0;
    const auto add = [&](const Asset& version) {
        for (const auto& part : version.on_card_) {
            ++users[part.get()];
        }
    };
    for (const auto& slots : assets.slots_) {
        for (const auto& [name, slot] : slots) {
            ASSERT_EQ(name, slot->name);
            std::ranges::for_each(slot->versions, [&](const auto& version) { add(*version); });
            ASSERT_EQ(assets.unused_.contains({slot->unused_since, slot.get()}), slot->unused_since != 0) << name;
            if (slot->unused_since != 0) {
                ASSERT_EQ(slot->handles, 0U) << name;
                ++unused;
            } else if (slot->handles == 0) {
                ASSERT_TRUE(slot->is_loading || slot->get()->state() == AssetState::FAILED) << name;
            }
        }
    }
    ASSERT_EQ(unused, assets.unused_.size());
    // Whoever is in one of these lists has to be there, and may not go before its turn.
    const auto expect_there = [&](const assets::Slot* slot) {
        const auto& slots = assets.slots_ | std::views::join | std::views::values;
        ASSERT_TRUE(std::ranges::contains(slots, slot, [](const auto& other) { return other.get(); }));
        ASSERT_TRUE(slot->is_loading) << slot->name;
        ASSERT_EQ(slot->unused_since, 0U) << slot->name;
    };
    std::ranges::for_each(assets.queue_, expect_there);
    std::ranges::for_each(assets.for_main_, expect_there);
    std::ranges::for_each(assets.no_room_, expect_there);
    std::ranges::for_each(assets.arriving_, expect_there, &Assets::Arriving::slot);
    std::ranges::for_each(assets.arriving_, [&](const auto& arriving) { add(*arriving.version); });
    u64 bytes = 0;
    for (const auto& [key, part] : assets.on_card_) {
        ASSERT_EQ(key, std::pair(part->hash, part->skipped));
        ASSERT_GE(part.use_count(), 1 + std::max<i64>(users[part.get()], 1)) << "Jobs may have more, but nothing is left over.";
        bytes += part->bytes;
    }
    ASSERT_EQ(bytes, assets.used_);
}

/// One of those of the next test. It may be broken then, or better than before.
void changeSomeFile(AssetsTest& test, RNG& rng) {
    const auto which = rng.rngu(0, 11);
    switch (rng.rngu(0, 4)) {
        case 0:
            test.writePicture(fmt::format("{}.png", which), {which * 20, 0, 0, 255}, {rng.rngu(1, 200), 100});
            break;
        case 1:
            test.writeRaw(fmt::format("{}.png", which), GREEN, {rng.rngu(1, 50), 10});
            break;
        case 2:
            test.writeModel(fmt::format("orc{}.glb", which), orc(as<u16>(rng.rngu(3, 20)), {16, 16}));
            break;
        case 3:
            test.files_.write(fmt::format("orc{}.glb.cooked", which), "Broken");
            break;
        default:
            test.files_.write(fmt::format("materials/{}.lua", which % 6), which < 3 ? "return {" : fmt::format("return {{ metallic = 0.{} }}", which));
    }
}
}  // namespace

// Everything at once: four threads of a game that load, copy, drop and use handles with good and bad names, while pictures go on, files change
// and the memory is much too small.
TEST_F(AssetsTest, FourThreadsWithRandomNamesWhileFramesRun) {
    constexpr usize THREADS = 4;
    constexpr int EACH = 10'000 / THREADS;
    std::vector<std::string> names{"nothing.glb", "nothing.glb#Orc", "nothing.png", "orc0.glb#Nobody", "orc0.glb#Orc#Orc", "", "#", "raw.png"};
    files_.write("raw.png", "This is no picture.");
    for (int i = 0; i < 6; ++i) {
        names.push_back(fmt::format("materials/{}", i));
        files_.write(names.back() + ".lua", fmt::format(R"(return {{ from = "{}", base_color = "{}.png" }})",
                                                        i % 2 == 0 ? "orc1.glb#Skin" : fmt::format("materials/{}", (i + 1) % 6), i));
    }
    for (int i = 0; i < 12; ++i) {
        const auto file = fmt::format("orc{}.glb", i);
        auto cooked = writeModel(file, orc(as<u16>(10 + i), {32, 32}));
        if (i % 4 == 0) {
            const auto& part = *cooked.part<cook::MeshInfo>();
            cooked.bytes[as<usize>(part.offset + 5)] ^= 1U;
            write(file, cooked.bytes);
        }
        for (const auto* const part : {"", "#Orc", "#Bow", "#baseColor", "#normal", "#Skin"}) {
            names.push_back(file + part);
        }
        names.push_back(fmt::format("{}.png", i));
        writePicture(names.back(), {i, 0, 0, 255}, {200, 200});
    }
    tell();
    auto& assets = Assets::i();
    ASSERT_EQ(assets.memory_setting_.set(1), Result::OK);
    const u64 before = usedOnCard();
    const Log log;
    {
        std::atomic<usize> running = THREADS;
        std::atomic<u32> ready = 0;
        std::array<std::jthread, THREADS> threads;
        for (usize thread = 0; thread < THREADS; ++thread) {
            threads.at(thread) = std::jthread([&, thread] {
                threads::setCurrent(ThreadRole::WORKER, "Game");
                RNG rng{thread};
                std::vector<ModelHnd> models(20);
                std::vector<ClipHnd> clips(20);
                std::vector<TextureHnd> textures(20);
                std::vector<MaterialHnd> materials(20);
                std::vector<cook::Transform> pose(4);
                for (int i = 0; i < EACH || (ready < 1000 && i < 100 * EACH); ++i) {
                    const auto& name = names[rng.rngu(0, names.size() - 1)];
                    const AssetOptions options{.urgent = rng.rngu(0, 9) == 0};
                    const usize at = rng.rngu(0, 19);
                    models[at] = assets.model(name, options);
                    clips[at] = assets.clip(name, options);
                    textures[at] = assets.texture(name, options);
                    materials[at] = assets.material(name, options);
                    models[rng.rngu(0, 19)] = models[rng.rngu(0, 19)];
                    textures[rng.rngu(0, 19)] = {};
                    ready += (models[at].ready() ? 1U : 0U) + (textures[at].ready() ? 1U : 0U);
                    ASSERT_EQ(materials[at]->look().pictures.size(), 4U);
                    f32 sum = models[at]->bounds().max().x + clips[at]->duration() + as<f32>(textures[at]->size().x);
                    clips[at]->sample(0.5F, pose);
                    for (const auto& matrix : models[at]->inverseBind()) {
                        sum += matrix[0].x;
                    }
                    ASSERT_GT(sum + pose[1].scale.x, 0.0F);
                    if (i % 100 == 0) {
                        const auto group = assets.group(std::span{names}.subspan(rng.rngu(0, names.size() - 5), 5));
                        ASSERT_LE(group.progress(), 1.0F);
                    }
                }
                --running;
            });
        }
        RNG rng{99};
        for (int i = 0; running > 0; ++i) {
            if (i % 5 == 0) {
                changeSomeFile(*this, rng);
                tell();
            }
            frame([&](GpuFrame&) {
                const auto model = assets.model("orc1.glb#Orc");
                std::ranges::for_each(model->geometry().mesh->submeshes,
                                      [&](const auto& submesh) { ASSERT_LT(model->material(submesh.material).index(), assets.material_data_.size()); });
                ASSERT_NE(model->geometry().positions, 0U);
                ASSERT_EQ(model->geometry().skin != 0, model.ready());
            });
            expectRightBooks();
        }
        EXPECT_GE(ready, 1000U) << "Nobody has seen anything.";
    }
    settle();
    expectRightBooks();
    // The only handles are those that assets have to each other.
    std::map<const assets::Slot*, u32> handles;
    for (const auto& [name, slot] : assets.slots_ | std::views::join) {
        for (const auto& need : slot->versions | std::views::transform([](const auto& version) { return std::span{version->needs_}; }) | std::views::join) {
            ++handles[need.slot_];
        }
    }
    for (const auto& [name, slot] : assets.slots_ | std::views::join) {
        EXPECT_EQ(slot->handles, handles[slot.get()]) << name;
    }
    EXPECT_EQ(count(log.text(), R"(there is no file "nothing.glb")"), 1U);
    EXPECT_LE(assets.memory().used, assets.memory().limit);
    EXPECT_EQ(assets.on_its_way_, 0U);
    // Without the stand-ins of this service, and with those of the next one, nothing may be left on the card.
    assets_.reset();
    assets_.emplace();
    EXPECT_EQ(usedOnCard(), before);
}

// A zone with 300 models and 1,000 pictures. The numbers are only to look at.
TEST_F(AssetsTest, TimeForManyNames) {
    constexpr int MODELS = 300;
    constexpr int PICTURES = 1000;
    std::vector<std::string> models;
    std::vector<std::string> pictures;
    const auto model = Sources{.files = {{"orc.glb", orc(10, {16, 16}).bytes()}}}.cook("orc.glb").value();
    for (int i = 0; i < MODELS; ++i) {
        models.push_back(fmt::format("enemies/orc{}.glb#Orc", i));
        write(fmt::format("enemies/orc{}.glb", i), model);
    }
    for (int i = 0; i < PICTURES; ++i) {
        pictures.push_back(fmt::format("icons/{}.png", i));
        writePicture(pictures.back(), {i / 256, i % 256, 0, 255}, {64, 64});
    }
    tell();
    for (const bool is_prepared : {false, true}) {
        assets_.reset();
        assets_.emplace();
        auto& assets = Assets::i();
        if (is_prepared) {
            const auto facts = assets.prepare(models);
            waitForJobs();
        }
        std::vector<ModelHnd> model_hnds;
        std::vector<TextureHnd> texture_hnds;
        const Stopwatch time;
        std::ranges::transform(models, std::back_inserter(model_hnds), [&](const auto& name) { return assets.model(name); });
        const f32 for_models = time.elapsedMSFloat();
        std::ranges::transform(pictures, std::back_inserter(texture_hnds), [&](const auto& name) { return assets.texture(name); });
        const f32 for_all = time.elapsedMSFloat();
        settle();
        MLE_I("{} models: {:.2f} ms, {} pictures: {:.2f} ms on the main thread {} prepared facts. Everything is ready after {:.0f} ms", MODELS, for_models,
              PICTURES, for_all - for_models, is_prepared ? "with" : "without", time.elapsedMSFloat());
        EXPECT_TRUE(std::ranges::all_of(model_hnds, &ModelHnd::ready));
        EXPECT_TRUE(std::ranges::all_of(texture_hnds, &TextureHnd::ready));
    }
}
