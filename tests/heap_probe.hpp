#pragma once

#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>

// No allocation, logging, manifest parsing or pass/fail evaluation inside probe windows.
// Link with -DOMG_WRAP_MALLOC -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc on GNU ld
// to include direct C heap calls in linked objects, in addition to the C++ new hooks.
namespace probe {
bool active = false;
std::size_t cpp_calls = 0, c_calls = 0;
struct Window {
    Window() {
        cpp_calls = c_calls = 0;
        active = true;
    }
    ~Window() { active = false; }
};
void *raw(std::size_t n) {
    if (active)
        ++cpp_calls;
    if (auto *p = std::malloc(n ? n : 1))
        return p;
    throw std::bad_alloc{};
}
void *aligned(std::size_t n, std::align_val_t al) {
    const auto a = static_cast<std::size_t>(al);
    if (!n)
        n = 1;
    if (n > std::numeric_limits<std::size_t>::max() - sizeof(void *) - a)
        throw std::bad_alloc{};
    auto space = n + a;
    void *base = raw(space + sizeof(void *));
    void *p = static_cast<char *>(base) + sizeof(void *);
    void *result = std::align(a, n, p, space);
    std::memcpy(static_cast<char *>(result) - sizeof(void *), &base, sizeof(void *));
    return result;
}
void unalign(void *p) noexcept {
    if (!p)
        return;
    void *base;
    std::memcpy(&base, static_cast<char *>(p) - sizeof(void *), sizeof(void *));
    std::free(base);
}
} // namespace probe
void *operator new(std::size_t n) {
    return probe::raw(n);
}
void *operator new[](std::size_t n) {
    return probe::raw(n);
}
void *operator new(std::size_t n, std::align_val_t a) {
    return probe::aligned(n, a);
}
void *operator new[](std::size_t n, std::align_val_t a) {
    return probe::aligned(n, a);
}
void operator delete(void *p) noexcept {
    std::free(p);
}
void operator delete[](void *p) noexcept {
    std::free(p);
}
void operator delete(void *p, std::size_t) noexcept {
    std::free(p);
}
void operator delete[](void *p, std::size_t) noexcept {
    std::free(p);
}
void operator delete(void *p, std::align_val_t) noexcept {
    probe::unalign(p);
}
void operator delete[](void *p, std::align_val_t) noexcept {
    probe::unalign(p);
}
void operator delete(void *p, std::size_t, std::align_val_t) noexcept {
    probe::unalign(p);
}
void operator delete[](void *p, std::size_t, std::align_val_t) noexcept {
    probe::unalign(p);
}
#ifdef OMG_WRAP_MALLOC
extern "C" {
void *__real_malloc(std::size_t);
void *__real_calloc(std::size_t, std::size_t);
void *__real_realloc(void *, std::size_t);
void *__wrap_malloc(std::size_t size) {
    if (probe::active)
        ++probe::c_calls;
    return __real_malloc(size);
}
void *__wrap_calloc(std::size_t n, std::size_t size) {
    if (probe::active)
        ++probe::c_calls;
    return __real_calloc(n, size);
}
void *__wrap_realloc(void *p, std::size_t size) {
    if (probe::active)
        ++probe::c_calls;
    return __real_realloc(p, size);
}
}
#endif
