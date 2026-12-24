# mle_add_game(<name> SOURCES <files...> [RES <dir>])
#
#   add_subdirectory(external/MLE)
#   file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp")
#   mle_add_game(MyGame SOURCES ${sources} RES res)
#
# Builds build/<preset>/bin/MyGame/MyGame and places the compiled shaders and the resources next to it.
function(mle_add_game name)
  cmake_parse_arguments(ARG "" "RES" "SOURCES" ${ARGN})
  if(NOT ARG_SOURCES)
    message(FATAL_ERROR "mle_add_game(${name}): SOURCES is missing.")
  endif()

  add_executable(${name} ${ARG_SOURCES})
  target_link_libraries(${name} PRIVATE MLE)
  mle_windows_manifest(${name})
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/${name}")
  if(ARG_RES)
    mle_stage_resources(${name} RES "${ARG_RES}")
  else()
    mle_stage_resources(${name})
  endif()
endfunction()
