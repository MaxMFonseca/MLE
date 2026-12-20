# A small game, made the way every other one is: with mle_add_game() and nothing else. So this shows that it does all that a game needs.
mle_add_game(Game SOURCES src/Main.cpp RES res DLC dlc/ice/)
target_link_libraries(Game PRIVATE GTest::gtest)
mle_add_server(GameServer GAME Game SOURCES src/Server.cpp)

# It gets the weapons that it has to find.
set(weapons "bow 10, ice_bow 7")
add_test(NAME Game COMMAND Game "${weapons}")
add_test(NAME Game.Elsewhere COMMAND Game "${weapons}" WORKING_DIRECTORY /)
add_test(NAME Game.Release COMMAND "${CMAKE_COMMAND}"
  -D "BUILD=${CMAKE_BINARY_DIR}" -D "PROGRAM=$<TARGET_FILE_NAME:Game>" -D "SERVER=$<TARGET_FILE_NAME:GameServer>" -D "TEMP=${CMAKE_CURRENT_BINARY_DIR}/release"
  -D "COOKED=${MLE_COOKED_DIR}"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/Release.cmake")
add_test(NAME Game.Shaders COMMAND "${CMAKE_COMMAND}"
  -D "MLE_ROOT=${MLE_ROOT}" -D "GENERATOR=${CMAKE_GENERATOR}" -D "MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}" -D "TEMP=${CMAKE_CURRENT_BINARY_DIR}/shaders"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/Shaders.cmake")
add_test(NAME Game.Server COMMAND "${CMAKE_COMMAND}" -D "SERVER=$<TARGET_FILE:GameServer>" -D "TEMP=${CMAKE_CURRENT_BINARY_DIR}/server"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/Server.cmake")
mle_test_properties(Game.Server Game Game.Elsewhere Game.Release Game.Shaders LABELS game TIMEOUT 120)
