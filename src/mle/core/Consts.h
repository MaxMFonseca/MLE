#pragma once

#include "mle/math/Types.h"

#ifndef NDEBUG
#define MLE_IS_DEBUG_BUILD
#endif

#ifndef MLE_MAX_LOG_LEVEL
#ifdef MLE_IS_DEBUG_BUILD
#define MLE_MAX_LOG_LEVEL TRACE
#else
#define MLE_MAX_LOG_LEVEL INFO
#endif
#endif

#ifndef MLE_DEFAULT_LOG_LEVEL_STDOUT
#define MLE_DEFAULT_LOG_LEVEL_STDOUT INFO
#endif

namespace mle {
/// Severity of a log message.
enum class LogLevel : u8 {
    TRACE,     ///< Every step, for hunting one bug.
    DEBUG,     ///< Useful while developing.
    INFO,      ///< Normal events, e.g. the selected GPU.
    WARN,      ///< Something is odd, but the game goes on as intended.
    ERROR,     ///< Something is missing or replaced by a fallback.
    CRITICAL,  ///< The program ends.
    OFF        ///< Nothing is logged.
};

/// Whether asserts are on.
#ifdef MLE_IS_DEBUG_BUILD
constexpr bool IS_DEBUG_BUILD = true;
#else
constexpr bool IS_DEBUG_BUILD = false;
#endif

/// Maximum log level compiled into the binary.
constexpr LogLevel MAX_LOG_LEVEL = LogLevel::MLE_MAX_LOG_LEVEL;

/// Default log level for standard output.
constexpr LogLevel DEFAULT_LOG_LEVEL_STDOUT = LogLevel::MLE_DEFAULT_LOG_LEVEL_STDOUT;

constexpr auto ENGINE_NAME = "MLE";
/// From project(MLE VERSION ...) in CMakeLists.txt.
constexpr auto ENGINE_VERSION = MLE_VERSION;

/// Folders below Paths::i().res().
struct ResPath {
    static constexpr auto USER_SUBDIR = "i";  ///< What belongs to the game, not to the engine.
    static constexpr auto LUA = "lua";
    static constexpr auto TEXTURES = "textures";
    static constexpr auto SHADERS = "shaders";
    static constexpr auto FONTS = "fonts";
    static constexpr auto MODELS = "models";
    static constexpr auto SOUNDS = "sounds";
};

/// Data that two threads write goes on different cache lines.
constexpr std::size_t CACHELINE = 64;
}  // namespace mle
