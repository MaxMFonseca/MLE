#pragma once

#include <expected>

#include "mle/utils/Enum.h"

namespace mle {
/// Represents the outcome of an operation. Everything from NOK on is an error.
enum class [[nodiscard]] Result : u8 {
    OK,                        ///< Operation succeeded.
    NOT_READY,                 ///< Resource or operation not ready yet, e.g. waiting for the GPU.
    CURSOR_NOT_INSIDE_WINDOW,  ///< Cursor is not inside the window.
    DISABLED,                  ///< Feature is disabled.
    CANCELLED,                 ///< Somebody stopped the operation before it was done.

    NOK,                ///< Generic error. Try to avoid. Bad practice! Adding new values here is easy!
    TIMEOUT,            ///< It is not done yet. Nothing that belongs to it may be reused.
    INVALID_ARGUMENT,   ///< Invalid argument provided.
    OUT_OF_RANGE,       ///< Value out of acceptable range.
    NOT_FOUND,          ///< Requested resource not found.
    FAILED_TO_OPEN,     ///< Failed to open a resource (e.g. file, network).
    FAILED_TO_WRITE,    ///< Failed to write a file, e.g. because the disk is full.
    ALLOCATION_FAILED,  ///< Memory allocation failed.
    FAILED_TO_CREATE,   ///< Failed to create a resource (e.g. texture, buffer).
    PARSE_ERROR,        ///< Text or data is not in the expected format.
    CORRUPTED,          ///< Data does not match its checksum.
    VERSION_MISMATCH,   ///< Data was written by an incompatible version.
    LUA_ERROR,          ///< A mistake in a script. It is in the log, with file and line.
    UNSUPPORTED,        ///< The hardware, driver or system cannot do this.
    DEVICE_LOST,        ///< The graphics device is gone.
    OAL_ERROR,          ///< OpenAL error occurred.
};

/// Returns true if the result indicates an error.
[[nodiscard]] constexpr bool isError(Result result) {
    return result >= Result::NOK;
}

/// A convenience alias for returning a value or a Result error.
template <typename T>
using Expected = std::expected<T, Result>;
}  // namespace mle

/// Returns the error to the caller when expr, a Result, is one.
#define MLE_TRY(expr)                                           \
    do {                                                        \
        if (const mle::Result try_r = (expr); isError(try_r)) { \
            return try_r;                                       \
        }                                                       \
    } while (false)
