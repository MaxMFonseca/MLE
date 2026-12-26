#include <algorithm>
#include <string_view>
#include <vector>

#include "GraphTest.h"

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
