#include "Shader.h"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace mle {
namespace {
// From the specification of SPIR-V. After a header, a shader is a list of instructions: a word with the length and the kind, and then its words.
constexpr u32 MAGIC = 0x07230203;
constexpr usize HEADER = 5;

enum : u16 {
    OP_NAME = 5,
    OP_ENTRY_POINT = 15,
    OP_EXECUTION_MODE = 16,
    OP_CAPABILITY = 17,
    OP_TYPE_BOOL = 20,
    OP_TYPE_INT = 21,
    OP_TYPE_FLOAT = 22,
    OP_TYPE_VECTOR = 23,
    OP_TYPE_MATRIX = 24,
    OP_TYPE_ARRAY = 28,
    OP_TYPE_STRUCT = 30,
    OP_TYPE_POINTER = 32,
    OP_TYPE_FORWARD_POINTER = 39,
    OP_CONSTANT = 43,
    OP_SPEC_CONSTANT_TRUE = 48,
    OP_SPEC_CONSTANT_FALSE = 49,
    OP_SPEC_CONSTANT = 50,
    OP_FUNCTION = 54,
    OP_FUNCTION_END = 56,
    OP_FUNCTION_CALL = 57,
    OP_VARIABLE = 59,
    OP_DECORATE = 71,
    OP_MEMBER_DECORATE = 72,
    OP_EXECUTION_MODE_ID = 331,
};
// The first words of some of them
enum : u16 {
    CAPABILITY_PUSH_CONSTANT_16 = 4435,
    CAPABILITY_PUSH_CONSTANT_8 = 4450,
    MODE_LOCAL_SIZE = 17,
    MODE_LOCAL_SIZE_ID = 38,
    DECORATION_SPEC_ID = 1,
    DECORATION_ARRAY_STRIDE = 6,
    DECORATION_LOCATION = 30,
    DECORATION_OFFSET = 35,
    STORAGE_OUTPUT = 3,
    STORAGE_PUSH_CONSTANT = 9,
};

/// eAll is for those that the engine does not use.
vk::ShaderStageFlagBits stageOf(u32 execution_model) {
    using enum vk::ShaderStageFlagBits;
    constexpr std::array KNOWN = {eVertex, eAll, eAll, eAll, eFragment, eCompute};
    return execution_model < KNOWN.size() ? KNOWN.at(execution_model) : eAll;
}

/// What is known about an id
struct Thing {
    std::string_view name;
    Shader::Type type = Shader::Type::BOOL;
    u32 bytes = 0;    // Size of a type
    u32 count = 1;    // Elements of an array
    u32 stride = 0;   // Between them
    u32 pointee = 0;  // The type behind a pointer
    u32 value = 0;    // Of a constant
    std::optional<u32> constant;
    std::optional<u32> location;
    bool called = false;  // A function
    bool defined = false;
};

/// Goes through the instructions and keeps what the engine wants to know.
class Reader {
  public:
    explicit Reader(Shader& shader) :
        shader_(shader) {}

    /// Returns false when a part of the shader is missing.
    bool read() {
        u32 op = 0;
        for (auto rest = std::span<const u32>{shader_.code}.subspan(HEADER); !rest.empty(); rest = rest.subspan(1 + words_.size())) {
            const usize length = rest.front() >> 16U;
            if (length == 0 || length > rest.size()) {
                return false;
            }
            op = rest.front() & 0xFFFFU;
            words_ = rest.subspan(1, length - 1);
            instruction(op);
        }
        for (usize i = 0; i < group_ids_.size(); ++i) {
            if (group_ids_.at(i) != 0) {
                const auto& size = things_[group_ids_.at(i)];
                shader_.group.at(i) = {.value = size.value, .constant = size.constant};
            }
        }
        // Functions come last, so they are what is missing in a part of a file.
        const bool has_stage = as<u32>(shader_.stage) != 0;
        return complete_ && op == OP_FUNCTION_END && has_stage &&
               std::ranges::all_of(things_, [](const auto& thing) { return !thing.second.called || thing.second.defined; });
    }

  private:
    u32 word(usize i) {
        complete_ = complete_ && i < words_.size();
        return i < words_.size() ? words_[i] : 0;
    }
    std::string_view text(usize i) const {
        const auto rest = words_.subspan(std::min(i, words_.size()));
        const std::string_view chars{rAs<const char*>(rest.data()), rest.size_bytes()};
        return chars.substr(0, chars.find('\0'));
    }
    /// The one whose id is this word
    Thing& thing(usize i) { return things_[word(i)]; }
    u32& offset(u32 type, u32 member) { return offsets_[(u64{type} << 32U) | member]; }

    void instruction(u32 op) {
        switch (op) {
            case OP_CAPABILITY:
                shader_.small_push = shader_.small_push || word(0) == CAPABILITY_PUSH_CONSTANT_16 || word(0) == CAPABILITY_PUSH_CONSTANT_8;
                break;
            case OP_ENTRY_POINT:
                shader_.stage = stageOf(word(0));
                thing(1).called = true;
                complete_ = complete_ && text(2) == "main";
                break;
            case OP_EXECUTION_MODE:
                if (word(1) == MODE_LOCAL_SIZE) {
                    shader_.group = {Shader::Size{word(2)}, Shader::Size{word(3)}, Shader::Size{word(4)}};
                }
                break;
            case OP_EXECUTION_MODE_ID:
                if (word(1) == MODE_LOCAL_SIZE_ID) {
                    group_ids_ = {word(2), word(3), word(4)};
                }
                break;
            case OP_NAME:
                thing(0).name = text(1);
                break;
            case OP_DECORATE:
                decorate(thing(0), word(1));
                break;
            case OP_MEMBER_DECORATE:
                if (word(2) == DECORATION_OFFSET) {
                    offset(word(0), word(1)) = word(3);
                }
                break;
            case OP_TYPE_BOOL:
                thing(0).bytes = sizeof(vk::Bool32);
                break;
            case OP_TYPE_INT:
                thing(0).type = word(2) != 0 ? Shader::Type::INT : Shader::Type::UINT;
                thing(0).bytes = word(1) / 8;
                break;
            case OP_TYPE_FLOAT:
                thing(0).type = Shader::Type::FLOAT;
                thing(0).bytes = word(1) / 8;
                break;
            case OP_TYPE_VECTOR:
            case OP_TYPE_MATRIX:
                thing(0).bytes = thing(1).bytes * word(2);
                break;
            case OP_TYPE_ARRAY:
                thing(0).count = thing(2).value;
                thing(0).bytes = thing(0).count * thing(0).stride;
                break;
            case OP_TYPE_STRUCT:
                for (u32 i = 1; i < words_.size(); ++i) {
                    thing(0).bytes = std::max(thing(0).bytes, offset(word(0), i - 1) + thing(i).bytes);
                }
                break;
            case OP_TYPE_POINTER:
                thing(0).pointee = word(2);
                [[fallthrough]];
            case OP_TYPE_FORWARD_POINTER:
                thing(0).bytes = sizeof(vk::DeviceAddress);
                break;
            case OP_CONSTANT:
                thing(1).value = word(2);
                break;
            case OP_SPEC_CONSTANT:
                thing(1).value = word(2);
                [[fallthrough]];
            case OP_SPEC_CONSTANT_TRUE:
            case OP_SPEC_CONSTANT_FALSE:
                constant(thing(0), thing(1));
                break;
            case OP_VARIABLE:
                variable(things_[thing(0).pointee], thing(1), word(2));
                break;
            case OP_FUNCTION:
                thing(1).defined = true;
                break;
            case OP_FUNCTION_CALL:
                thing(2).called = true;
                break;
            default:
                break;
        }
    }

    void decorate(Thing& thing, u32 decoration) {
        if (decoration == DECORATION_SPEC_ID) {
            thing.constant = word(2);
        } else if (decoration == DECORATION_LOCATION) {
            thing.location = word(2);
        } else if (decoration == DECORATION_ARRAY_STRIDE) {
            thing.stride = word(2);
        }
    }

    void constant(const Thing& type, const Thing& constant) {
        if (constant.constant && !constant.name.empty() && type.bytes == sizeof(u32)) {
            shader_.constants.emplace_back(std::string{constant.name}, *constant.constant, type.type);
        }
    }

    void variable(const Thing& type, const Thing& variable, u32 storage) {
        if (storage == STORAGE_PUSH_CONSTANT) {
            shader_.push_bytes = type.bytes;
        } else if (storage == STORAGE_OUTPUT && variable.location) {
            for (u32 i = *variable.location; i < std::min(*variable.location + type.count, 32U); ++i) {
                shader_.outputs |= bit(i);
            }
        }
    }

  private:
    Shader& shader_;
    std::span<const u32> words_;  // Of the instruction, after the first one
    bool complete_ = true;
    std::unordered_map<u32, Thing> things_;
    std::unordered_map<u64, u32> offsets_;  // Of the members of structs
    std::array<u32, 3> group_ids_{};
};
}  // namespace

std::optional<Shader> Shader::read(std::span<const u8> file) {
    Shader ret;
    if (file.size() % sizeof(u32) != 0 || file.size() < HEADER * sizeof(u32)) {
        return {};
    }
    ret.code.resize(file.size() / sizeof(u32));
    std::memcpy(ret.code.data(), file.data(), file.size());
    if (ret.code.front() != MAGIC || !Reader{ret}.read()) {
        return {};
    }
    return ret;
}
}  // namespace mle
