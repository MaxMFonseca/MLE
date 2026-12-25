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

# stb: images, fonts, and unpacking of zip files
target_include_directories(mle_external_core SYSTEM INTERFACE stb)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # std::stacktrace, and std::atomic of 16 bytes
  target_link_libraries(mle_external_core INTERFACE stdc++exp atomic)
elseif(WIN32)
  # Minidumps of crashes
  target_link_libraries(mle_external_core INTERFACE dbghelp)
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

# Vulkan and VMA: graphics
find_package(Vulkan REQUIRED)
find_path(VMA_INCLUDE_DIR vk_mem_alloc.h HINTS ${Vulkan_INCLUDE_DIR}/vma REQUIRED)
target_link_libraries(mle_external INTERFACE Vulkan::Vulkan)
target_include_directories(mle_external SYSTEM INTERFACE ${VMA_INCLUDE_DIR})

# SPIRV-Reflect: reads shader interfaces
set(SPIRV_REFLECT_STATIC_LIB ON CACHE BOOL "" FORCE)
set(SPIRV_REFLECT_EXECUTABLE OFF CACHE BOOL "" FORCE)
add_subdirectory(SPIRV-Reflect SYSTEM)
target_link_libraries(mle_external INTERFACE spirv-reflect-static)

# OpenAL: sound
if(WIN32)
  find_package(OpenAL CONFIG REQUIRED)  # CMake's own module only finds <al.h>, and the engine includes <AL/al.h>.
else()
  find_package(OpenAL REQUIRED)
endif()
target_link_libraries(mle_external INTERFACE OpenAL::OpenAL)

# dr_libs: WAV files
target_include_directories(mle_external SYSTEM INTERFACE dr_libs)
