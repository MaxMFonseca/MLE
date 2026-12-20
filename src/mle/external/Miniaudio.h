#pragma once

// miniaudio with only the parts that the engine uses. Always include this file, never miniaudio.h: these macros change its structs.
#define MA_NO_ENCODING
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#define MA_ENABLE_ALSA
#define MA_ENABLE_NULL
#define MA_ENABLE_PULSEAUDIO
#define MA_ENABLE_WASAPI
#include <miniaudio.h>
