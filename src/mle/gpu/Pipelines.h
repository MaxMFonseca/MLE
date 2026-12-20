#pragma once

#include <atomic>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "Heap.h"
#include "PipelineCache.h"
#include "Shader.h"
#include "ShaderCompiler.h"
#include "mle/core/Jobs.h"
#include "mle/core/Service.h"

namespace mle {
/// How a color gets into an image. The alpha of the image only changes with the first three.
enum class Blend : u8 {
    NONE,            ///< new
    ALPHA,           ///< new * new.a + old * (1 - new.a)
    PREMULTIPLIED,   ///< new + old * (1 - new.a)
    SUM,             ///< new + old, and their alphas too
    ADDITIVE,        ///< new + old
    MULTIPLY,        ///< new * old
    ALPHA_ON_COLOR,  ///< ALPHA, but the old alpha stays: it is another number, like the occlusion in GBuffer::ALBEDO.
};
/// Triangles that are left out. On the front of one, its corners go around against the clock.
enum class Cull : u8 {
    NONE = VK_CULL_MODE_NONE,
    BACK = VK_CULL_MODE_BACK_BIT,
    FRONT = VK_CULL_MODE_FRONT_BIT,
};
enum class Topology : u8 {
    TRIANGLES = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    TRIANGLE_STRIP = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
    LINES = VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
};

struct ComputeCI {
    std::string name;             ///< For messages and debuggers.
    std::string shader;           ///< Its file: "mle/shaders/bloom.comp"
    ShaderConstants constants{};  ///< The others keep the value that they have in the shader.

    bool operator==(const ComputeCI&) const = default;
};

/// Vertex shaders read their vertices from an address in the push constants, with gl_VertexIndex. So nothing here is about them.
struct GraphicsCI {
    std::string name;    ///< For messages and debuggers.
    std::string vert;    ///< Its file: "mle/shaders/ui.vert"
    std::string frag{};  ///< Not needed without colors.
    ShaderConstants constants{};

    std::vector<Fmt> colors{};  ///< For the outputs of the fragment shader. The first one has location 0.
    Blend blend = Blend::NONE;
    bool color_write = true;  ///< false: the pass has these colors, but only the depth changes.

    // Depth goes from 1, which is near, to 0, which is far.
    Fmt depth = Fmt::UNDEFINED;   ///< Without one, the rest of these does nothing.
    bool depth_test = true;       ///< Leaves out what is behind something else.
    bool depth_write = true;      ///< Only together with the test.
    f32 depth_bias = 0.0F;        ///< Added to the depth, in the smallest steps that it has. Negative values move away.
    f32 depth_bias_slope = 0.0F;  ///< The same, times the slope of the triangle.
    bool depth_clamp = false;     ///< Also draws what is too near or too far. Shadows need that.

    Cull cull = Cull::NONE;
    Topology topology = Topology::TRIANGLES;
    bool wireframe = false;

    bool operator==(const GraphicsCI&) const = default;
};

/// For pipelines without push constants
struct NoPush {};

/// A struct for push constants. It comes from a header that the shaders include too, see mle/shaders/shared.h.
template <typename PC>
concept PushConstants = std::is_same_v<PC, NoPush> || (std::is_trivially_copyable_v<PC> && sizeof(PC) % 4 == 0 && sizeof(PC) <= Heap::MAX_PUSH_BYTES);

namespace detail {
struct PushInfo {
    std::string_view type;  // For messages
    u32 bytes = 0;

    bool operator==(const PushInfo&) const = default;
};
template <PushConstants PC>
consteval PushInfo pushInfo() {
    std::string_view name = __PRETTY_FUNCTION__;
    name.remove_prefix(name.rfind("PC = ") + 5);
    name.remove_suffix(1);
    return {.type = name, .bytes = std::is_same_v<PC, NoPush> ? 0U : as<u32>(sizeof(PC))};
}

/// What is compiled. It never changes: after a reload there is a new one.
struct PipelineCode {
    vk::Pipeline vk;
    vec3u group{1, 1, 1};  // Size of a work group
};
/// Keeps it until the card has finished all frames that can use it.
struct RetireCode {
    void operator()(const PipelineCode* code) const;
};
using PipelineCodeHnd = std::unique_ptr<const PipelineCode, RetireCode>;

struct Pipeline {
    [[nodiscard]] const std::string& name() const {
        return std::visit([](const auto& info) -> const std::string& { return info.name; }, ci);
    }
    [[nodiscard]] vk::PipelineBindPoint point() const {
        return std::holds_alternative<ComputeCI>(ci) ? vk::PipelineBindPoint::eCompute : vk::PipelineBindPoint::eGraphics;
    }

    std::variant<ComputeCI, GraphicsCI> ci;
    PushInfo push;
    JobHnd job;                                       // Compiles it for the first time
    std::atomic<const PipelineCode*> code = nullptr;  // Nothing: it is not ready, or it cannot be compiled.

    // The rest needs the lock of Pipelines.
    JobHnd last_job;                 // The newest one that compiles it
    PipelineCodeHnd next;            // Takes the place of `code` when the next frame begins
    std::vector<std::string> files;  // Their names. When one of them changes, it has to be compiled again.
    std::string error;               // About files that others stand in for, when the newest code was made. It is no reason to keep old code.
};
}  // namespace detail

/// One of Pipelines. It is small and can be copied, and stays good for as long as the engine runs, also when its shaders change. Any thread.
class AnyPipeline {
  public:
    AnyPipeline() = default;

    /// It can be used. False while it is compiled, and when it cannot be compiled.
    [[nodiscard]] bool ready() const;
    /// For the first time, so nobody knows yet whether it can be used
    [[nodiscard]] bool compiling() const;
    /// Blocks until it is compiled. After an error the log has the reason, and Commands leaves out everything that needs this pipeline.
    Result waitReady() const;

  protected:
    friend class Commands;
    friend class Pipelines;
    explicit AnyPipeline(detail::Pipeline& pipeline) :
        pipeline_(&pipeline) {}

    /// Waits when it has to, and logs that. Null when it cannot be compiled.
    [[nodiscard]] const detail::PipelineCode* use() const;

    detail::Pipeline* pipeline_ = nullptr;
};
template <PushConstants PC = NoPush>
class ComputePipeline final : public AnyPipeline {
    using AnyPipeline::AnyPipeline;
};
template <PushConstants PC = NoPush>
class GraphicsPipeline final : public AnyPipeline {
    using AnyPipeline::AnyPipeline;
};

/// Compiles shaders to pipelines, in jobs.
///
/// ComputePipeline<BlurPC> blur_ = Pipelines::i().add<BlurPC>(ComputeCI{.name = "Bloom.Blur", .shader = "mle/shaders/bloom.comp"});
///
/// Commands uses them. A file that does not fit counts as if it was not there, so the shader of the game stands in for a broken one of a mod.
/// A source that is newer than what the build has made of it is compiled first, when ShaderCompiler is on.
class Pipelines final {
    MLE_SERVICE(Pipelines)

  public:
    void init();
    void shutdown();

    /// Returns at once, and a job compiles it. The same description twice gives the same pipeline. Any thread.
    template <PushConstants PC = NoPush>
    ComputePipeline<PC> add(const ComputeCI& ci) {
        return ComputePipeline<PC>{addAny(ci, detail::pushInfo<PC>())};
    }
    template <PushConstants PC = NoPush>
    GraphicsPipeline<PC> add(const GraphicsCI& ci) {
        return GraphicsPipeline<PC>{addAny(ci, detail::pushInfo<PC>())};
    }

    /// Compiles everything again that uses one of these files, in jobs. All of it is new from the start of a later frame on. When something is
    /// wrong with a pipeline, the old one stays, and errors() says why. Client calls it with the names of changed files. Any thread.
    void reload(const std::vector<std::string>& files);

    /// From now on, this text is the shader with this name, for shaders that the program writes itself, like those of materials. It can include
    /// files, and changes like one. While ShaderCompiler is off, as for players, there has to be a file <name>.spv for it. Any thread.
    void setText(const std::string& name, std::string text);

    /// What is wrong at the moment, with file and line when it is a mistake in a shader. Several pipelines with the same mistake have one text.
    /// The log has them too. Any thread.
    [[nodiscard]] std::vector<std::string> errors() const;

    [[nodiscard]] ShaderCompiler& compiler() { return compiler_; }

  private:
    detail::Pipeline& addAny(std::variant<ComputeCI, GraphicsCI> ci, detail::PushInfo push);
    /// Starts a job for it. With changed files, the job does nothing when the pipeline uses none of them. Needs the lock.
    JobHnd compile(detail::Pipeline& pipeline, const JobHnd& after, const std::vector<std::string>& changed = {});
    void compileNow(detail::Pipeline& pipeline);
    void takeNew(u32 reload);

  private:
    ShaderCompiler compiler_;
    std::unique_ptr<PipelineCache> cache_;
    JobHnd load_cache_;  // Everything is compiled after this.
    std::atomic<bool> stop_ = false;

    mutable std::recursive_mutex mutex_;     // Recursive, because without workers a job runs inside of Jobs::run().
    std::list<detail::Pipeline> pipelines_;  // A list, because such a job may add some while reload() goes through it.
    std::vector<std::pair<const detail::Pipeline*, std::string>> errors_;
    std::map<std::string, std::string> texts_;  // By the names of shaders
    static inline u32 reloads_ = 0;             // How many there were, also before the engine has started again: jobs in a lane can be that old.
    usize compiling_ = 0;                       // Jobs that are not done
    JobHnd save_cache_;                         // Whenever nothing is left to compile
};
}  // namespace mle
