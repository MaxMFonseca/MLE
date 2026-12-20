# Changes and deletes shaders, and looks at what the program would see after the next build.
cmake_minimum_required(VERSION 3.25)

set(build "${TEMP}/build")
file(REMOVE_RECURSE "${TEMP}")
file(WRITE "${TEMP}/res/ui/box.vert" "#version 460\nvoid main() { gl_Position = vec4(0); }\n")
file(WRITE "${TEMP}/res/flash.frag" "#version 460\n#extension GL_GOOGLE_include_directive : require\n#include \"color.glsl\"\n"
  "layout(location = 0) out vec4 color;\nvoid main() { color = vec4(COLOR); }\n")
file(WRITE "${TEMP}/res/color.glsl" "#define COLOR 0.0\n")
file(WRITE "${TEMP}/CMakeLists.txt" "cmake_minimum_required(VERSION 3.25)\nproject(Shaders LANGUAGES NONE)\ninclude(\"${MLE_ROOT}/cmake/MLEResources.cmake\")\n"
  "mle_compile_shaders(shaders \"${TEMP}/res\" \"${build}/compiled\")\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${TEMP}" -B "${build}" -G "${GENERATOR}" "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}" OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)

function(build)
  execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --target shaders OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
endfunction()

function(expect_files)
  file(GLOB_RECURSE files RELATIVE "${build}/compiled" "${build}/compiled/*")
  if(NOT files STREQUAL ARGN)
    message(SEND_ERROR "Expected ${ARGN}, got ${files}")
  endif()
endfunction()

build()
expect_files(flash.frag.spv ui/box.vert.spv)

# A file that a shader includes. The clock of a file system may need a moment until it gives another time.
file(SHA1 "${build}/compiled/flash.frag.spv" before)
set(after "${before}")
while(after STREQUAL before)
  file(WRITE "${TEMP}/res/color.glsl" "#define COLOR 1.0\n")
  build()
  file(SHA1 "${build}/compiled/flash.frag.spv" after)
endwhile()

file(REMOVE "${TEMP}/res/ui/box.vert")
file(WRITE "${TEMP}/res/new.comp" "#version 460\nvoid main() {}\n")
build()
expect_files(flash.frag.spv new.comp.spv)
