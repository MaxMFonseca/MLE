#pragma once

#include <chrono>
#include <cstring>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "TestUtils.h"
#include "mle/gpu/Commands.h"
#include "mle/gpu/Gpu.h"
#include "mle/gpu/Pipelines.h"
#include "mle/gpu/Readback.h"
#include "shaders/test.h"

// Main.cpp starts one Gpu and one Pipelines for all tests, and each message of the validation layer fails the running test.
// The thread of the tests plays the render thread.

/// For waits that have to end well. A slow computer is no mistake, and CTest stops a test that hangs.
constexpr auto FOREVER = 1h;

/// For a mistake on purpose: it has made this message, and no other. The id can be a part of the whole one.
void expectMessage(std::string_view id);

/// f ends the program, and this text is in the crash report.
void expectCrash(const std::function<void()>& f, std::string_view text);

/// Stops the Gpu of all tests, and Pipelines, until the end of the scope. So a test can start its own.
class WithoutGpu final {
  public:
    MLE_NO_COPY_MOVE(WithoutGpu)
    WithoutGpu();
    ~WithoutGpu();
};

/// A whole frame. record(frame) runs between beginFrame() and endFrame().
template <typename F>
GpuPoint runFrame(F&& record, std::span<const vk::SemaphoreSubmitInfo> wait = {}) {
    check(Gpu::i().beginFrame(FOREVER));
    std::forward<F>(record)(Gpu::i().frame());
    return unwrap(Gpu::i().endFrame(wait));
}
/// So many empty frames that everything that was destroyed before is really gone.
void runFrames();
/// Until the card has all uploads in its queues. waitUploads() also waits until it has done them.
void waitForSubmits();

/// Keeps the card from beginning a frame that waits for it.
class Brake final {
  public:
    MLE_NO_COPY_MOVE(Brake)
    Brake();
    ~Brake();

    [[nodiscard]] vk::SemaphoreSubmitInfo wait() const { return {.semaphore = semaphore_, .value = 1, .stageMask = vk::PipelineStageFlagBits2::eAllCommands}; }
    void release();

  private:
    vk::Semaphore semaphore_;
    bool released_ = false;
};

/// Calls f before each submit, on the thread that submits. The driver only gets the work when f returns eSuccess.
class OnSubmit final {
  public:
    MLE_NO_COPY_MOVE(OnSubmit)
    explicit OnSubmit(std::function<vk::Result(const vk::SubmitInfo2&)> f);
    ~OnSubmit();
};

/// Bytes that look random. The same seed always gives the same ones, and other seeds give others.
std::span<const u8> testBytes(u64 seed, u64 size);
/// The same for a whole image. In a D32F all values are from 0 to 1, because Vulkan wants that.
Bytes testPixels(u64 seed, const ImageCI& ci);

bool same(std::span<const u8> a, std::span<const u8> b);
void expectBytes(const Buffer& buffer, std::span<const u8> bytes);
/// All mips and layers
void expectPixels(const Image& image, std::span<const u8> pixels);

/// What a shader has written into a buffer or a part of an image
template <typename T>
std::vector<T> readValues(const auto&... from) {
    const auto bytes = unwrap(readback(from...));
    std::vector<T> ret(bytes.size() / sizeof(T));
    std::memcpy(ret.data(), bytes.data(), ret.size() * sizeof(T));
    return ret;
}

using PixelFn = std::function<vec4f(u32 x, u32 y, u32 mip, u32 layer)>;
/// An image in RGBA16F that is ready. Every pixel says where it is: x, y, mip, layer. Or something else.
ImageHnd halfImage(ImageCI ci, const PixelFn& pixel = [](u32 x, u32 y, u32 mip, u32 layer) { return vec4f(x, y, mip, layer); });
/// The pixels of such an image, row by row
std::vector<vec4f> readHalves(const Image& image, u32 mip = 0, u32 layer = 0);

/// What probe.comp reads. All of them in one frame, and each through another number.
std::vector<vec4f> probe(const std::vector<Probe>& probes);

/// Everything before it has to be finished, and the image or one of its mips gets another layout.
void transition(vk::CommandBuffer cmd, const Image& image, vk::ImageLayout from, vk::ImageLayout to, std::optional<u32> mip = {});

/// Images that a test draws into: colors in RGBA16F, and depth when it wants some.
class Canvas final {
  public:
    explicit Canvas(vec2u size, usize colors = 1, bool depth = false);

    /// Clears everything and runs record(cmd), in a frame of its own. Viewport and scissor are the whole size. Without a depth to clear with,
    /// the depth from before is only read.
    void draw(const std::function<void(Commands&)>& record, const vec4f& clear_color = {}, std::optional<f32> clear_depth = 0.0F) const;
    [[nodiscard]] std::vector<vec4f> pixels(usize color = 0) const { return readHalves(*colors_.at(color)); }
    [[nodiscard]] vec4f pixel(vec2u at, usize color = 0) const { return pixels(color).at((at.y * size_.x) + at.x); }
    [[nodiscard]] std::vector<f32> depths() const { return readValues<f32>(*depth_); }
    [[nodiscard]] TexId depthTex() const { return depth_->tex(); }

  private:
    vec2u size_;
    std::vector<ImageHnd> colors_;
    ImageHnd depth_;
};

/// Two triangles for corners.vert, with the front to the camera. The screen goes from -1, -1 at the top left to 1, 1.
std::vector<Corner> quad(vec2f from, vec2f to, const vec4f& color, f32 depth = 0.5F);

/// Files of a mod that come, change and go while the program runs, until the end of the scope. The mod "bob" lies above "ann".
class ModFiles final {
  public:
    MLE_NO_COPY_MOVE(ModFiles)
    /// Names and contents
    explicit ModFiles(const std::vector<std::pair<std::string, std::string>>& files = {}, const std::string& mod = "bob");
    ~ModFiles();

    /// Each file is newer than the one before it.
    void write(const std::string& name, std::string_view content);
    void remove(const std::string& name) const { std::filesystem::remove(dir_ / name); }
    /// Tells everybody about all changes, like Client::reloadFiles().
    void tell() const;

  private:
    const Path dir_;
};

/// Turns the compiler for changed shaders on or off until the end of the scope. In a release it is off.
class CompilerOn final {
  public:
    MLE_NO_COPY_MOVE(CompilerOn)
    explicit CompilerOn(bool on) { set(on); }
    ~CompilerOn() { set(before_); }

  private:
    static void set(bool on) { EXPECT_EQ(Pipelines::i().compiler().on_.set(on), Result::OK); }

    const bool before_ = Pipelines::i().compiler().on();
};

/// Until everything is compiled that has been added or has changed, and the cache is written
void waitForPipelines();
/// Without the pipelines of all tests before this one. The Gpu goes on.
void restartPipelines();

/// Copies between buffers with nothing around it, like somebody who forgets the barriers.
void copy(vk::CommandBuffer cmd, vk::Buffer from, u64 from_offset, vk::Buffer to, u64 to_offset, u64 size);
/// Everything before it has to be finished before anything after it, on the CPU too.
void barrier(vk::CommandBuffer cmd);
/// Draws one color over the first mip and layer. After that the image has the layout for drawing.
void clear(vk::CommandBuffer cmd, const Image& image);
