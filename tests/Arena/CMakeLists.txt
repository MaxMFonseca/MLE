file(GLOB sources CONFIGURE_DEPENDS "src/*.cpp")
set(arena "${MLE_ROOT}/samples/Arena")

file(GLOB game CONFIGURE_DEPENDS "${arena}/src/*.cpp")
list(REMOVE_ITEM game "${arena}/src/Main.cpp")
add_executable(ArenaTest ${sources} ${game})
target_link_libraries(ArenaTest PRIVATE MLE GTest::gtest)
mle_compile_options(ArenaTest)
mle_windows_manifest(ArenaTest)
mle_precompile(ArenaTest Pch.h)
target_compile_options(ArenaTest PRIVATE -fno-access-control)
target_include_directories(ArenaTest PRIVATE .. "${arena}/src")
target_compile_definitions(ArenaTest PRIVATE MLE_PICTURES="${MLE_ROOT}/tests/pictures")
mle_add_resources(ArenaTest RES "${arena}/res")

add_test(NAME ArenaTest COMMAND ArenaTest --gpu.software --gpu.validation)
mle_test_properties(ArenaTest LABELS engine TIMEOUT 300)

add_test(NAME Arena.Server COMMAND "${CMAKE_COMMAND}" -D "SERVER=$<TARGET_FILE:ArenaServer>" -D "TEMP=${CMAKE_CURRENT_BINARY_DIR}/server"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/Server.cmake")
mle_test_properties(Arena.Server LABELS game TIMEOUT 120)
