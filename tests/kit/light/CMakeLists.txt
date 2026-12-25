# Scenes with a known answer, exact light and error numbers for every test of the lighting. Needs no graphics card.
file(GLOB sources CONFIGURE_DEPENDS "*.cpp" "*.h")

add_library(MLELightKit STATIC ${sources})
mle_compile_options(MLELightKit)
target_include_directories(MLELightKit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../..")
target_link_libraries(MLELightKit PUBLIC MLECore)
# It casts millions of rays, so a debug build optimises it too. Asserts stay on.
target_compile_options(MLELightKit PRIVATE $<$<CONFIG:Debug>:-O2>)
