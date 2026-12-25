#include <charconv>
#include <cstring>

#include "Math.h"

namespace {
/// atof() reads "0.5" as 0 in some languages.
float toNumber(const char* text) {
    float ret = 0.0F;
    std::from_chars(text, text + std::strlen(text), ret);
    return mle::cook::sane(ret);
}
}  // namespace

#define CGLTF_ATOF(text) toNumber(text)
#define CGLTF_IMPLEMENTATION
#include <cgltf.h>
