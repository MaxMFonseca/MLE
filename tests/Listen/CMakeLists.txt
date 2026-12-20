add_executable(Listen Listen.cpp)
target_link_libraries(Listen PRIVATE MLE)
mle_compile_options(Listen)
mle_windows_manifest(Listen)
mle_add_resources(Listen)  # It needs none, but on Windows this brings the DLLs.
