include(FetchContent)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.15.2
  SYSTEM)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

add_subdirectory(Unit)    # Logic. Needs no window, no graphics card and no sound card.
add_subdirectory(Engine)  # Starts the whole engine once.
add_subdirectory(Client)  # Interactive test pages.
