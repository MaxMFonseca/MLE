#pragma once

// windows.h without the macros that break the engine: min, max, near, far, DELETE, and ERROR from the graphics part.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define NOGDI
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef DELETE
#undef near
#undef far
#undef FAR
#define FAR  // It was far, and other headers of Windows use it
#endif
