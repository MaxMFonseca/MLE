#include <memory>

#include "Arena.h"
#include "mle/Engine.h"

int main(int argc, char** argv) {
    return mle::run({.argc = argc, .argv = argv, .org = "MLE", .name = "Arena"}, [] { return std::make_unique<arena::Arena>(); });
}
