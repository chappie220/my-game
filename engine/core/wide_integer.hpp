#pragma once

// Keep exact intermediate arithmetic for ledger and conservation checks.
// MSVC exposes these types through its STL, not the compiler.
#if defined(__SIZEOF_INT128__)
namespace omg {
using Int128 = __int128_t;
using UInt128 = __uint128_t;
}
#elif defined(_MSC_VER) && __has_include(<__msvc_int128.hpp>)
#include <__msvc_int128.hpp>
namespace omg {
using Int128 = std::_Signed128;
using UInt128 = std::_Unsigned128;
}
#else
#error "OMG requires 128-bit integers (Clang/GCC or recent MSVC STL)"
#endif
