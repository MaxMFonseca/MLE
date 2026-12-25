file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

add_executable(Engine ${sources})
target_link_libraries(Engine PRIVATE MLE GTest::gtest)
mle_compile_options(Engine)
mle_windows_manifest(Engine)
mle_precompile(Engine Pch.h)
target_compile_options(Engine PRIVATE -fno-access-control)
target_include_directories(Engine PRIVATE ..)
mle_add_resources(Engine)

add_test(NAME Engine COMMAND Engine --gpu.software --gpu.validation)
# Three times in one program, with a new engine each time.
add_test(NAME Engine.Restart COMMAND Engine --gpu.software --gpu.validation --gtest_repeat=3 --gtest_recreate_environments_when_repeating)
mle_test_properties(Engine Engine.Restart LABELS engine TIMEOUT 300)
