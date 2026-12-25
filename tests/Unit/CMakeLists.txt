file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

add_executable(Unit ${sources})
target_link_libraries(Unit PRIVATE MLE MLELightKit GTest::gtest_main bc7decomp)
mle_compile_options(Unit)
mle_windows_manifest(Unit)
mle_precompile(Unit Pch.h)
target_compile_options(Unit PRIVATE -fno-access-control)
target_compile_definitions(Unit PRIVATE "MLE_TEST_RES=\"${CMAKE_CURRENT_SOURCE_DIR}/res\"")
target_include_directories(Unit PRIVATE ..)
mle_add_resources(Unit)

# Reads the pictures that the engine has compressed.
add_library(bc7decomp STATIC ${MLE_ROOT}/external/bc7enc/bc7decomp.cpp)
target_include_directories(bc7decomp SYSTEM INTERFACE ${MLE_ROOT}/external/bc7enc)
target_compile_options(bc7decomp PRIVATE -w)

add_test(NAME Unit COMMAND Unit)
# In any order, and with a new process for every death test, as it always is on Windows.
add_test(NAME Unit.Shuffled COMMAND Unit --gtest_shuffle --gtest_repeat=3 --gtest_brief=1 --gtest_death_test_style=threadsafe)
mle_test_properties(Unit Unit.Shuffled LABELS unit TIMEOUT 900)
