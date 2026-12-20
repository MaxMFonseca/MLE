file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

add_executable(Stress ${sources})
target_link_libraries(Stress PRIVATE MLE GTest::gtest_main)
mle_compile_options(Stress)
mle_windows_manifest(Stress)
mle_precompile(Stress Pch.h)
target_compile_options(Stress PRIVATE -fno-access-control)
target_compile_definitions(Stress PRIVATE "MLE_TEST_RES=\"${CMAKE_CURRENT_SOURCE_DIR}/../Unit/res\"")
target_include_directories(Stress PRIVATE ..)
mle_add_resources(Stress)

add_test(NAME Stress COMMAND Stress)
mle_test_properties(Stress LABELS unit TIMEOUT 600)
