# The program that cooks the files of a game, see mle_add_game(). All of its work is done in src/mle/cook.
add_executable(MLECook Main.cpp)
target_link_libraries(MLECook PRIVATE MLECore)
mle_compile_options(MLECook)
mle_windows_manifest(MLECook)
mle_copy_dlls(MLECook)
set_target_properties(MLECook PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/MLECook")
