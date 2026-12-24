file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

add_executable(Engine ${sources})
target_link_libraries(Engine PRIVATE MLE GTest::gtest)
mle_compile_options(Engine)
mle_precompile(Engine Pch.h)
target_compile_options(Engine PRIVATE -fno-access-control)
mle_stage_resources(Engine RES res)

add_test(NAME Engine COMMAND Engine WORKING_DIRECTORY $<TARGET_FILE_DIR:Engine>)
set_tests_properties(Engine PROPERTIES LABELS engine TIMEOUT 300)
