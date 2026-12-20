file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

add_executable(Gpu ${sources})
target_link_libraries(Gpu PRIVATE MLECardKit GTest::gtest)
mle_compile_options(Gpu)
mle_windows_manifest(Gpu)
mle_precompile(Gpu Pch.h)
target_compile_options(Gpu PRIVATE -fno-access-control)
target_include_directories(Gpu PRIVATE ..)
mle_add_resources(Gpu RES res)

add_test(NAME Gpu COMMAND Gpu)
mle_test_properties(Gpu LABELS gpu TIMEOUT 300)

# Once more with a queue for uploads, which lavapipe does not have.
if(LINUX)
  find_library(MLE_LAVAPIPE vulkan_lvp)
endif()
if(MLE_LAVAPIPE)
  add_library(ThreeQueues MODULE driver/ThreeQueues.cpp)
  mle_compile_options(ThreeQueues)
  target_link_libraries(ThreeQueues PRIVATE mle_external)
  target_compile_definitions(ThreeQueues PRIVATE MLE_LAVAPIPE="${MLE_LAVAPIPE}")
  set(driver "${CMAKE_CURRENT_BINARY_DIR}/ThreeQueues.json")
  file(GENERATE OUTPUT "${driver}"
    CONTENT [[{"file_format_version": "1.0.1", "ICD": {"library_path": "$<TARGET_FILE:ThreeQueues>", "api_version": "1.3.0"}}]])
  add_test(NAME Gpu.Queues COMMAND Gpu)
  mle_test_properties(Gpu.Queues LABELS gpu TIMEOUT 300)
  # This driver frees all of its memory, so what is left belongs to the engine.
  set_property(TEST Gpu.Queues APPEND PROPERTY ENVIRONMENT "VK_DRIVER_FILES=${driver}" "VK_ICD_FILENAMES=${driver}" "ASAN_OPTIONS=detect_leaks=1")
endif()
