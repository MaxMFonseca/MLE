# Starts the server of the sample without a screen, records a session and plays it again.
cmake_minimum_required(VERSION 3.25)

file(REMOVE_RECURSE "${TEMP}")
file(MAKE_DIRECTORY "${TEMP}")
set(start "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY VK_DRIVER_FILES=/nothing "MLE_USER_DIR=${TEMP}/user" "${SERVER}")
file(WRITE "${TEMP}/commands.txt" "stop\n")

function(run text)
  execute_process(COMMAND ${start} ${ARGN} INPUT_FILE "${TEMP}/commands.txt" OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE code TIMEOUT 60)
  if(NOT code EQUAL 0 OR NOT output MATCHES "${text}")
    message(SEND_ERROR "It has ended with ${code} and not said \"${text}\":\n${output}")
  endif()
endfunction()

run("" --port 0 --record "${TEMP}/fight.session")
run("After [0-9]+ steps there are 0 players" --replay "${TEMP}/fight.session")
