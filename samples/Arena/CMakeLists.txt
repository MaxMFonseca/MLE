# A small game: one room, some enemies. It is made the way every other game is.
file(GLOB sources CONFIGURE_DEPENDS "src/*.cpp")
mle_add_game(Arena SOURCES ${sources} RES res)
