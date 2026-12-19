#pragma once

#if !defined(_M_ARM64EC) &&                                                                                \
    (defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2))
#define OMG_PHYSICS_SSE2
#include <immintrin.h>
#if defined(_MSC_VER)
#include <intrin.h>
#endif
#if defined(__clang__) || defined(__GNUC__)
#define OMG_AVX2_FUNCTION __attribute__((target("avx2"), noinline))
#else
#define OMG_AVX2_FUNCTION __declspec(noinline)
#endif
#endif

namespace omg::physics::rigid::wide {
enum class Isa { scalar, sse2, avx2 };

// Never let an AVX instruction escape the dispatched functions. In particular
// Windows requires both OS state management and the processor's feature bit.
inline Isa detect() {
#if defined(OMG_PHYSICS_SSE2) && defined(_MSC_VER)
    int features[4];
    __cpuid(features, 0);
    const int maxLeaf = features[0];
    __cpuid(features, 1);
    if (!(features[3] & (1 << 26)))
        return Isa::scalar;
    constexpr int avxAndOsxsave = (1 << 28) | (1 << 27);
    if (maxLeaf >= 7 && (features[2] & avxAndOsxsave) == avxAndOsxsave && (_xgetbv(0) & 6) == 6) {
        __cpuidex(features, 7, 0);
        if (features[1] & (1 << 5))
            return Isa::avx2;
    }
    return Isa::sse2;
#elif defined(OMG_PHYSICS_SSE2)
    if (__builtin_cpu_supports("avx2"))
        return Isa::avx2;
    return __builtin_cpu_supports("sse2") ? Isa::sse2 : Isa::scalar;
#else
    return Isa::scalar;
#endif
}

inline Isa available() {
    static const Isa isa = detect();
    return isa;
}
} // namespace omg::physics::rigid::wide
