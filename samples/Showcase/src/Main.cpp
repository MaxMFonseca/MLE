#include <memory>

#include "Showcase.h"
#include "mle/Engine.h"

int main(int argc, char** argv) {
    return mle::run({.argc = argc, .argv = argv, .org = "MLE", .name = "Showcase"}, [] {
        auto journey = std::make_shared<showcase::Journey>();
        const auto first = journey->first_scene.get();
        return std::make_unique<showcase::Showcase>(std::move(journey), first);
    });
}
