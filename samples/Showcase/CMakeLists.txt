# Scenes to walk through, and a panel with the numbers of each scene.
file(GLOB sources CONFIGURE_DEPENDS "src/*.cpp")
mle_add_game(Showcase SOURCES ${sources} RES res)
target_include_directories(Showcase PRIVATE res)  # In res/shaders is a header that shaders include too.
