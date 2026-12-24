#include "Allocations.h"

#include <cstdlib>
#include <new>

#include "mle/utils/Utils.h"

namespace {
constinit thread_local mle::u32 allocations_ = 0;
}  // namespace

namespace mle {
u32 threadAllocations() {
    return allocations_;
}
}  // namespace mle

#ifdef MLE_COUNTS_ALLOCATIONS
// The other forms of new and delete call these.
void* operator new(std::size_t size) {
    ++allocations_;
    if (void* p = std::malloc(size > 0 ? size : 1)) {
        return p;
    }
    std::abort();
}

void* operator new(std::size_t size, std::align_val_t align) {
    ++allocations_;
    const auto a = static_cast<std::size_t>(align);
#ifdef _WIN32
    void* p = _aligned_malloc(size, a);
#else
    void* p = std::aligned_alloc(a, (size + a - 1) / a * a);
#endif
    if (p != nullptr) {
        return p;
    }
    std::abort();
}

void operator delete(void* p) noexcept {
    std::free(p);
}

void operator delete(void* p, std::size_t /*size*/) noexcept {
    std::free(p);
}

void operator delete(void* p, std::align_val_t /*align*/) noexcept {
#ifdef _WIN32
    _aligned_free(p);
#else
    std::free(p);
#endif
}

void operator delete(void* p, std::size_t /*size*/, std::align_val_t align) noexcept {
    operator delete(p, align);
}
#endif
