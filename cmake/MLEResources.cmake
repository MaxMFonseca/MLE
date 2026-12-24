# Shaders are compiled into the build folder, and resources end up next to the executable:
#
#   res/<class>/mle   engine resources     (res/ in this repository)
#   res/<class>/i     the game's resources (its RES folder)
#
# Linux links the source folders, so a changed Lua file is there on the next start. Windows needs extra rights
# for links, so files are copied there on each build.

find_program(MLE_GLSLANG NAMES glslangValidator HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin" REQUIRED)

# Compiles every shader below dir into out_dir as <name>.spv and adds the results to out_var.
function(mle_compile_shaders dir out_dir out_var)
  file(GLOB_RECURSE shaders CONFIGURE_DEPENDS
    "${dir}/*.vert" "${dir}/*.frag" "${dir}/*.comp" "${dir}/*.geom" "${dir}/*.tesc" "${dir}/*.tese")

  set(outputs ${${out_var}})
  foreach(shader IN LISTS shaders)
    file(RELATIVE_PATH name "${dir}" "${shader}")
    set(output "${out_dir}/${name}.spv")
    get_filename_component(output_dir "${output}" DIRECTORY)
    file(MAKE_DIRECTORY "${output_dir}")
    add_custom_command(
      OUTPUT "${output}"
      COMMAND "${MLE_GLSLANG}" --quiet -V "-I${dir}" "-I${MLE_ROOT}/res/shaders" --depfile "${output}.d" -o "${output}" "${shader}"
      DEPENDS "${shader}"
      DEPFILE "${output}.d"
      COMMENT "Shader ${name}"
      VERBATIM)
    list(APPEND outputs "${output}")
  endforeach()

  # The program sees all of out_dir, so the results of deleted shaders have to go.
  file(GLOB_RECURSE compiled "${out_dir}/*.spv")
  foreach(file IN LISTS compiled)
    if(NOT file IN_LIST outputs)
      file(REMOVE "${file}" "${file}.d")
    endif()
  endforeach()

  set(${out_var} ${outputs} PARENT_SCOPE)
endfunction()

# One set of engine shaders, shared by every executable.
function(mle_engine_shaders)
  if(NOT TARGET mle_shaders)
    set(outputs "")
    mle_compile_shaders("${MLE_ROOT}/res/shaders" "${CMAKE_BINARY_DIR}/shaders/mle" outputs)
    add_custom_target(mle_shaders DEPENDS ${outputs})
  endif()
endfunction()

# mle_stage_resources(<target> [RES <dir>])
function(mle_stage_resources target)
  cmake_parse_arguments(ARG "" "RES" "" ${ARGN})

  mle_engine_shaders()
  add_dependencies(${target} mle_shaders)

  set(classes lua textures fonts sounds models)
  set(stage "$<TARGET_FILE_DIR:${target}>/res")
  set(links "${MLE_ROOT}/res|${stage}|mle")
  set(shader_links "${CMAKE_BINARY_DIR}/shaders/mle|${stage}/shaders/mle")

  if(ARG_RES)
    get_filename_component(res "${ARG_RES}" ABSOLUTE)
    list(APPEND links "${res}|${stage}|i")
    set(outputs "")
    mle_compile_shaders("${res}/shaders" "${CMAKE_BINARY_DIR}/shaders/${target}" outputs)
    add_custom_target(${target}_shaders DEPENDS ${outputs})
    add_dependencies(${target} ${target}_shaders)
    list(APPEND shader_links "${CMAKE_BINARY_DIR}/shaders/${target}|${stage}/shaders/i")
  endif()

  add_custom_target(${target}_res ALL
    COMMAND "${CMAKE_COMMAND}" "-DCLASSES=${classes}" "-DROOTS=${links}" "-DFOLDERS=${shader_links}"
            -P "${MLE_ROOT}/cmake/StageResources.cmake"
    COMMENT "Resources of ${target}"
    VERBATIM)
  add_dependencies(${target}_res mle_shaders)
  if(TARGET ${target}_shaders)
    add_dependencies(${target}_res ${target}_shaders)
  endif()
  add_dependencies(${target} ${target}_res)

  # DLLs of everything the target links.
  if(WIN32)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:${target}> $<TARGET_FILE_DIR:${target}>
      COMMAND_EXPAND_LISTS)
  endif()
endfunction()
