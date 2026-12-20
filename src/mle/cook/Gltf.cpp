#include "Gltf.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <string_view>
#include <utility>

#include "Math.h"
#include "mle/utils/String.h"

namespace mle::cook {
namespace {
const char* const DAMAGED = "this file is damaged";

const char* problemOf(cgltf_result result) {
    switch (result) {
        case cgltf_result_data_too_short:
            return "this is only a part of a glTF file, or a damaged one";
        case cgltf_result_legacy_gltf:
            return "this is glTF 1, and MLE needs glTF 2";
        case cgltf_result_out_of_memory:
            return "there is not enough memory for this file";
        default:
            return "this is no glTF file, or a damaged one";
    }
}

/// The parser would need forever for a million brackets in each other.
bool isDeep(std::span<const u8> bytes) {
    constexpr int MAX_DEPTH = 1000;
    if (constexpr std::string_view BINARY = "glTF"; bytes.size() > 20 && std::ranges::equal(bytes.first(BINARY.size()), BINARY)) {
        u32 size = 0;
        std::memcpy(&size, bytes.data() + 12, sizeof(size));
        bytes = bytes.subspan(20);
        bytes = bytes.first(std::min<usize>(size, bytes.size()));
    }
    int depth = 0;
    bool is_text = false;
    for (usize i = 0; i < bytes.size() && depth <= MAX_DEPTH; ++i) {
        const u8 c = bytes[i];
        if (c == '"') {
            is_text = !is_text;
        } else if (is_text) {
            i += c == '\\' ? 1 : 0;
        } else if (std::string_view{"-0123456789tfn"}.contains(as<char>(c))) {
            // For the parser, a number or a word goes on until one of these, also with a quote in it.
            while (i + 1 < bytes.size() && !std::string_view{"\t\r\n ,]}"}.contains(as<char>(bytes[i + 1]))) {
                ++i;
            }
        } else {
            depth += c == '[' || c == '{' ? 1 : c == ']' || c == '}' ? -1 : 0;
        }
    }
    return depth > MAX_DEPTH;
}

/// Without these, the model would look wrong or not be there at all.
std::optional<std::string> findUnknownExtension(const cgltf_data& data) {
    for (const std::string_view name : std::span{data.extensions_required, data.extensions_required_count}) {
        const bool known = name == "KHR_mesh_quantization" || name == "KHR_texture_transform" || name == "KHR_lights_punctual" ||
                           (name.starts_with("KHR_materials_") && name != "KHR_materials_pbrSpecularGlossiness");
        if (!known) {
            return fmt::format("this file needs {}, which MLE cannot read. Export it without that", name);
        }
    }
    return std::nullopt;
}

/// Values in a buffer view
struct Range {
    const cgltf_buffer_view* view;
    usize offset;
    usize count;
    usize stride;
    usize size;  // Of one
    usize component_size;
};

/// cgltf_validate() looks at the same things, but not whether a sum is too large for its type or an address is odd.
bool isInside(const Range& range) {
    const auto& [view, offset, count, stride, size, component_size] = range;
    if (component_size == 0 || size == 0 || stride < size || stride % component_size != 0) {
        return false;
    }
    if (offset > view->size || (view->offset + offset) % component_size != 0) {
        return false;
    }
    const usize rest = view->size - offset;
    return count == 0 || (size <= rest && count - 1 <= (rest - size) / stride);
}

bool isSound(const cgltf_data& data) {
    constexpr usize MAX_ZEROS = 4'000'000;
    usize all_bytes = 0;
    for (const auto& buffer : std::span{data.buffers, data.buffers_count}) {
        all_bytes += buffer.size;
    }
    for (const auto& view : std::span{data.buffer_views, data.buffer_views_count}) {
        if (view.offset > view.buffer->size || view.size > view.buffer->size - view.offset) {
            return false;
        }
    }
    return std::ranges::all_of(std::span{data.accessors, data.accessors_count}, [&](const cgltf_accessor& a) {
        const usize component_size = cgltf_component_size(a.component_type);
        const usize size = cgltf_calc_size(a.type, a.component_type);
        const auto& s = a.sparse;
        const usize index_size = cgltf_component_size(s.indices_component_type);
        if (a.is_sparse && (s.count > a.count || !isInside({s.indices_buffer_view, s.indices_byte_offset, s.count, index_size, index_size, index_size}) ||
                            !isInside({s.values_buffer_view, s.values_byte_offset, s.count, size, size, component_size}))) {
            return false;
        }
        // Without a view all values are 0, so a small file could ask for any number of them.
        return a.buffer_view != nullptr ? isInside({a.buffer_view, a.offset, a.count, a.stride, size, component_size})
                                        : a.count <= std::min(all_bytes, MAX_ZEROS);
    });
}

bool isControl(char c) {
    return as<u8>(c) < 0x20 || c == 0x7F;
}

/// Makes a text of JSON readable, and something that fits into one line of a message.
void clean(char* text) {
    if (text != nullptr) {
        cgltf_decode_string(text);
        std::ranges::replace_if(std::span{text, std::strlen(text)}, isControl, '?');
    }
}

std::optional<Bytes> fromBase64(std::string_view text) {
    static constexpr auto VALUES = [] {
        std::array<u8, 256> ret{};
        ret.fill(0xFF);
        u8 value = 0;
        for (const char c : std::string_view{"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"}) {
            ret[as<u8>(c)] = value++;
        }
        return ret;
    }();
    Bytes ret;
    ret.reserve(text.size() / 4 * 3);
    u32 bits = 0;
    u32 count = 0;
    for (const char c : text.substr(0, text.find('='))) {
        const u8 value = VALUES[as<u8>(c)];
        if (value == 0xFF) {
            return std::nullopt;
        }
        bits = (bits << 6U) | value;
        count += 6;
        if (count >= 8) {
            count -= 8;
            ret.push_back(as<u8>(bits >> count));
        }
    }
    return ret;
}

/// The name in the tree for one that is relative to a file. Nothing when it leads out of the tree.
std::optional<std::string> resolve(std::string_view file, std::string name) {
    std::ranges::replace(name, '\\', '/');
    if (name.starts_with('/') || name.contains(':')) {
        return std::nullopt;
    }
    auto path = split(file, '/');
    path.pop_back();
    for (const auto part : split(name, '/')) {
        if (part == "..") {
            if (path.empty()) {
                return std::nullopt;
            }
            path.pop_back();
        } else if (!part.empty() && part != ".") {
            path.push_back(part);
        }
    }
    return fmt::format("{}", fmt::join(path, "/"));
}
}  // namespace

std::expected<Gltf, std::string> Gltf::load(const std::string& name, Bytes bytes, const ReadFn& read) {
    Gltf ret;
    ret.name_ = name;
    ret.bytes_ = std::move(bytes);
    if (isDeep(ret.bytes_)) {
        return std::unexpected(DAMAGED);
    }
    const cgltf_options options{};
    cgltf_data* parsed = nullptr;
    const auto result = cgltf_parse(&options, ret.bytes_.data(), ret.bytes_.size(), &parsed);
    ret.data_.reset(parsed);
    if (result != cgltf_result_success) {
        return std::unexpected(problemOf(result));
    }
    auto& data = *ret.data_;
    std::ranges::for_each(std::span{data.extensions_required, data.extensions_required_count}, clean);
    if (auto problem = findUnknownExtension(data)) {
        return std::unexpected(std::move(*problem));
    }
    if (const auto loaded_r = ret.loadBuffers(read); !loaded_r) {
        return std::unexpected(loaded_r.error());
    }
    if (const auto ordered_r = ret.orderNodes(); !ordered_r) {
        return std::unexpected(ordered_r.error());
    }
    if (!isSound(data)) {
        return std::unexpected(DAMAGED);
    }
    if (const auto valid = cgltf_validate(&data); valid != cgltf_result_success) {
        return std::unexpected(problemOf(valid));
    }
    const auto clean_names = [](const auto& things) { std::ranges::for_each(things, [](auto& thing) { clean(thing.name); }); };
    clean_names(std::span{data.nodes, data.nodes_count});
    clean_names(std::span{data.meshes, data.meshes_count});
    clean_names(std::span{data.skins, data.skins_count});
    clean_names(std::span{data.animations, data.animations_count});
    clean_names(std::span{data.materials, data.materials_count});
    clean_names(std::span{data.images, data.images_count});
    return ret;
}

std::expected<void, std::string> Gltf::loadBuffers(const ReadFn& read) {
    constexpr usize MAX_BYTES = usize{1} << 30U;  // Many buffers may be the same file.
    usize all_bytes = 0;
    const std::span buffers{data_->buffers, data_->buffers_count};
    buffers_.reserve(buffers.size());
    for (auto& buffer : buffers) {
        std::span<const u8> content;
        if (buffer.uri != nullptr) {
            auto bytes_r = readUri(buffer.uri, read);
            if (!bytes_r) {
                return std::unexpected(bytes_r.error());
            }
            content = buffers_.emplace_back(std::move(*bytes_r));
        } else if (&buffer == buffers.data() && data_->bin != nullptr && (as<const u8*>(data_->bin) - bytes_.data()) % 4 == 0) {
            content = {as<const u8*>(data_->bin), data_->bin_size};
        }
        all_bytes += content.size();
        if (all_bytes > MAX_BYTES) {
            return std::unexpected("all buffers together have more than 1 GB");
        }
        if (content.size() < buffer.size) {
            return std::unexpected("this file is damaged: a buffer is shorter than it should be");
        }
        buffer.data = const_cast<u8*>(content.data());  // Nobody writes to it.
        buffer.data_free_method = cgltf_data_free_method_none;
    }
    return {};
}

std::expected<void, std::string> Gltf::orderNodes() {
    constexpr usize MAX_DEPTH = 512;  // cgltf_validate() goes from every node to the top.
    const std::span nodes{data_->nodes, data_->nodes_count};
    enum class State : u8 { NEW, WAITS, DONE };
    std::vector<State> states(nodes.size());
    std::vector<usize> depths(nodes.size());
    std::vector<bool> is_used(nodes.size());
    for (const auto& scene : std::span{data_->scenes, data_->scenes_count}) {
        for (const auto* const node : std::span{scene.nodes, scene.nodes_count}) {
            is_used[as<usize>(node - nodes.data())] = true;
        }
    }
    to_model_.resize(nodes.size());
    std::vector<usize> path;
    for (const auto& start : nodes) {
        for (const auto* node = &start; node != nullptr; node = node->parent) {
            const auto i = as<usize>(node - nodes.data());
            if (states[i] == State::WAITS) {
                return std::unexpected("this file is damaged: a node is a parent of itself");
            }
            if (states[i] == State::DONE) {
                break;
            }
            states[i] = State::WAITS;
            path.push_back(i);
        }
        for (; !path.empty(); path.pop_back()) {
            const usize i = path.back();
            const auto* const parent = nodes[i].parent;
            const auto p = parent != nullptr ? as<usize>(parent - nodes.data()) : i;
            states[i] = State::DONE;
            depths[i] = parent != nullptr ? depths[p] + 1 : 0;
            to_model_[i] = (parent != nullptr ? to_model_[p] : TO_ENGINE) * matrixOf(nodes[i]);
            is_used[i] = is_used[i] || is_used[p];
            if (depths[i] > MAX_DEPTH) {
                return std::unexpected(fmt::format("the nodes of this file are nested deeper than {}", MAX_DEPTH));
            }
            if (!isSane(to_model_[i])) {
                return std::unexpected("this file is damaged: a node is infinitely large or far away");
            }
        }
    }
    for (usize i = 0; i < nodes.size(); ++i) {
        if (is_used[i] || data_->scenes_count == 0) {
            nodes_.push_back(&nodes[i]);
        }
    }
    return {};
}

Gltf::Changes Gltf::changesOf(const cgltf_accessor& accessor) {
    const auto& sparse = accessor.sparse;
    Changes ret{.values = accessor, .places = accessor};
    ret.values.is_sparse = 0;
    ret.values.buffer_view = sparse.values_buffer_view;
    ret.values.offset = sparse.values_byte_offset;
    ret.values.count = sparse.count;
    ret.values.stride = cgltf_calc_size(accessor.type, accessor.component_type);
    ret.places = ret.values;
    ret.places.type = cgltf_type_scalar;
    ret.places.component_type = sparse.indices_component_type;
    ret.places.buffer_view = sparse.indices_buffer_view;
    ret.places.offset = sparse.indices_byte_offset;
    ret.places.stride = cgltf_component_size(sparse.indices_component_type);
    return ret;
}

std::vector<u32> Gltf::indices(const cgltf_accessor& accessor) {
    const auto unpacked = [](const cgltf_accessor& a) {
        std::vector<u32> ret(a.count);
        const bool is_there = a.buffer_view == nullptr || cgltf_accessor_unpack_indices(&a, ret.data(), sizeof(u32), ret.size()) == ret.size();
        return is_there ? ret : std::vector<u32>{};
    };
    auto all = accessor;
    all.is_sparse = 0;
    auto ret = unpacked(all);
    if (accessor.is_sparse != 0 && !ret.empty()) {
        const auto changes = changesOf(accessor);
        const auto values = unpacked(changes.values);
        const auto places = unpacked(changes.places);
        for (usize i = 0; i < std::min(values.size(), places.size()); ++i) {
            ret[places[i]] = values[i];
        }
    }
    return ret;
}

void Gltf::unpack(const cgltf_accessor& accessor, std::span<f32> out) {
    auto all = accessor;
    all.is_sparse = 0;
    cgltf_accessor_unpack_floats(&all, out.data(), out.size());
    if (accessor.is_sparse != 0) {
        // Some values replace others. cgltf can do this too, but takes the wrong ones when the others are not next to each other.
        const auto [values, places] = changesOf(accessor);
        const usize size = out.size() / accessor.count;
        std::vector<f32> changed(values.count * size);
        std::vector<u32> where(places.count);
        cgltf_accessor_unpack_floats(&values, changed.data(), changed.size());
        cgltf_accessor_unpack_indices(&places, where.data(), sizeof(u32), where.size());
        for (usize i = 0; i < where.size(); ++i) {
            std::ranges::copy(std::span{changed}.subspan(i * size, size), out.begin() + as<isize>(where[i] * size));
        }
    }
    std::ranges::transform(out, out.begin(), sane);
}

Transform Gltf::transformOf(const cgltf_node& node) {
    if (node.has_matrix != 0) {
        return decompose(matrixOf(node));
    }
    return {
        .position = {node.translation[0], node.translation[1], node.translation[2]},
        .rotation = glm::normalize(quat{node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]}),
        .scale = {node.scale[0], node.scale[1], node.scale[2]},
    };
}

mat4f Gltf::matrixOf(const cgltf_node& node) {
    if (node.has_matrix == 0) {
        return transformOf(node).matrix();
    }
    mat4f ret;
    std::memcpy(&ret, node.matrix, sizeof(ret));
    return ret;
}

std::expected<Bytes, std::string> Gltf::image(const cgltf_image& image, const ReadFn& read) const {
    if (image.buffer_view != nullptr) {
        const auto* const begin = cgltf_buffer_view_data(image.buffer_view);
        return Bytes(begin, begin + (begin != nullptr ? image.buffer_view->size : 0));
    }
    return image.uri != nullptr ? readUri(image.uri, read) : std::unexpected("a picture of this file is not there");
}

std::expected<Bytes, std::string> Gltf::readUri(std::string uri, const ReadFn& read) const {
    cgltf_decode_string(uri.data());
    uri.resize(std::strlen(uri.data()));
    if (uri.starts_with("data:")) {
        constexpr std::string_view BEGIN = ";base64,";
        const auto begin = uri.find(BEGIN);
        auto bytes = begin != std::string::npos ? fromBase64(std::string_view{uri}.substr(begin + BEGIN.size())) : std::nullopt;
        return bytes ? std::expected<Bytes, std::string>{std::move(*bytes)} : std::unexpected("this file is damaged: the data inside of it is no base64");
    }
    uri.resize(cgltf_decode_uri(uri.data()));
    std::ranges::replace_if(uri, isControl, '?');
    const auto file = resolve(name_, uri);
    if (!file) {
        return std::unexpected(fmt::format("\"{}\" is no file next to this one or in the same tree", uri));
    }
    return read(*file).transform_error(
        [&](Result result) { return fmt::format("{} \"{}\"", result == Result::NOT_FOUND ? "there is no file" : "cannot read", *file); });
}
}  // namespace mle::cook
