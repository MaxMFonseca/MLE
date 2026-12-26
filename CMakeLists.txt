cmake_minimum_required(VERSION 3.25)

# Clang is the compiler MLE is developed with, and the presets always use it. Another one: -DCMAKE_CXX_COMPILER=...
if(NOT DEFINED CMAKE_C_COMPILER AND NOT DEFINED ENV{CC})
  find_program(MLE_CLANG NAMES clang)
  if(MLE_CLANG)
    set(CMAKE_C_COMPILER "${MLE_CLANG}" CACHE STRING "C compiler")
  endif()
endif()
if(NOT DEFINED CMAKE_CXX_COMPILER AND NOT DEFINED ENV{CXX})
  find_program(MLE_CLANGXX NAMES clang++)
  if(MLE_CLANGXX)
    set(CMAKE_CXX_COMPILER "${MLE_CLANGXX}" CACHE STRING "C++ compiler")
  endif()
endif()

project(MLE VERSION 0.1.0 LANGUAGES C CXX)

option(MLE_BUILD_TESTS "Build the MLE tests" ${PROJECT_IS_TOP_LEVEL})
option(MLE_BUILD_SAMPLES "Build the games in samples" ${PROJECT_IS_TOP_LEVEL})
option(MLE_WERROR "Treat warnings in MLE itself as errors" ${PROJECT_IS_TOP_LEVEL})
option(MLE_PCH "Precompile the slow third-party headers" ON)
set(MLE_SANITIZE "" CACHE STRING "Sanitizers for MLE and its tests, e.g. address,undefined or thread")
set(MLE_MAX_LOG_LEVEL "" CACHE STRING "Highest log level compiled in, e.g. TRACE or INFO")
set(MLE_DEFAULT_LOG_LEVEL_STDOUT "" CACHE STRING "Default log level of the terminal")

set(MLE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "MLE source folder")
list(APPEND CMAKE_MODULE_PATH "${MLE_ROOT}/cmake")

include(MLECompile)
include(MLEResources)
include(MLEText)
include(MLEGame)

add_subdirectory(external EXCLUDE_FROM_ALL)  # Builds only what the engine needs of it, and nothing of it gets into a release.

# MLECore: no window, no Vulkan, no audio. Tools and fast tests need only this one.
set(MLE_CORE_DIRS core utils math lua game cook)
set(MLE_CORE_FILES lighting/CascadeMath)

file(GLOB_RECURSE MLE_SOURCES CONFIGURE_DEPENDS "src/mle/*.cpp" "src/mle/*.h")
set(MLE_CORE_SOURCES ${MLE_SOURCES})
list(JOIN MLE_CORE_DIRS "|" MLE_CORE_REGEX)
list(JOIN MLE_CORE_FILES "|" MLE_CORE_FILE_REGEX)
list(FILTER MLE_CORE_SOURCES INCLUDE REGEX "/src/mle/((${MLE_CORE_REGEX})/|(${MLE_CORE_FILE_REGEX})\\.)")
list(REMOVE_ITEM MLE_SOURCES ${MLE_CORE_SOURCES})

# Without the optimiser, cooking a game takes minutes. And a * b + c has to be the same everywhere, also where the processor can do it in one
# step. Precompiled headers do not work with other options.
set(MLE_FAST_SOURCES ${MLE_CORE_SOURCES})
list(FILTER MLE_FAST_SOURCES INCLUDE REGEX "/src/mle/(cook/.*|utils/(StbImpl|Hash))\\.cpp$")
set_source_files_properties(${MLE_FAST_SOURCES} PROPERTIES COMPILE_OPTIONS "-ffp-contract=off;$<$<CONFIG:Debug>:-O2>" SKIP_PRECOMPILE_HEADERS ON)
# In a damaged picture, stb copies zero bytes to nowhere, which harms nobody.
set_property(SOURCE src/mle/utils/StbImpl.cpp APPEND PROPERTY COMPILE_OPTIONS -fno-sanitize=nonnull-attribute)

add_library(MLECore STATIC ${MLE_CORE_SOURCES})
target_include_directories(MLECore PUBLIC src res)  # In res are headers that shaders include too.
mle_compile_options(MLECore)
target_link_libraries(MLECore PUBLIC mle_external_core)
mle_precompile(MLECore PchCore.h)
target_compile_definitions(MLECore PUBLIC MLE_VERSION="${PROJECT_VERSION}")
if(MLE_MAX_LOG_LEVEL)
  target_compile_definitions(MLECore PUBLIC MLE_MAX_LOG_LEVEL=${MLE_MAX_LOG_LEVEL})
endif()
if(MLE_DEFAULT_LOG_LEVEL_STDOUT)
  target_compile_definitions(MLECore PUBLIC MLE_DEFAULT_LOG_LEVEL_STDOUT=${MLE_DEFAULT_LOG_LEVEL_STDOUT})
endif()

add_library(MLE STATIC ${MLE_SOURCES})
mle_compile_options(MLE)
target_link_libraries(MLE PUBLIC MLECore mle_external)
mle_precompile(MLE Pch.h)
mle_add_text(MLE mle/ui/Core.lua CORE)

# A debug build has to keep up with the sound card too. In damaged files the numbers of the sound decoders overflow.
set_source_files_properties(src/mle/external/MiniaudioImpl.cpp src/mle/external/QoaImpl.cpp src/mle/external/StbVorbisImpl.cpp
  PROPERTIES COMPILE_OPTIONS "-O2;-fwrapv;-fno-sanitize=float-cast-overflow" SKIP_PRECOMPILE_HEADERS ON)
set_source_files_properties(src/mle/audio/Dsp.cpp PROPERTIES COMPILE_OPTIONS "-O2" SKIP_PRECOMPILE_HEADERS ON)

add_subdirectory(tools/MLECook EXCLUDE_FROM_ALL)  # Every game needs it for its build.

if(MLE_BUILD_SAMPLES)
  add_subdirectory(samples/Arena)
endif()
if(MLE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
