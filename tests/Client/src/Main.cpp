#include <memory>

#include "layers/Init.h"
#include "layers/ModelTest.h"
#include "mle/Engine.h"

// Graphics drivers and the libraries of the desktop never free all of their memory, and a report about them helps nobody.
extern "C" const char* __asan_default_options() {  // NOLINT(bugprone-reserved-identifier)
    return "detect_leaks=0";
}

int main(int argc, char** argv) {
    return mle::run({.argc = argc, .argv = argv, .name = "TestClient"}, [] { return std::make_unique<mle::user::InitLayer>(); });
}
