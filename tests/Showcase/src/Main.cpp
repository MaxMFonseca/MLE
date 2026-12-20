#include "EngineTest.h"

// Graphics drivers never free all of their memory, and a report about them helps nobody.
extern "C" const char* __asan_default_options() {  // NOLINT(bugprone-reserved-identifier, readability-identifier-naming)
    return "detect_leaks=0";
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    argc_ = argc;
    argv_ = argv;
    return RUN_ALL_TESTS();
}
