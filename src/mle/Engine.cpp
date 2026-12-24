#include "Engine.h"

#include <cstdlib>

namespace mle {
int run(const Core::CI& ci, const std::function<std::unique_ptr<client::Layer>()>& first_layer) {
    const Engine engine{ci};
    Client::i().pushGameLayer(first_layer());
    Client::i().run();
    return EXIT_SUCCESS;
}
}  // namespace mle
