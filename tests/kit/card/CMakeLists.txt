# The scenes of kit/light in memory of the graphics card, for tests and for the program that measures times.
file(GLOB sources CONFIGURE_DEPENDS "*.cpp" "*.h")

add_library(MLECardKit STATIC ${sources})
mle_compile_options(MLECardKit)
target_link_libraries(MLECardKit PUBLIC MLE MLELightKit)
