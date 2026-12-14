#include "engine/hillside/model/dit.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string_view>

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

namespace {
using namespace omg::dit;
using Floats = std::vector<float>;
using View = std::span<const float>;
using Bytes = std::vector<std::byte>;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using Index = std::size_t;

void check(bool ok, const char *why) {
    if (!ok)
        throw std::runtime_error(why);
}
Bytes read(const char *path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    check(bool(f), "could not open test input");
    const auto n = static_cast<std::streamoff>(f.tellg());
    check(n >= 0 && n <= 8 * 1024 * 1024, "test input size");
    Bytes b(static_cast<Index>(n));
    f.seekg(0);
    check(bool(f.read(reinterpret_cast<char *>(b.data()), n)), "test input truncated");
    return b;
}
U32 u32(const Bytes &b, Index p) {
    U32 x = 0;
    for (Index i = 0; i < 4; ++i)
        x |= std::to_integer<U32>(b.at(p + i)) << (8 * i);
    return x;
}
struct Golden {
    U64 seed;
    Floats cond;
    float t;
    Floats input, trace, velocity, states;
    Golden(const char *path, const Model &model) {
        const auto data = read(path);
        const Index n = model.elements(), layers = (1 + L) * model.slots() * D;
        check(data.size() == 28 + 4 * model.conditions() + 4 * (layers + (steps + 3) * n),
              "invalid golden length");
        const bool legacy = model.conditions() == 14;
        check(std::memcmp(data.data(), legacy ? "OMGGLD01" : "OMGGLD02", 8) == 0 &&
                  u32(data, 8) == (legacy ? 1u : 2u) && u32(data, 12) == model.categories(),
              "invalid golden schema");
        seed = u32(data, 16) | (U64(u32(data, 20)) << 32);
        Index cursor = 24;
        auto value = [&] {
            float v = std::bit_cast<float>(u32(data, cursor));
            cursor += 4;
            check(std::isfinite(v), "invalid golden value");
            return v;
        };
        auto section = [&](Index count) {
            Floats a(count);
            for (auto &x : a)
                x = value();
            return a;
        };
        cond = section(model.conditions());
        t = value();
        input = section(n);
        trace = section(layers);
        velocity = section(n);
        states = section((steps + 1) * n);
        check(cursor == data.size(), "unconsumed golden bytes");
    }
};
bool same(View a, View b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size_bytes()) == 0;
}
float diff(View a, View b) {
    check(a.size() == b.size(), "comparison shape");
    float worst = 0;
    for (Index i = 0; i < a.size(); ++i) {
        check(std::isfinite(a[i]) && std::isfinite(b[i]), "nonfinite comparison");
        worst = std::max(worst, std::abs(a[i] - b[i]));
    }
    return worst;
}
void verify(const char *what, Index i, View a, View b) {
    const float worst = diff(a, b);
    std::cout << what << "[" << i << "] max_abs=" << worst << '\n';
    check(worst < 1e-5f, "golden max_abs >= 1e-5");
}
U64 fnv(View a) {
    U64 h = 14695981039346656037ULL;
    for (float v : a) {
        const U32 bits = std::bit_cast<U32>(v);
        for (unsigned i = 0; i < 32; i += 8)
            h = (h ^ ((bits >> i) & 255u)) * 1099511628211ULL;
    }
    return h;
}
template <class Action> void reject(Action action) {
    try {
        action();
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error("malformed input accepted");
}
void corruptions(const char *path) {
    auto b = read(path);
    Index count = 0;
    auto bad = [&](Index p, U32 x) {
        std::byte saved[4];
        std::copy_n(b.data() + p, 4, saved);
        for (Index i = 0; i < 4; ++i)
            b[p + i] = static_cast<std::byte>((x >> (8 * i)) & 255u);
        reject([&] { (void)Model::from_bytes(b); });
        std::copy_n(saved, 4, b.data() + p);
        ++count;
    };
    bad(0, 0);
    bad(8, 99);
    bad(12, 0);
    bad(16, 23);
    bad(20, 129);
    bad(24, 3);
    bad(28, 0);
    bad(16, u32(b, 16) == 8 ? 24 : 8);
    bad(32, u32(b, 32) == 8 ? 5 : 8);
    bad(32, 0);
    bad(32, 257);
    bad(36, 55);
    bad(40, 0);
    bad(44, 1);
    bad(48, 56);
    bad(48, 1);
    bad(52, 9);
    bad(56, 0xffffffffu);
    bad(60, 1);
    bad(64, 47);
    bad(68, 0xffffffffu);
    bad(64, static_cast<U32>(b.size() - 1));
    bad(64, u32(b, 88)); // perfectly overlapping second tensor
    bad(u32(b, 64), u32(b, 52) == 1 ? 0x7fc00000u : 0x7e00u);
    reject([&] { (void)Model::from_bytes(std::span(b).first(48)); });
    reject([&] { (void)Model::from_bytes(std::span(b).first(b.size() - 1)); });
    std::cout << "rejected malformed weights=" << count + 2 << "\n";
}
// A positive control outside the sampler prevents a disconnected hook from
// silently turning every allocation test into a pass. Volatile calls prevent
// compilers from eliding a matching allocate/free pair.
void verify_hooks() {
    auto *volatile alloc = static_cast<void *(*)(std::size_t)>(&::operator new);
    auto *volatile release = static_cast<void (*)(void *) noexcept>(&::operator delete);
    {
        probe::Window scope;
        release(alloc(11));
    }
    check(probe::cpp_calls == 1, "C++ allocation probe is disconnected");
#ifdef OMG_WRAP_MALLOC
    auto *volatile m = &std::malloc;
    auto *volatile c = &std::calloc;
    auto *volatile r = &std::realloc;
    {
        probe::Window scope;
        void *a = m(13);
        void *b = c(1, 14);
        void *v = r(a, 31);
        std::free(v ? v : a);
        std::free(b);
    }
    check(probe::c_calls == 3, "C allocation probe is disconnected");
    std::cout << "probe control PASS (new, malloc, calloc, realloc)\n";
#else
    std::cout << "probe control PASS (new)\n";
#endif
}
void no_heap(const char *label) {
    std::cout << label << " new_calls=" << probe::cpp_calls;
#ifdef OMG_WRAP_MALLOC
    std::cout << " malloc_calloc_realloc_calls=" << probe::c_calls;
#else
    std::cout << " C_heap_probe=not_linked";
#endif
    std::cout << "\n";
    check(probe::cpp_calls == 0 && probe::c_calls == 0, "heap allocation in sampler");
}
Floats run(const char *path, const char *oracle, const Golden *ref = nullptr) {
    const auto m = Model::load(path);
    Arena a(m);
    const auto n = m.elements();
    const Index hidden = m.slots() * D, layers = (1 + L) * hidden;
    std::cout << "parameters=" << m.parameter_count() << " categories=" << m.categories()
              << " slots=" << m.slots() << " conditions=" << m.conditions() << "\n";
    corruptions(path);
    if (!oracle) {
        check(ref && ref->input.size() == n, "incompatible FP16 test");
        Floats x(n);
        m.sample(a, ref->cond, ref->seed, x);
        return x;
    }
    const Golden gold(oracle, m);
    check(gold.cond.size() == m.conditions(), "invalid condition field count");
    Floats x(n), y(n), trace(layers), trajectory((steps + 1) * n), repeat(trajectory.size());
    reject([&] { m.forward(a, gold.cond, -1, x, y); });
    reject([&] { m.integrate(a, gold.cond, std::span(x).first(n - 1)); });
    reject([&] { m.integrate(a, gold.cond, x, std::span(trajectory).first(n)); });
    reject([&] { m.forward(a, View(gold.cond).first(6), 0, x, y); });
    reject([&] { m.forward(a, gold.cond, 0, x, y, std::span(trace).first(hidden)); });
    auto invalid = gold.cond;
    invalid[0] = std::numeric_limits<float>::infinity();
    reject([&] { m.forward(a, invalid, 0, x, y); });
    m.forward(a, gold.cond, gold.t, gold.input, y, trace);
    for (Index i = 0; i <= L; ++i)
        verify(i ? "residual_block" : "embedding", i, View(trace).subspan(i * hidden, hidden),
               View(gold.trace).subspan(i * hidden, hidden));
    verify("velocity", 0, y, gold.velocity);
    m.noise(gold.seed, x);
    const View initial = View(gold.states).first(n);
    verify("PCG32+BoxMuller", 0, x, initial);
    check(same(x, initial), "Box-Muller source no longer matches the Python sample");
    std::cout << "noise_vs_python_bitwise=" << same(x, initial) << " fnv1a64_le=0x" << std::hex << fnv(x)
              << std::dec << "\n";
    m.noise(gold.seed ^ 0x8000000000000000ULL, y);
    check(!same(x, y), "high seed bit ignored");
    std::copy_n(initial.data(), n, x.data());
    {
        probe::Window scope;
        m.integrate(a, gold.cond, x, trajectory);
    }
    no_heap("explicit x0 + 12 Euler");
    for (Index i = 1; i <= steps; ++i)
        verify("Euler", i, View(trajectory).subspan(i * n, n), View(gold.states).subspan(i * n, n));
    {
        probe::Window scope;
        m.sample(a, gold.cond, gold.seed, x, trajectory);
        m.sample(a, gold.cond, gold.seed, y, repeat);
    }
    no_heap("2 x (noise + 12 Euler)");
    check(same(x, y) && same(trajectory, repeat), "seed replay diverged");
    check(same(View(trajectory).first(n), initial), "sample seeded with something other than x0");
    check(a.bytes() == a.peak_bytes(), "scratch trace does not cover the allocated arena");
    if (m.categories() == 9 && m.conditions() == 16) {
        std::array<float, 14> core{
            3, 0, 0, 0, 0, 0, 0, 0, 0, gold.cond[8], gold.cond[9], gold.cond[10], gold.cond[11], 1.0f};
        check(!same(View(trajectory).first(14), core), "t=0 not Gaussian");
        for (Index i = 1; i <= steps; ++i)
            check(same(View(trajectory).subspan(i * n, 14), core) == (gold.cond[7] == 1),
                  "core locking error");
        std::cout << "stepwise_stair_checks=12/12 lock=" << int(gold.cond[7]) << " max_drift=0 (if locked)\n";
        auto bad = gold.cond;
        bad[7] = 1;
        bad[10] = 0;
        reject([&] { m.integrate(a, bad, x); });
        bad[7] = -1;
        reject([&] { m.integrate(a, bad, x); });
    }
    verify("sample_from_seed", steps, x, View(gold.states).last(n));
    std::cout << "bitwise_replay=PASS all_13_states fnv1a64_le=0x" << std::hex << fnv(trajectory)
              << " final=0x" << fnv(x) << std::dec << " arena_peak=" << a.peak_bytes() << "/" << a.bytes()
              << " bytes\n";
    return x;
}
} // namespace
int main(int argc, char **argv) {
    try {
        check(argc >= 3 && argc <= 5, "usage: test_dit model.bin golden.bin [half.bin [half_golden.bin]]");
        std::cout << std::scientific << std::setprecision(9) << "--- primary fixture ---\n";
        verify_hooks();
        const auto fp = run(argv[1], argv[2]);
        if (argc >= 4) {
            std::cout << "--- quantized fixture ---\n";
            const Golden ref(argv[2], Model::load(argv[1]));
            const auto q = run(argv[3], argc == 5 ? argv[4] : nullptr, &ref);
            std::cout << "FP16 vs FP32 final quantization drift (diagnostic only)=" << diff(fp, q) << "\n";
        }
        std::cout << "DiT tests PASS\n";
    } catch (const std::exception &e) {
        std::cerr << "DiT tests FAIL: " << e.what() << "\n";
        return 1;
    }
}
