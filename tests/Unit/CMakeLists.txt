file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

add_executable(Unit ${sources})
target_link_libraries(Unit PRIVATE MLE GTest::gtest_main)
mle_compile_options(Unit)
mle_precompile(Unit Pch.h)
target_compile_options(Unit PRIVATE -fno-access-control)
mle_stage_resources(Unit RES res)

add_test(NAME Unit COMMAND Unit WORKING_DIRECTORY $<TARGET_FILE_DIR:Unit>)
add_test(NAME Unit.Shuffled COMMAND Unit --gtest_shuffle --gtest_repeat=3 --gtest_brief=1
  WORKING_DIRECTORY $<TARGET_FILE_DIR:Unit>)
set_tests_properties(Unit Unit.Shuffled PROPERTIES LABELS unit TIMEOUT 120)
