#pragma once

// windows.h without the macros that break the engine: min, max, and ERROR from the graphics part.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define NOGDI
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
