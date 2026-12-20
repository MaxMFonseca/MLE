# Text files that are a part of the program.

# Writes the header of one: cmake -DFILE=... -DHEADER=... -DNAME=... -P MLEText.cmake
if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  file(READ "${FILE}" text)
  file(WRITE "${HEADER}" "#pragma once\n\nconstexpr const char* ${NAME} = R\"text(${text})text\";\n")
  return()
endif()

# mle_add_text(<target> <file> <NAME>)
# The sources of the target can say #include "<file>.h", and then NAME is everything that is in the file. The path of the file begins in the
# folder src. The header is made again whenever somebody has changed the file.
function(mle_add_text target file name)
  set(source "${CMAKE_CURRENT_SOURCE_DIR}/src/${file}")
  set(headers "${CMAKE_CURRENT_BINARY_DIR}/text")
  add_custom_command(
    OUTPUT "${headers}/${file}.h"
    COMMAND "${CMAKE_COMMAND}" "-DFILE=${source}" "-DHEADER=${headers}/${file}.h" "-DNAME=${name}" -P "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
    DEPENDS "${source}" "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
    COMMENT "Text ${file}"
    VERBATIM)
  target_sources(${target} PRIVATE "${headers}/${file}.h")
  target_include_directories(${target} PRIVATE "${headers}")
endfunction()
