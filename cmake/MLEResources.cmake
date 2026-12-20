# Next to every program is a file layers.txt. It says which folders the file system of the program consists of, the lowest first:
#
#   mle = /home/me/MLE/res                                               the files of the engine
#   mle = /home/me/my_game/build/debug/shaders/mle_shaders               its shaders, compiled
#   game = /home/me/my_game/res                                          the files of the game
#   game = /home/me/my_game/build/debug/shaders/MyGame_game_shaders
#   game = /home/me/my_game/build/cooked/MyGame/game                     its models and pictures, cooked
#
# So a program reads its files where somebody edits them, and nothing is copied. cmake --install copies them, and writes a layers.txt
# with folders next to the program.

find_program(MLE_GLSLANG NAMES glslangValidator HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin" REQUIRED)

# mle_compile_shaders(<target> <dir> <out_dir> [<more options for glslang...>])
# Compiles every shader below dir into out_dir as <name>.spv, whenever the target is built.
function(mle_compile_shaders target dir out_dir)
  file(GLOB_RECURSE shaders CONFIGURE_DEPENDS
    "${dir}/*.vert" "${dir}/*.frag" "${dir}/*.comp" "${dir}/*.geom" "${dir}/*.tesc" "${dir}/*.tese")

  set(outputs "")
  foreach(shader IN LISTS shaders)
    file(RELATIVE_PATH name "${dir}" "${shader}")
    set(output "${out_dir}/${name}.spv")
    set(includes "${CMAKE_BINARY_DIR}/CMakeFiles/${target}/${name}.d")  # Everything in out_dir would be a file of the game.
    foreach(file IN ITEMS "${output}" "${includes}")
      get_filename_component(folder "${file}" DIRECTORY)
      file(MAKE_DIRECTORY "${folder}")
    endforeach()
    add_custom_command(
      OUTPUT "${output}"
      COMMAND "${MLE_GLSLANG}" --quiet --target-env vulkan1.3 -V $<$<CONFIG:Debug>:-g> "-I${dir}" ${ARGN}
              --depfile "${includes}" -o "${output}" "${shader}"
      DEPENDS "${shader}"
      DEPFILE "${includes}"
      COMMENT "Shader ${name}"
      COMMAND_EXPAND_LISTS
      VERBATIM)
    list(APPEND outputs "${output}")
  endforeach()
  file(MAKE_DIRECTORY "${out_dir}")

  # The program sees all of out_dir, so the results of deleted shaders have to go.
  file(GLOB_RECURSE compiled "${out_dir}/*")
  foreach(file IN LISTS compiled)
    if(NOT file IN_LIST outputs)
      file(REMOVE "${file}")
    endif()
  endforeach()

  add_custom_target(${target} DEPENDS ${outputs})
endfunction()

# All presets share the cooked files, so only the first build of a game takes long.
set(MLE_COOKED_DIR "${CMAKE_SOURCE_DIR}/build/cooked" CACHE PATH "Folder for cooked models and pictures")

# mle_cook(<target> <dir> <out_dir>)
# Cooks the models and pictures below dir into out_dir as <name>.cooked, whenever the target is built. It looks by itself for what has changed,
# which takes a moment for thousands of files. A release gets the best quality.
function(mle_cook target dir out_dir)
  file(MAKE_DIRECTORY "${out_dir}")
  add_custom_target(${target}
    COMMAND MLECook build "${dir}" --out "${out_dir}" --quality $<IF:$<CONFIG:Release>,best,fast>
    COMMENT "Cooking what has changed in ${dir}"
    USES_TERMINAL
    VERBATIM)
endfunction()

# mle_add_layer(<target> <name> <dir> <folder in a release>)
function(mle_add_layer target name dir installed)
  get_filename_component(dir "${dir}" ABSOLUTE)
  if(NOT IS_DIRECTORY "${dir}")
    message(FATAL_ERROR "${target}: there is no folder ${dir}")
  endif()
  # The files of the engine are only made once, for every program.
  string(REPLACE "/" "_" made "${target}_${name}")
  set(cooked "${MLE_COOKED_DIR}/${target}/${name}")
  if(name STREQUAL "mle")
    set(made mle)
    set(cooked "${MLE_COOKED_DIR}/mle")
  endif()
  set(shaders ${made}_shaders)
  set(compiled "${CMAKE_BINARY_DIR}/shaders/${shaders}")
  # A shader includes files of its own layer and of those below.
  get_property(below TARGET ${target} PROPERTY MLE_SHADER_INCLUDES)
  if(NOT TARGET ${shaders})
    mle_compile_shaders(${shaders} "${dir}" "${compiled}" ${below})
  endif()
  add_dependencies(${target} ${shaders})
  set_property(TARGET ${target} PROPERTY MLE_SHADER_INCLUDES "-I${dir}" ${below})

  # Structs that C++ and shaders share are in headers there: #include "shaders/water.h"
  target_include_directories(${target} PRIVATE "${dir}")

  set_property(TARGET ${target} APPEND_STRING PROPERTY MLE_LAYERS "${name} = ${dir}\n${name} = ${compiled}\n")
  set_property(TARGET ${target} APPEND_STRING PROPERTY MLE_INSTALLED_LAYERS "${name} = ${installed}\n")

  get_target_property(is_installed ${target} MLE_INSTALL)
  if(is_installed)
    if(NOT TARGET ${made}_cooked)
      mle_cook(${made}_cooked "${dir}" "${cooked}")
    endif()
    add_dependencies(${target} ${made}_cooked)
    set_property(TARGET ${target} APPEND_STRING PROPERTY MLE_LAYERS "${name} = ${cooked}\n")

    # CMake copies a link as a link, and what it leads to is not on the computer of a player.
    file(GLOB_RECURSE files "${dir}/*")
    foreach(file IN LISTS files)
      if(IS_SYMLINK "${file}")
        message(SEND_ERROR "${file} is a link, and players would not get the file it leads to. Put the file itself there")
      endif()
    endforeach()
    # Without what a player does not need. The files that shaders include stay, because the shaders of mods include them too.
    set(patterns ".*" "*.vert" "*.frag" "*.comp" "*.geom" "*.tesc" "*.tese")
    foreach(ending "[pP][nN][gG]" "[jJ][pP][gG]" "[jJ][pP][eE][gG]" "[gG][lL][bB]" "[gG][lL][tT][fF]")
      list(APPEND patterns "*.${ending}" "*.${ending}.lua")
    endforeach()
    set(excluded "")
    foreach(pattern IN LISTS patterns)
      list(APPEND excluded PATTERN "${pattern}" EXCLUDE)
    endforeach()
    string(REGEX REPLACE "([][+.*()^$?{}|\\\\])" "\\\\\\1" dir_pattern "${dir}")
    list(APPEND excluded REGEX "^${dir_pattern}/cook\\.lua$" EXCLUDE)  # Another folder may have a file with this name.
    # The last build may have been one of another preset, with the quality fast.
    install(CODE "execute_process(COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR} [[$<TARGET_FILE:MLECook>]] build [[${dir}]] --out [[${cooked}]]
      --quality $<IF:$<CONFIG:Release>,best,fast> COMMAND_ERROR_IS_FATAL ANY)" COMPONENT ${target})
    install(DIRECTORY "${dir}/" "${compiled}/" "${cooked}/" DESTINATION "${installed}" COMPONENT ${target} ${excluded})
    # Files like wolf.bin, which only the model wolf.gltf needs. MLECook has written down which ones these are.
    install(CODE "file(STRINGS [[${cooked}/.sources]] sources)
      foreach(source IN LISTS sources)
        file(REMOVE \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${installed}/\${source}\")
      endforeach()" COMPONENT ${target})
  endif()
endfunction()

# Puts the DLLs of everything that the target links next to it.
function(mle_copy_dlls target)
  if(WIN32)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:${target}> $<TARGET_FILE_DIR:${target}>
      COMMAND_EXPAND_LISTS)
  endif()
endfunction()

# mle_add_resources(<target> [RES <dir>] [DLC <dirs...>] [INSTALL])
# INSTALL is for programs that players get, so not for tests: cmake --install copies their files too.
function(mle_add_resources target)
  cmake_parse_arguments(ARG "INSTALL" "RES" "DLC" ${ARGN})
  set_target_properties(${target} PROPERTIES MLE_INSTALL ${ARG_INSTALL})

  mle_add_layer(${target} mle "${MLE_ROOT}/res" engine)
  if(ARG_RES)
    mle_add_layer(${target} game "${ARG_RES}" game)
  endif()
  foreach(dlc IN LISTS ARG_DLC)
    get_filename_component(dlc "${dlc}" ABSOLUTE)  # Without a / at the end, or there is no name.
    get_filename_component(name "${dlc}" NAME)
    mle_add_layer(${target} "dlc/${name}" "${dlc}" "dlc/${name}")
  endforeach()

  file(GENERATE OUTPUT "$<TARGET_FILE_DIR:${target}>/layers.txt" CONTENT "$<TARGET_PROPERTY:${target},MLE_LAYERS>")
  if(ARG_INSTALL)
    set(installed "${CMAKE_CURRENT_BINARY_DIR}/${target}_installed/layers.txt")
    file(GENERATE OUTPUT "${installed}" CONTENT "$<TARGET_PROPERTY:${target},MLE_INSTALLED_LAYERS>")
    install(FILES "${installed}" DESTINATION . COMPONENT ${target})
  endif()
  mle_copy_dlls(${target})
endfunction()
