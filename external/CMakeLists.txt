# Two bundles: mle_external_core is what MLECore needs, mle_external adds window, graphics and sound.
add_library(mle_external_core INTERFACE)
add_library(mle_external INTERFACE)

# spdlog: logging
add_subdirectory(spdlog SYSTEM)
target_link_libraries(mle_external_core INTERFACE spdlog::spdlog)
target_compile_definitions(mle_external_core INTERFACE SPDLOG_NO_EXCEPTIONS)

# GLM: math
add_subdirectory(glm SYSTEM)
target_link_libraries(mle_external_core INTERFACE glm::glm)
target_compile_definitions(mle_external_core INTERFACE
  GLM_ENABLE_EXPERIMENTAL GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_RADIANS)

# LuaJIT and sol2: scripting
include(LuaJIT)
target_link_libraries(mle_external_core INTERFACE LuaJIT::LuaJIT)
target_include_directories(mle_external_core SYSTEM INTERFACE sol2/include)
# Without SOL_ALL_SAFETIES_ON a release build calls Lua unprotected, and an error in a script ends the game.
# Without SOL_EXCEPTIONS_ALWAYS_UNSAFE sol2 does not check the arguments of C++ functions when it runs on LuaJIT.
target_compile_definitions(mle_external_core INTERFACE
  SOL_NO_EXCEPTIONS SOL_ALL_SAFETIES_ON=1 SOL_EXCEPTIONS_ALWAYS_UNSAFE=1 SOL_LUAJIT_USE_EXCEPTION_TRAMPOLINE=0)

# EnTT: entities
target_include_directories(mle_external_core SYSTEM INTERFACE entt/single_include)
target_compile_definitions(mle_external_core INTERFACE ENTT_NOEXCEPTION)

# stb: images, fonts, OGG, and unpacking of zip files
target_include_directories(mle_external_core SYSTEM INTERFACE stb)

# For cooking, with the same options as src/mle/cook. Without the optimiser it would take minutes, so a debug build has it too.
# cgltf: reads glTF. meshoptimizer: levels of detail and the order of triangles. bc7enc: compresses pictures
target_include_directories(mle_external_core SYSTEM INTERFACE cgltf)
add_subdirectory(meshoptimizer SYSTEM)
target_compile_options(meshoptimizer PRIVATE -ffp-contract=off $<$<CONFIG:Debug>:-O2>)
add_library(bc7enc STATIC bc7enc/bc7enc.c)
target_include_directories(bc7enc SYSTEM INTERFACE bc7enc)
target_compile_options(bc7enc PRIVATE -w -ffp-contract=off $<$<CONFIG:Debug>:-O2>)
target_link_libraries(mle_external_core INTERFACE meshoptimizer bc7enc)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # std::stacktrace, and std::atomic of 16 bytes
  target_link_libraries(mle_external_core INTERFACE stdc++exp atomic)
elseif(WIN32)
  # Minidumps of crashes, and the network
  target_link_libraries(mle_external_core INTERFACE dbghelp ws2_32)
endif()

# SDL: window and input
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
if(NOT WIN32)
  # Inside the program. Otherwise a release would need an SDL that the player has, or a path to one.
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
endif()
add_subdirectory(SDL SYSTEM)
target_link_libraries(mle_external INTERFACE SDL3::SDL3)

# Vulkan headers and VMA: graphics. Nothing links to Vulkan, the engine loads it when it starts.
target_include_directories(mle_external SYSTEM INTERFACE Vulkan-Headers/include VulkanMemoryAllocator/include)

# Header-only: miniaudio (sound cards, WAV, FLAC, MP3), QOA (music)
target_include_directories(mle_external SYSTEM INTERFACE miniaudio qoa)
