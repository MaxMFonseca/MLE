include(FetchContent)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.15.2
  SYSTEM)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# mle_test_properties(<test>... LABELS <label> TIMEOUT <seconds>)
# Each test gets a folder of its own, also for the user, so they can run at the same time and never touch real saves.
function(mle_test_properties)
  cmake_parse_arguments(ARG "" "LABELS;TIMEOUT" "" ${ARGN})
  foreach(test IN LISTS ARG_UNPARSED_ARGUMENTS)
    set(dir "${CMAKE_BINARY_DIR}/tests/user/${test}")
    set_tests_properties(${test} PROPERTIES LABELS ${ARG_LABELS} TIMEOUT ${ARG_TIMEOUT}
      ENVIRONMENT "MLE_USER_DIR=${dir};MLE_TEST_DIR=${dir}")
  endforeach()
endfunction()

add_subdirectory(kit/light)  # Scenes and exact answers for tests of the lighting.
add_subdirectory(kit/card)   # The same scenes on the graphics card.
add_subdirectory(Unit)       # Logic. Needs no window, no graphics card and no sound card.
add_subdirectory(Gpu)        # The graphics card without a window. Every message of the Vulkan validation layer is a failure.
add_subdirectory(Stress)     # Damaged files, many threads, and times to look at. Needs seconds.
add_subdirectory(Engine)     # Starts the whole engine.
add_subdirectory(Game)       # A small game, as others make them. Also what players get.
add_subdirectory(Arena)      # Plays the sample game without a window.
add_subdirectory(Listen)     # No test: a program that plays your music in both formats.
add_subdirectory(Cascades)   # No test: a program that measures indirect light and draws pictures of it.
