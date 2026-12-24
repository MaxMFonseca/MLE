file(GLOB_RECURSE sources CONFIGURE_DEPENDS "src/*.cpp" "src/*.h")

mle_add_game(Client SOURCES ${sources} RES res)
target_include_directories(Client PRIVATE src)
mle_compile_options(Client)
mle_precompile(Client Pch.h)
