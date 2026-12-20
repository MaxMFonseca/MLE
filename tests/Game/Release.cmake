# Makes the folder that players get, looks at what is in there, and starts the game in it.
cmake_minimum_required(VERSION 3.25)

# Below a hidden folder, and with a name that nobody has tried.
set(release "${TEMP}/.hidden/Größeres Spiel")
set(user "${TEMP}/user")
file(REMOVE_RECURSE "${TEMP}")
# From a picture that was deleted after the last build
file(WRITE "${COOKED}/Game/game/gone.png.cooked" "")
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD}" --prefix "${release}" --component Game OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)

file(GLOB_RECURSE files RELATIVE "${release}" "${release}/*")
list(FILTER files EXCLUDE REGEX "^[^/]+\\.dll$")
set(engine_files ${files})
list(FILTER engine_files INCLUDE REGEX "^engine/")
list(REMOVE_ITEM files ${engine_files})
set(expected
  "${PROGRAM}" "${SERVER}" dlc/ice/shaders/frost.frag.spv dlc/ice/weapons/ice_bow.lua game/data.lua game/shaders/flash.frag.spv
  game/shaders/noise.glsl game/weapons/arrow.PNG.cooked game/weapons/bow.gltf.cooked game/weapons/bow.lua game/weapons/bow.png.cooked layers.txt)
if(NOT files STREQUAL expected)
  message(SEND_ERROR "Expected these files:\n${expected}\nbut got:\n${files}")
endif()
if(NOT "engine/mle/colors.lua" IN_LIST engine_files)
  message(SEND_ERROR "The Lua files of the engine are missing")
endif()
if(NOT "engine/mle/shaders/heap.glsl" IN_LIST engine_files OR NOT "engine/mle/shaders/shared.h" IN_LIST engine_files)
  message(SEND_ERROR "What the shaders of a mod include is missing")
endif()
foreach(file IN LISTS engine_files)
  if(file MATCHES "/\\." OR file MATCHES "\\.(vert|frag|comp|geom|tesc|tese|d|png)$")
    message(SEND_ERROR "No player needs ${file}")
  endif()
endforeach()

# Without --component, everything gets installed. The libraries must have nothing to say then.
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD}" --prefix "${TEMP}/libraries" --component Unspecified OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
file(GLOB_RECURSE files "${TEMP}/libraries/*")
if(files)
  message(SEND_ERROR "These files of libraries would be in a release: ${files}")
endif()

function(start_game weapons)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "MLE_USER_DIR=${user}" "${release}/${PROGRAM}" "${weapons}" --gtest_filter=Game.HasAllOfItsFiles
    WORKING_DIRECTORY "${TEMP}" OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE code)
  if(NOT code EQUAL 0 OR output MATCHES "\\[[WE]\\]")
    message(SEND_ERROR "The game has ended with ${code}:\n${output}")
  endif()
endfunction()

start_game("bow 10, ice_bow 7")
file(WRITE "${TEMP}/stop.txt" "stop\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "MLE_USER_DIR=${TEMP}/server" "${release}/${SERVER}" WORKING_DIRECTORY "${TEMP}"
  INPUT_FILE "${TEMP}/stop.txt" OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE code)
if(NOT code EQUAL 0 OR NOT output MATCHES "bow 10")
  message(SEND_ERROR "The server has ended with ${code}:\n${output}")
endif()
file(WRITE "${user}/mods/bob/mod.txt" "id = bob\n")
file(WRITE "${user}/mods/bob/weapons/bow.patch.lua" "Data.weapon.bow.damage = Data.weapon.bow.damage + 1\n")
start_game("bow 11, ice_bow 7")
file(REMOVE_RECURSE "${release}/dlc")  # The player has not bought it.
start_game("bow 11")
