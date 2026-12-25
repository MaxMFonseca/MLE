#include <algorithm>
#include <string_view>
#include <vector>

#include "GraphTest.h"

// The random graphs have all kinds of passes. This is how they look in a renderer.
TEST(Pass, DepthPyramidAndAPictureOfIt) {
    constexpr u32 SIZE = 8;
    auto& gpu = Gpu::i();
    std::vector<f32> depths(usize{SIZE} * SIZE);
    std::ranges::generate(depths, [i = 0]() mutable { return as<f32>(i++) / 64.0F; });
    const auto scene_depth = unwrap(gpu.upload(ImageCI{.name = "Depth", .format = Fmt::D32F, .extent = {SIZE, SIZE}}, toBytes(depths)));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    ImageCI ci{.name = "Pyramid", .format = Fmt::RGBA16F, .extent = {SIZE / 2, SIZE / 2}, .mips = 3, .use = ImageUseFlagBits::STORAGE};
    const auto pyramid = unwrap(gpu.create(ci));
    ci = {.name = "Screen", .format = Fmt::RGBA16F, .extent = {3, 1}, .use = ImageUseFlagBits::TARGET};
    const auto screen = unwrap(gpu.create(ci));
    const auto half = Pipelines::i().add<HalfPC>(ComputeCI{.name = "Half", .shader = "shaders/half.comp"});
    const auto picture =
        Pipelines::i().add<CornersPC>(GraphicsCI{.name = "Picture", .vert = "shaders/corners.vert", .frag = "shaders/image.frag", .colors = {Fmt::RGBA16F}});

    GraphCache cache;
    runGraph(cache, [&](Graph& g) {
        const auto hiz = g.import(*pyramid);
        for (u32 mip = 0; mip < 3; ++mip) {
            const auto src = mip == 0 ? g.import(*scene_depth) : hiz.mip(mip - 1);
            const auto dst = hiz.mip(mip);
            g.compute("HiZ", mip).sample(src).write(dst).run([=](Pass& p) {
                p.dispatch(half, {.from = p.tex(src), .to = p.img(dst), .size = vec2f{dst.extent()}}, p.groups(dst));
            });
        }
        g.graphics("Picture").sample(hiz).color(g.import(*screen), Clear{}).run([=](Pass& p) {
            p.bind(picture);
            const auto show = [&](u32 mip, i32 x) {  // Its first pixel, in one pixel
                const auto corners = Gpu::i().frame().alloc<Corner>(6);
                std::ranges::copy(quad({-1, -1}, {1, 1}, {0.0F, 0.0F, p.tex(hiz.mip(mip)), NEAREST_CLAMP}), corners.cpu);
                p.push(CornersPC{.corners = corners.gpu});
                p.scissor({x, 0, 1, 1});
                p.draw(6);
            };
            show(2, 0);
            show(1, 1);
        });
    });

    const auto average = [&](u32 x, u32 y, u32 size) {  // Of a square of the depth
        return as<f32>((2 * ((y * SIZE) + x)) + ((size - 1) * (SIZE + 1))) / 2 / 64;
    };
    for (u32 mip = 0; mip < 3; ++mip) {
        const u32 size = 2U << mip;
        const u32 row = SIZE / size;
        const auto pixels = readHalves(*pyramid, mip);
        for (u32 i = 0; i < pixels.size(); ++i) {
            EXPECT_EQ(pixels[i].x, average(i % row * size, i / row * size, size)) << "mip " << mip << ", pixel " << i;
        }
    }
    const auto pixels = readHalves(*screen);
    EXPECT_EQ(pixels[0].x, average(0, 0, 8));
    EXPECT_EQ(pixels[1].x, average(0, 0, 4));
    EXPECT_EQ(pixels[2].x, 0.0F) << "nobody has drawn here";
}

// The most common mistake of all: a barrier is missing then, and nothing else says so.
TEST(PassDeathTest, UsesOnlyWhatItHasDeclared) {
    GraphCache cache;
    // A pass that declares some things, and uses them or others.
    const auto expect = [&](std::string_view message, void (*use)(Pass& p, const GraphImage& chain, const GraphBuffer& numbers, const GraphBuffer& other)) {
        const auto run = [&cache, use] {
            runGraph(cache, [&](Graph& g) {
                const auto chain = g.image("Chain", {.format = Fmt::RGBA8, .extent = {8, 8}, .mips = 4});
                const auto numbers = g.buffer("Numbers", 64);
                const auto other = g.buffer("Other", 64);
                g.compute("First").write(chain).write(numbers).write(other).run([](Pass&) {});
                g.compute("Blur", 2).sample(chain.mips(1, 2)).write(chain.mip(3)).write(chain.mip(0)).read(numbers).keep().run([=](Pass& p) {
                    use(p, chain, numbers, other);
                });
            });
        };
        expectCrash(run, message);
    };
    using Image = GraphImage;
    using Buffer = GraphBuffer;
    expect("pass 'Blur 2' uses 'Chain mip 0', but sample() or depthRead() is missing",
           [](Pass& p, const Image& chain, const Buffer&, const Buffer&) { (void)p.tex(chain.mip(0)); });
    expect("pass 'Blur 2' uses 'Chain', but sample() or depthRead() is missing",
           [](Pass& p, const Image& chain, const Buffer&, const Buffer&) { (void)p.tex(chain); });
    expect("pass 'Blur 2' uses 'Chain mip 1', but write() or readWrite() is missing",
           [](Pass& p, const Image& chain, const Buffer&, const Buffer&) { (void)p.img(chain.mip(1)); });
    expect("pass 'Blur 2' uses 'Other', but read(), write() or readWrite() is missing",
           [](Pass& p, const Image&, const Buffer&, const Buffer& other) { (void)p.addr(other); });
    expect("pass 'Blur 2' uses 'Other', but its declaration is missing",
           [](Pass& p, const Image&, const Buffer&, const Buffer& other) { (void)p.buffer(other); });
    expect("pass 'Blur 2' uses 'Numbers', but indirect() is missing",
           [](Pass& p, const Image&, const Buffer& numbers, const Buffer&) { p.dispatchIndirect(numbers); });
    expect("pass 'Blur 2' uses 'Numbers', but index() is missing", [](Pass& p, const Image&, const Buffer& numbers, const Buffer&) { p.indices(numbers); });
}

TEST(PassDeathTest, ImagesOfAnotherGraphAreNotItsOwn) {
    GraphCache cache;
    GraphImage old;
    const auto declare = [&](Graph& g) {
        const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {8, 8}});
        g.compute("Fill").write(image).keep().run([&old, image](Pass& p) {
            (void)p.img(old.extent() == image.extent() ? old : image);
            old = image;
        });
    };
    runGraph(cache, declare);
    expectCrash([&] { runGraph(cache, declare); }, "pass 'Fill' uses 'Image', but write() or readWrite() is missing");
}

TEST(PassDeathTest, ShadersWriteOneMipOfOneLayer) {
    GraphCache cache;
    const auto run = [&] {
        runGraph(cache, [](Graph& g) {
            const auto chain = g.image("Chain", {.format = Fmt::RGBA8, .extent = {8, 8}, .mips = 4});
            g.compute("Down").write(chain).keep().run([=](Pass& p) { (void)p.img(chain); });
        });
    };
    expectCrash(run, "pass 'Down' writes 'Chain': name one mip and one layer of it");
}
