# A small game: one room, some enemies. It is made the way every other game is.
file(GLOB sources CONFIGURE_DEPENDS "src/*.cpp")
mle_add_game(Arena SOURCES ${sources} RES res)

# And its server, for those who want to play together without one of them being the host.
mle_add_server(ArenaServer GAME Arena SOURCES server/Main.cpp src/Fight.cpp src/Host.cpp src/Room.cpp src/Session.cpp)
target_include_directories(ArenaServer PRIVATE src)
