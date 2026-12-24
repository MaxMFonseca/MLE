file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

add_executable(Unit ${sources})
target_link_libraries(Unit PRIVATE MLE GTest::gtest_main)
mle_compile_options(Unit)
mle_windows_manifest(Unit)
mle_precompile(Unit Pch.h)
target_compile_options(Unit PRIVATE -fno-access-control)
target_include_directories(Unit PRIVATE ..)
mle_stage_resources(Unit RES res)

add_test(NAME Unit COMMAND Unit)
add_test(NAME Unit.Shuffled COMMAND Unit --gtest_shuffle --gtest_repeat=3 --gtest_brief=1)
mle_test_properties(Unit Unit.Shuffled LABELS unit TIMEOUT 120)
