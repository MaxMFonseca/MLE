#include "Params.h"

#include <utility>

#include "mle/ui/UI.h"

namespace showcase {
ColorVar::ColorVar(const std::string& name, std::string first, std::string description) :
    name_(name, std::move(first), std::move(description),
          {.choices = {"white", "slate200", "slate500", "red500", "orange400", "amber300", "green500", "cyan400", "blue500", "violet500", "pink400"}}) {
}

Color ColorVar::get() const {
    return UI::i().color(name_.get());
}
}  // namespace showcase
