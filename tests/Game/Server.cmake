# Starts the server of the game like somebody who has only a terminal, and ends it in every way.
cmake_minimum_required(VERSION 3.25)

file(REMOVE_RECURSE "${TEMP}")
file(MAKE_DIRECTORY "${TEMP}")
# No screen, and no driver for a graphics card
set(start "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY VK_DRIVER_FILES=/nothing "MLE_USER_DIR=${TEMP}/user")

function(expect code output)
  if(NOT code EQUAL 0)
    message(SEND_ERROR "The server has ended with ${code}:\n${output}")
  endif()
  foreach(text IN LISTS ARGN)
    if(NOT output MATCHES "${text}")
      message(SEND_ERROR "The server has not said \"${text}\":\n${output}")
    endif()
  endforeach()
endfunction()

# Commands from the terminal and the command line
file(WRITE "${TEMP}/commands.txt" "lua 20 + 3\nnonsense\n  \nstop\nlua 40 + 5\n")
execute_process(COMMAND ${start} "${SERVER}" --lua "10 + 1" INPUT_FILE "${TEMP}/commands.txt" OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE code)
expect("${code}" "${output}" "started with bow 10" "main. 11\n" "main. 23\n" "nonsense" "It has saved")
if(output MATCHES "main. 45\n")
  message(SEND_ERROR "Commands after stop have run:\n${output}")
endif()

# The last line of a pipe may have no end.
file(WRITE "${TEMP}/commands.txt" "stop")
execute_process(COMMAND ${start} "${SERVER}" INPUT_FILE "${TEMP}/commands.txt" OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE code TIMEOUT 20)
expect("${code}" "${output}" "It has saved")

# A wish of the system, while there is no terminal
find_program(TIMEOUT timeout)
if(UNIX AND TIMEOUT)
  foreach(signal IN ITEMS INT TERM HUP)
    execute_process(COMMAND ${start} "${TIMEOUT}" --preserve-status -s ${signal} 2 "${SERVER}"
      INPUT_FILE /dev/null OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE code)
    expect("${code}" "${output}" "It has saved")
    string(REGEX MATCH "Speed: ([0-9]+)" speed "${output}")
    if(CMAKE_MATCH_1 LESS 50 OR CMAKE_MATCH_1 GREATER 63)
      message(SEND_ERROR "${CMAKE_MATCH_1} steps in a second")
    endif()
  endforeach()
endif()

# A server in a cloud has none of these libraries.
find_program(READELF readelf)
if(READELF AND UNIX)
  execute_process(COMMAND "${READELF}" -d "${SERVER}" OUTPUT_VARIABLE output COMMAND_ERROR_IS_FATAL ANY)
  if(output MATCHES "vulkan|SDL|asound|pulse|X11|wayland")
    message(SEND_ERROR "It needs more than a server has:\n${output}")
  endif()
endif()
