#pragma once
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif

// These replacements belong only to this executable. Count ordinary and over-aligned
// C++ allocations, including any outside the world's instrumented PMR resource.
namespace {
constinit std::atomic<std::size_t> newCalls{};
}

void *operator new(std::size_t n) {
    newCalls.fetch_add(1, std::memory_order_relaxed);
    if (auto p = std::malloc(std::max(n, std::size_t{1})))
        return p;
    throw std::bad_alloc();
}
void *operator new(std::size_t n, std::align_val_t alignment) {
    newCalls.fetch_add(1, std::memory_order_relaxed);
    auto a = static_cast<std::size_t>(alignment);
    n = std::max(n, std::size_t{1});
#ifdef _WIN32
    if (auto p = _aligned_malloc(n, a))
        return p;
#else
    void *p;
    if (posix_memalign(&p, a, n) == 0)
        return p;
#endif
    throw std::bad_alloc();
}
void *operator new[](std::size_t n) { return ::operator new(n); }
void *operator new[](std::size_t n, std::align_val_t alignment) { return ::operator new(n, alignment); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::align_val_t) noexcept {
#ifdef _WIN32
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete[](void *p) noexcept { ::operator delete(p); }
void operator delete(void *p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete(void *p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete[](void *p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
