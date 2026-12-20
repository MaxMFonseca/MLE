#include "Pipelines.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <expected>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <set>

#include "Gpu.h"
#include "mle/core/Files.h"
#include "mle/core/Logger.h"
#include "mle/core/Paths.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/String.h"

namespace mle {
namespace {
using Stage = vk::ShaderStageFlagBits;
using detail::PipelineCode;
using detail::PipelineCodeHnd;
using detail::PushInfo;

/// What a job needs to make a pipeline, and what it finds out
struct Build {
    ShaderCompiler& compiler;
    vk::PipelineCache cache;
    const PushInfo& push;
    std::function<std::string(const std::string& name)> text_of;  // Of a shader that is no file

    std::vector<std::string> errors{};  // There can be some although it works, about files that others stand in for.
    std::vector<std::string> files{};   // The names of all files that it depends on
    bool was_cached = false;
    usize below = Files::i().layers().size() + 1;  // Forms of this layer and those above it do not fit together with the rest.

    void report(std::string error) {
        if (!std::ranges::contains(errors, error)) {
            errors.push_back(std::move(error));
        }
    }
};

/// What is wrong with a shader for this pipeline, or nothing. `colors` is for fragment shaders.
std::string mistakeIn(const Shader& shader, Stage stage, const PushInfo& push, usize colors) {
    if (shader.stage != stage) {
        return fmt::format("is no {} shader", toLower(vk::to_string(stage)));
    }
    if (shader.push_bytes > Heap::MAX_PUSH_BYTES) {
        return fmt::format("has {} bytes of push constants, but only {} are possible", shader.push_bytes, Heap::MAX_PUSH_BYTES);
    }
    if (shader.small_push) {
        return "has 8 or 16 bit types in its push constants, and most AMD drivers for Windows cannot read them there";
    }
    if (shader.push_bytes != 0 && shader.push_bytes != push.bytes) {
        return fmt::format("has {} bytes of push constants, but {} has {}", shader.push_bytes, push.type, push.bytes);
    }
    for (u32 i = 0; i < colors; ++i) {
        if ((shader.outputs & bit(i)) == 0) {
            return fmt::format("has no output for color {}: layout(location = {}) out", i, i);
        }
    }
    return {};
}

/// A shader that is loaded, with the values for its constants
struct Part {
    Files::File file;
    Shader shader;
    vk::ShaderModule module;
    std::vector<vk::SpecializationMapEntry> entries{};
    std::vector<u32> values{};
    vk::SpecializationInfo constants{};
};

/// One form of a shader: compiled, or a source with all files that are needed to compile it now. Without them nobody can do that.
struct Form {
    Files::File file;
    std::vector<Files::File> sources{};
    std::string text{};  // Instead of all that

    [[nodiscard]] bool isSource() const { return !file.label.ends_with(".spv"); }
    [[nodiscard]] std::string_view layer() const { return Files::i().layers()[file.layer].name; }
};

/// Remembers what a shader depends on. Returns what is wrong when that does not fit to this program.
std::string addFiles(const std::vector<Files::File>& files, Build& build) {
    std::ranges::transform(files, std::back_inserter(build.files), &Files::File::name);
    const auto header = build.compiler.changedHeader(files);
    return header.empty() ? "" : fmt::format("{} has changed, and C++ uses it too: the program has to be built and started again", header);
}

/// All forms that are of use, the best one first: a text of the program, then the highest layer. In a layer, a source only counts when it is
/// newer than what the build has made of it.
std::expected<std::vector<Form>, std::string> formsOf(const std::string& name, Build& build) {
    std::vector<Form> ret;
    if (auto text = build.text_of(name); !text.empty() && build.compiler.on()) {
        if (auto mistake = addFiles(ShaderCompiler::filesOf(text), build); !mistake.empty()) {
            return std::unexpected(std::move(mistake));
        }
        ret.push_back({.file = {.name = name, .label = name, .layer = Files::i().layers().size(), .packed = {}}, .text = std::move(text)});  // Above all files
    }
    for (auto& file : Files::i().find(name)) {
        Form form{.file = std::move(file)};
        if (!form.isSource()) {
            ret.push_back(std::move(form));
            continue;
        }
        u64 newest = 0;
        if (form.file.packed.how == PackedFile::How::LOOSE) {
            // Also while the compiler is off. Somebody can turn it on, and the build can make a new compiled form.
            auto sources = ShaderCompiler::filesOf(form.file);
            if (auto mistake = addFiles(sources, build); !mistake.empty()) {
                return std::unexpected(std::move(mistake));
            }
            if (build.compiler.on()) {
                newest = std::ranges::max(sources | std::views::transform([](const Files::File& source) { return source.packed.stamp; }));
                form.sources = std::move(sources);
            }
        }
        // In a layer, the compiled form comes first.
        const bool is_compiled = !ret.empty() && !ret.back().isSource() && ret.back().layer() == form.layer();
        if (!is_compiled) {
            ret.push_back(std::move(form));
        } else if (newest > ret.back().file.packed.stamp) {
            ret.insert(ret.end() - 1, std::move(form));
        }
    }
    if (ret.empty()) {
        return std::unexpected(Files::i().whyMissing(name));
    }
    return ret;
}

/// Compiles it when that is necessary.
std::expected<Shader, std::string> read(const Form& form, const std::string& name, ShaderCompiler& compiler) {
    ShaderCompiler::Compiled code_r;
    if (!form.text.empty()) {
        code_r = compiler.compile(name, form.text);
    } else if (!form.sources.empty()) {
        code_r = compiler.compile(form.sources);
    } else if (form.isSource()) {
        std::string includes;
        for (usize i = form.file.layer + 1; i > 0; --i) {
            includes += fmt::format(" \"-I{}\"", toText(Files::i().layers()[i - 1].path));
        }
        return std::unexpected(
            fmt::format("{} is not compiled: glslangValidator --target-env vulkan1.3{} -V {} -o {}.spv", form.file.label, includes, name, name));
    } else {
        code_r = Files::i().read(form.file).value_or(Bytes{});
    }
    if (!code_r) {
        return std::unexpected(std::move(code_r).error());
    }
    auto shader = Shader::read(*code_r);
    return shader ? std::expected<Shader, std::string>{std::move(*shader)} : std::unexpected(fmt::format("{} is damaged", form.file.label));
}

/// The first form without a mistake
std::optional<Part> load(const std::string& name, Stage stage, usize colors, Build& build) {
    build.files.push_back(name);
    const auto forms_r = formsOf(name, build);
    if (!forms_r) {
        build.report(forms_r.error());
        return {};
    }
    for (const auto& form : *forms_r) {
        if (form.file.layer >= build.below) {
            continue;
        }
        auto shader_r = read(form, name, build.compiler);
        if (!shader_r) {
            build.report(std::move(shader_r).error());
            continue;
        }
        auto mistake = mistakeIn(*shader_r, stage, build.push, colors);
        if (mistake.empty()) {
            const auto& code = shader_r->code;
            const auto module_r = Gpu::i().device().createShaderModule({.codeSize = code.size() * sizeof(u32), .pCode = code.data()});
            if (module_r.result == vk::Result::eSuccess) {
                return Part{.file = form.file, .shader = std::move(*shader_r), .module = module_r.value};
            }
            mistake = fmt::format("does not work with this driver: {}", vk::to_string(module_r.result));
        }
        build.report(fmt::format("{} {}", form.file.label, mistake));
    }
    return {};
}

/// The value of a constant as the shader wants it, or nothing when it cannot be that.
std::optional<u32> toBits(Shader::Type type, f64 value) {
    const auto whole = [value](f64 min, f64 max) { return value >= min && value <= max && value == std::trunc(value); };
    switch (type) {
        case Shader::Type::BOOL:
            return value != 0 ? 1 : 0;
        case Shader::Type::INT:
            return whole(std::numeric_limits<i32>::min(), max<i32>()) ? std::optional{std::bit_cast<u32>(as<i32>(value))} : std::nullopt;
        case Shader::Type::UINT:
            return whole(0, max<u32>()) ? std::optional{as<u32>(value)} : std::nullopt;
        case Shader::Type::FLOAT:
            return std::bit_cast<u32>(as<f32>(value));
    }
    MLE_UNREACHABLE;
}

/// The shaders of one pipeline, in the form that Vulkan wants.
class Stages {
  public:
    MLE_NO_COPY_MOVE(Stages)

    struct File {
        const std::string& name;
        Stage stage;
        usize colors = 0;  // Outputs that a fragment shader has to have
    };
    Stages(const std::vector<File>& files, const ShaderConstants& constants, Build& build) {
        for (const auto& [name, stage, colors] : files) {
            if (auto part = load(name, stage, colors, build)) {
                parts_.push_back(std::move(*part));
            }
        }
        is_complete_ = parts_.size() == files.size();
        if (is_complete_ && fit(constants, build)) {
            for (const auto& part : parts_) {
                infos_.push_back({.stage = part.shader.stage, .module = part.module, .pName = "main", .pSpecializationInfo = &part.constants});
            }
        }
    }
    ~Stages() {
        for (const auto& part : parts_) {
            Gpu::i().device().destroyShaderModule(part.module);
        }
    }

    /// There is some form of each shader.
    [[nodiscard]] bool isComplete() const { return is_complete_; }
    /// The highest one that a shader comes from
    [[nodiscard]] usize layer() const {
        return std::ranges::max(parts_ | std::views::transform([](const Part& part) { return part.file.layer; }));
    }
    [[nodiscard]] std::string filesIn(usize layer) const {
        std::vector<std::string> ret;
        for (const auto& part : parts_) {
            if (part.file.layer == layer) {
                ret.push_back(part.file.label);
            }
        }
        return fmt::format("{}", fmt::join(ret, " and "));
    }

    /// Empty when the pipeline is not possible.
    [[nodiscard]] const std::vector<vk::PipelineShaderStageCreateInfo>& infos() const { return infos_; }

    [[nodiscard]] vec3u groupSize() const {
        const auto& part = parts_.front();
        vec3u ret;
        for (i32 i = 0; i < 3; ++i) {
            const auto& size = part.shader.group.at(i);
            const auto given = std::ranges::find_if(part.entries, [&size](const auto& entry) { return size.constant == entry.constantID; });
            ret[i] = std::max(1U, given != part.entries.end() ? part.values[given - part.entries.begin()] : size.value);  // A bad shader can have 0.
        }
        return ret;
    }

  private:
    /// Gives the constants their values. Returns false when something does not fit to all shaders together.
    bool fit(const ShaderConstants& constants, Build& build) {
        std::vector<std::string> errors;
        std::vector<std::string> names;
        for (auto& part : parts_) {
            for (const auto& [name, id, type] : part.shader.constants) {
                names.push_back(name);
                if (const auto given = constants.find(name); given != constants.end()) {
                    const auto bits = toBits(type, given->second);
                    if (!bits) {
                        errors.push_back(fmt::format("the constant \"{}\" is of type {} and cannot be {}", name, type, given->second));
                    }
                    part.entries.push_back({.constantID = id, .offset = as<u32>(part.values.size() * sizeof(u32)), .size = sizeof(u32)});
                    part.values.push_back(bits.value_or(0));
                }
            }
            part.constants = {as<u32>(part.entries.size()), part.entries.data(), part.values.size() * sizeof(u32), part.values.data()};
        }
        for (const auto& [name, value] : constants) {
            if (!std::ranges::contains(names, name)) {
                const auto close = closestMatch(name, names);
                errors.push_back(fmt::format("there is no constant \"{}\"{}", name, close.empty() ? "" : fmt::format(", did you mean \"{}\"?", close)));
            }
        }
        if (build.push.bytes != 0 && std::ranges::all_of(parts_, [](const Part& part) { return part.shader.push_bytes == 0; })) {
            errors.push_back(fmt::format("no shader of it has push constants, but {} is for them", build.push.type));
        }
        std::ranges::for_each(errors, [&build](const std::string& error) { build.report(error); });
        return errors.empty();
    }

  private:
    std::vector<Part> parts_;
    bool is_complete_ = false;
    std::vector<vk::PipelineShaderStageCreateInfo> infos_;
};

std::vector<Stages::File> filesOf(const ComputeCI& ci, std::vector<std::string>& /*errors*/) {
    return {{ci.shader, Stage::eCompute}};
}

std::vector<Stages::File> filesOf(const GraphicsCI& ci, std::vector<std::string>& errors) {
    using enum vk::FormatFeatureFlagBits2;
    const auto can = [](Fmt format, vk::FormatFeatureFlagBits2 what) { return as<bool>(Gpu::i().card().formats.at(std::to_underlying(format)) & what); };
    for (const auto format : ci.colors) {
        if (!can(format, eColorAttachment)) {
            errors.push_back(fmt::format("no color can be drawn into {}", format));
        } else if (ci.blend != Blend::NONE && !can(format, eColorAttachmentBlend)) {
            errors.push_back(fmt::format("{} cannot be blended", format));
        }
    }
    if (ci.depth != Fmt::UNDEFINED && !can(ci.depth, eDepthStencilAttachment)) {
        errors.push_back(fmt::format("{} cannot have depth", ci.depth));
    }
    std::vector<Stages::File> ret{{ci.vert, Stage::eVertex}};
    if (!ci.frag.empty()) {
        ret.push_back({ci.frag, Stage::eFragment, ci.colors.size()});
    } else if (!ci.colors.empty()) {
        errors.emplace_back("it has colors, but no fragment shader");
    }
    return ret;
}

vk::PipelineColorBlendAttachmentState blending(const GraphicsCI& ci) {
    using enum vk::BlendFactor;
    // For the new color and the old one, then for their alphas
    constexpr std::array<std::array<vk::BlendFactor, 4>, 7> FACTORS = {{
        {eOne, eZero, eOne, eZero},
        {eSrcAlpha, eOneMinusSrcAlpha, eOne, eOneMinusSrcAlpha},
        {eOne, eOneMinusSrcAlpha, eOne, eOneMinusSrcAlpha},
        {eOne, eOne, eOne, eOne},
        {eOne, eOne, eZero, eOne},
        {eDstColor, eZero, eZero, eOne},
        {eSrcAlpha, eOneMinusSrcAlpha, eZero, eOne},
    }};
    const auto& factors = FACTORS.at(std::to_underlying(ci.blend));
    return {
        .blendEnable = as<vk::Bool32>(ci.blend != Blend::NONE),
        .srcColorBlendFactor = factors[0],
        .dstColorBlendFactor = factors[1],
        .srcAlphaBlendFactor = factors[2],
        .dstAlphaBlendFactor = factors[3],
        .colorWriteMask = ci.color_write ? vk::FlagTraits<vk::ColorComponentFlagBits>::allFlags : vk::ColorComponentFlags{},
    };
}

/// `next` is one more struct for Vulkan.
vk::ResultValue<vk::Pipeline> create(const ComputeCI& /*ci*/, const Stages& stages, vk::PipelineCache cache, const void* next) {
    return Gpu::i().device().createComputePipeline(cache, {.pNext = next, .stage = stages.infos().front(), .layout = Gpu::i().heap().layout()});
}

vk::ResultValue<vk::Pipeline> create(const GraphicsCI& ci, const Stages& stages, vk::PipelineCache cache, const void* next) {
    const vk::PipelineVertexInputStateCreateInfo no_input;
    const vk::PipelineInputAssemblyStateCreateInfo assembly{.topology = as<vk::PrimitiveTopology>(ci.topology)};
    const vk::PipelineViewportStateCreateInfo viewport{.viewportCount = 1, .scissorCount = 1};
    const vk::PipelineRasterizationStateCreateInfo raster{
        .depthClampEnable = as<vk::Bool32>(ci.depth_clamp),
        .polygonMode = ci.wireframe ? vk::PolygonMode::eLine : vk::PolygonMode::eFill,
        .cullMode = as<vk::CullModeFlagBits>(ci.cull),
        .frontFace = vk::FrontFace::eCounterClockwise,
        .depthBiasEnable = as<vk::Bool32>(ci.depth_bias != 0 || ci.depth_bias_slope != 0),
        .depthBiasConstantFactor = ci.depth_bias,
        .depthBiasSlopeFactor = ci.depth_bias_slope,
        .lineWidth = 1.0F,
    };
    const vk::PipelineMultisampleStateCreateInfo one_sample{.rasterizationSamples = vk::SampleCountFlagBits::e1};
    const bool has_depth = ci.depth != Fmt::UNDEFINED;
    const vk::PipelineDepthStencilStateCreateInfo depth{
        .depthTestEnable = as<vk::Bool32>(has_depth && (ci.depth_test || ci.depth_write)),  // Without the test Vulkan writes nothing.
        .depthWriteEnable = as<vk::Bool32>(has_depth && ci.depth_write),
        .depthCompareOp = ci.depth_test ? vk::CompareOp::eGreaterOrEqual : vk::CompareOp::eAlways,
    };
    const std::vector blends(ci.colors.size(), blending(ci));
    const vk::PipelineColorBlendStateCreateInfo blend{.attachmentCount = as<u32>(blends.size()), .pAttachments = blends.data()};
    constexpr std::array DYNAMIC = {vk::DynamicState::eViewport, vk::DynamicState::eScissor};
    const vk::PipelineDynamicStateCreateInfo dynamic{.dynamicStateCount = DYNAMIC.size(), .pDynamicStates = DYNAMIC.data()};
    std::vector<vk::Format> formats;
    std::ranges::transform(ci.colors, std::back_inserter(formats), [](Fmt format) { return fmtInfo(format).vk; });
    const vk::PipelineRenderingCreateInfo targets{
        .pNext = next,
        .colorAttachmentCount = as<u32>(formats.size()),
        .pColorAttachmentFormats = formats.data(),
        .depthAttachmentFormat = fmtInfo(ci.depth).vk,
    };
    const vk::GraphicsPipelineCreateInfo info{
        .pNext = &targets,
        .stageCount = as<u32>(stages.infos().size()),
        .pStages = stages.infos().data(),
        .pVertexInputState = &no_input,
        .pInputAssemblyState = &assembly,
        .pViewportState = &viewport,
        .pRasterizationState = &raster,
        .pMultisampleState = &one_sample,
        .pDepthStencilState = &depth,
        .pColorBlendState = &blend,
        .pDynamicState = &dynamic,
        .layout = Gpu::i().heap().layout(),
    };
    return Gpu::i().device().createGraphicsPipeline(cache, info);
}

/// Null when it is not possible.
PipelineCodeHnd make(const auto& ci, Build& build) {
    const auto files = filesOf(ci, build.errors);
    if (!build.errors.empty()) {
        return nullptr;
    }
    std::string left_out;
    while (true) {
        const Stages stages{files, ci.constants, build};
        if (!stages.isComplete()) {
            return nullptr;
        }
        if (!left_out.empty()) {
            build.report(fmt::format("{} is not used because of that", left_out));
        }
        if (!stages.infos().empty()) {
            vk::PipelineCreationFeedback feedback;
            const vk::PipelineCreationFeedbackCreateInfo feedback_info{.pPipelineCreationFeedback = &feedback};
            const auto pipeline_r = create(ci, stages, build.cache, &feedback_info);
            if (pipeline_r.result == vk::Result::eSuccess) {
                build.was_cached = as<bool>(feedback.flags & vk::PipelineCreationFeedbackFlagBits::eApplicationPipelineCacheHit);
                Gpu::i().setName(pipeline_r.value, ci.name);
                return PipelineCodeHnd{new PipelineCode{pipeline_r.value, stages.groupSize()}};
            }
            build.report(fmt::format("the driver cannot compile it: {}", vk::to_string(pipeline_r.result)));
        }
        // Maybe those of the layers below it fit together.
        build.below = stages.layer();
        left_out = stages.filesIn(build.below);
    }
}

bool uses(const detail::Pipeline& pipeline, const std::vector<std::string>& files) {
    return std::ranges::find_first_of(files, pipeline.files) != files.end();
}
}  // namespace

void detail::RetireCode::operator()(const PipelineCode* code) const {
    Gpu::i().retire([code] {
        Gpu::i().device().destroyPipeline(code->vk);
        delete code;
    });
}

bool AnyPipeline::compiling() const {
    return pipeline_ != nullptr && !ready() && !pipeline_->job.done();
}

bool AnyPipeline::ready() const {
    return pipeline_ != nullptr && pipeline_->code.load(std::memory_order_acquire) != nullptr;
}

Result AnyPipeline::waitReady() const {
    MLE_CHECK(pipeline_ != nullptr, "this pipeline does not come from Pipelines::add()");
    Jobs::i().wait(pipeline_->job);
    return ready() ? Result::OK : Result::FAILED_TO_CREATE;
}

const PipelineCode* AnyPipeline::use() const {
    MLE_CHECK(pipeline_ != nullptr, "this pipeline does not come from Pipelines::add()");
    if (!ready() && !pipeline_->job.done()) {
        const Stopwatch time;
        (void)waitReady();
        MLE_W("Pipeline '{}' was needed before it was compiled, and everything had to wait {:.1f} ms for it. Add it earlier.", pipeline_->name(),
              time.elapsedMSFloat());
    }
    return pipeline_->code.load(std::memory_order_acquire);
}

void Pipelines::init() {
    load_cache_ = Jobs::i().run({.name = "Load pipeline cache"},  // Not BACKGROUND, because Jobs::stop() drops those.
                                [this] { cache_ = std::make_unique<PipelineCache>(Paths::i().user() / "pipeline_cache"); });
}

void Pipelines::shutdown() {
    stop_ = true;
    Jobs::i().wait(load_cache_);
    for (auto& pipeline : pipelines_) {
        Jobs::i().wait(pipeline.last_job);
        if (const auto* code = pipeline.code.exchange(nullptr)) {
            detail::RetireCode{}(code);
        }
    }
    Jobs::i().wait(save_cache_);
    cache_->save();
    cache_.reset();
}

detail::Pipeline& Pipelines::addAny(std::variant<ComputeCI, GraphicsCI> ci, detail::PushInfo push) {
    std::scoped_lock lock(mutex_);
    for (auto& known : pipelines_) {
        if (known.push == push && known.ci == ci) {
            return known;
        }
    }
    auto& ret = pipelines_.emplace_back(std::move(ci), push);
    MLE_CHECK(!ret.name().empty(), "a pipeline needs a name");
    ret.job = compile(ret, load_cache_);
    ret.last_job = ret.job;
    return ret;
}

JobHnd Pipelines::compile(detail::Pipeline& pipeline, const JobHnd& after, const std::vector<std::string>& changed) {
    ++compiling_;
    return Jobs::i().run({.name = "Compile pipeline", .prio = JobPrio::BACKGROUND, .after = {after}}, [this, &pipeline, changed] {
        if (stop_) {
            return;
        }
        if (changed.empty() || uses(pipeline, changed)) {
            compileNow(pipeline);
        }
        std::scoped_lock lock(mutex_);
        if (--compiling_ == 0) {
            save_cache_ = Jobs::i().run({.name = "Save pipeline cache", .prio = JobPrio::BACKGROUND, .after = {save_cache_}}, [this] { cache_->save(); });
        }
    });
}

void Pipelines::compileNow(detail::Pipeline& pipeline) {
    const Stopwatch time;
    const auto text_of = [this](const std::string& name) {
        std::scoped_lock lock(mutex_);
        const auto text = texts_.find(name);
        return text != texts_.end() ? text->second : "";
    };
    Build build{.compiler = compiler_, .cache = cache_->vk(), .push = pipeline.push, .text_of = text_of};
    auto code = std::visit([&build](const auto& ci) { return make(ci, build); }, pipeline.ci);
    const auto error = fmt::format("{}", fmt::join(build.errors, "; "));

    std::scoped_lock lock(mutex_);
    pipeline.files = std::move(build.files);
    std::erase_if(errors_, [&pipeline](const auto& known) { return known.first == &pipeline; });
    if (!error.empty()) {
        if (!std::ranges::contains(errors_ | std::views::values, error)) {
            MLE_E("Pipeline '{}': {}", pipeline.name(), error);
        }
        errors_.emplace_back(&pipeline, error);
    }
    if (code && !pipeline.code.load(std::memory_order_relaxed)) {
        MLE_D("Pipeline '{}' is ready after {:.1f} ms{}", pipeline.name(), time.elapsedMSFloat(), build.was_cached ? ", from the cache" : "");
        pipeline.code.store(code.release(), std::memory_order_release);
        pipeline.error = error;
    } else if (code && (error.empty() || error == pipeline.error)) {
        pipeline.next = std::move(code);
        pipeline.error = error;
    }
}

void Pipelines::reload(const std::vector<std::string>& files) {
    std::scoped_lock lock(mutex_);
    std::vector<JobHnd> jobs;
    for (auto& pipeline : pipelines_) {
        // One that is being compiled may have read the old files. Nobody knows which ones it uses before that is done.
        if (!pipeline.last_job.done() || uses(pipeline, files)) {
            pipeline.last_job = jobs.emplace_back(compile(pipeline, pipeline.last_job, files));
        }
    }
    if (!jobs.empty()) {
        // All at once, because shaders that belong together may have changed together.
        (void)Jobs::i().run({.name = "Take new pipelines", .lane = JobLane::RENDER, .after = std::move(jobs)}, [reload = ++reloads_] {
            if (running()) {  // This lane can be older than the service.
                i().takeNew(reload);
            }
        });
    }
}

void Pipelines::setText(const std::string& name, std::string text) {
    std::scoped_lock lock(mutex_);
    texts_.insert_or_assign(name, std::move(text));
    reload({name});
}

void Pipelines::takeNew(u32 reload) {
    std::scoped_lock lock(mutex_);
    if (reload != reloads_) {
        return;  // More has changed since then, and only a part of that may be compiled. The newest one takes everything.
    }
    std::vector<std::string_view> names;
    for (auto& pipeline : pipelines_) {
        if (pipeline.next) {
            const PipelineCodeHnd old{pipeline.code.exchange(pipeline.next.release(), std::memory_order_acq_rel)};
            names.push_back(pipeline.name());
        }
    }
    if (!names.empty()) {
        MLE_I("Compiled again because of changed files: {}", fmt::join(names, ", "));
    }
}

std::vector<std::string> Pipelines::errors() const {
    std::vector<std::string> ret;
    std::scoped_lock lock(mutex_);
    std::set<std::string_view> seen;
    for (const auto& [pipeline, error] : errors_) {
        if (seen.insert(error).second) {
            ret.push_back(fmt::format("Pipeline '{}': {}", pipeline->name(), error));
        }
    }
    return ret;
}
}  // namespace mle
