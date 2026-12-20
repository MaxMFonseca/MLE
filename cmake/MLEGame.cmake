# mle_add_game(<name> SOURCES <files...> [RES <dir>] [DLC <dirs...>])
#
#   add_subdirectory(external/MLE)
#   file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp")
#   mle_add_game(MyGame SOURCES ${sources} RES res DLC dlc/ice)
#
# Builds build/<preset>/bin/MyGame/MyGame, which reads its files where they are. Models and pictures are cooked for it, see mle_cook(). A folder
# for players, without a build folder and sources:
#
#   cmake --install build/release --prefix MyGame-1.0                       with --component MyGame when the project has several games
function(mle_add_game name)
  cmake_parse_arguments(ARG "" "RES" "SOURCES;DLC" ${ARGN})
  if(NOT ARG_SOURCES)
    message(FATAL_ERROR "mle_add_game(${name}): SOURCES is missing.")
  endif()

  add_executable(${name} ${ARG_SOURCES})
  target_link_libraries(${name} PRIVATE MLE)
  mle_windows_manifest(${name})
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/${name}")
  mle_add_resources(${name} RES "${ARG_RES}" DLC ${ARG_DLC} INSTALL)

  install(TARGETS ${name} RUNTIME DESTINATION . COMPONENT ${name})
  if(WIN32)
    install(FILES $<TARGET_RUNTIME_DLLS:${name}> DESTINATION . COMPONENT ${name})
  endif()
endfunction()

# mle_add_server(<name> GAME <game> SOURCES <files...>)
#
#   mle_add_server(MyServer GAME MyGame SOURCES src/Server.cpp ${rules})
#
# A program without window, graphics card and sound for the same game, see mle::runServer(). It is next to the game, also in a release, and
# reads the same files. Only the headers that need no window can be used in it.
function(mle_add_server name)
  cmake_parse_arguments(ARG "" "GAME" "SOURCES" ${ARGN})
  if(NOT ARG_SOURCES OR NOT TARGET "${ARG_GAME}")
    message(FATAL_ERROR "mle_add_server(${name}): it needs SOURCES, and a GAME that mle_add_game() has made.")
  endif()

  add_executable(${name} ${ARG_SOURCES})
  target_link_libraries(${name} PRIVATE MLECore)
  mle_windows_manifest(${name})
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/${ARG_GAME}")
  add_dependencies(${name} ${ARG_GAME})  # It makes the files.
  install(TARGETS ${name} RUNTIME DESTINATION . COMPONENT ${ARG_GAME})
endfunction()
