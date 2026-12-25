#include "WindowTest.h"

// Graphics drivers and the libraries of the desktop never free all of their memory, and a report about them helps nobody.
extern "C" const char* __asan_default_options() {  // NOLINT(bugprone-reserved-identifier, readability-identifier-naming)
    return "detect_leaks=0";
}
// lavapipe destroys a fence while another one of its threads still signals it.
extern "C" const char* __tsan_default_suppressions() {  // NOLINT(bugprone-reserved-identifier, readability-identifier-naming)
    return "race:pthread_mutex_destroy\nrace:pthread_cond_destroy\n";
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    argc_ = argc;
    argv_ = argv;
    return RUN_ALL_TESTS();
}
