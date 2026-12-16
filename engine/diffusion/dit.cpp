#include "dit.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>

#ifdef __FAST_MATH__
#error "DiT needs strict floating point: disable fast math and FP contraction."
#endif
namespace omg::dit {
namespace {
using Index = std::size_t;
using Bytes = std::span<const std::byte>;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
static_assert(sizeof(float) == 4 && sizeof(double) == 8 && std::numeric_limits<float>::is_iec559 &&
              std::numeric_limits<double>::is_iec559 && FLT_EVAL_METHOD == 0);
constexpr Index base_header = 48, entry = 24;
constexpr Index max_file = 8 * 1024 * 1024;
static_assert(D / H == 32 && tensors == 8 + 12 * L);

void require(bool ok, const char *msg) {
    if (!ok)
        throw std::invalid_argument(msg);
}
void check_fp() {
    require(std::fegetround() == FE_TONEAREST, "DiT requires round-to-nearest");
    // Detect FTZ / DAZ without nonstandard access to platform-specific FP registers.
    volatile float tiny = std::numeric_limits<float>::min();
    volatile float half = tiny * 0.5f;
    require(half * 2.0f == tiny, "DiT requires gradual underflow");
}
void finite(std::span<const float> values) {
    for (float v : values)
        require(std::isfinite(v), "nonfinite DiT input or result");
}

// Portable LE decoding. Every read is bounded by the header, table or a validated extent.
U32 u32(Bytes b, Index i) {
    U32 n = 0;
    for (Index k = 0; k < 4; ++k)
        n |= std::to_integer<U32>(b[i + k]) << (8 * k);
    return n;
}
U64 u64(Bytes b, Index i) {
    return u32(b, i) | (U64(u32(b, i + 4)) << 32);
}
float half_to_float(U32 h) {
    const U32 sign = (h & 0x8000u) << 16;
    const U32 e = (h >> 10) & 31u;
    const U32 m = h & 1023u;
    require(e != 31, "nonfinite binary16 weight");
    if (e == 0) {
        const float f = static_cast<float>(m) * 0x1p-24f;
        return sign ? -f : f; // includes signed zero and all subnormals
    }
    return std::bit_cast<float>(sign | ((e + 112u) << 23) | (m << 13));
}
struct Shape {
    Index rows, cols;
}; // matrices [out,in] on disk; vectors [1,length]
Shape shape(Index id, const Model &m) {
    const Index f = m.features(), d = m.width(), last_id = 5 + 12 * m.layers();
    const Shape first[] = {{d, f}, {1, d}, {m.slots(), d}, {d, m.conditions() + 16}, {1, d}};
    const Shape block[] = {{1, d}, {4 * d, d}, {1, 4 * d}, {3 * d, d}, {1, 3 * d}, {d, d},
                           {1, d}, {1, d},     {2 * d, d}, {1, 2 * d}, {d, 2 * d}, {1, d}};
    const Shape last[] = {{1, d}, {f, d}, {1, f}};
    if (id < 5)
        return first[id];
    if (id < last_id)
        return block[(id - 5) % 12];
    return last[id - last_id];
}

// All nonalgebraic functions except IEEE sqrt have explicit fixed operation order.
// Require IEEE nearest/even, gradual underflow, no reassociation and no FMA contraction.
// Turns (not radians) keep quadrant reduction exact for noise and time inputs here.
struct SinCos {
    double s, c;
};
SinCos turns(double x) {
    const int q = static_cast<int>(4 * x + 0.5); // x in [0,128]
    const double r = (x - q * 0.25) * (2 * std::numbers::pi), r2 = -r * r;
    double s = r, c = 1, st = r, ct = 1;
    for (int k = 2; k <= 18; k += 2) {
        st *= r2 / (k * (k + 1));
        ct *= r2 / (k * (k - 1));
        s += st;
        c += ct;
    }
    switch (q & 3) {
    case 0:
        return {s, c};
    case 1:
        return {c, -s};
    case 2:
        return {-s, -c};
    default:
        return {-c, s};
    }
}
// u=(random32+0.5)/2^32 is strictly positive and normal. log(m)=2 atanh((m-1)/(m+1)).
double log_unit(double u) {
    const U64 b = std::bit_cast<U64>(u);
    int e = static_cast<int>(b >> 52) - 1023;
    double m = std::bit_cast<double>((b & ((U64{1} << 52) - 1)) | (U64{1023} << 52));
    if (m > std::numbers::sqrt2) {
        m *= 0.5;
        ++e;
    }
    const double y = (m - 1) / (m + 1);
    double term = y, sum = y;
    for (int j = 3; j <= 25; j += 2) {
        term *= y * y;
        sum += term / j;
    }
    return e * std::numbers::ln2 + 2 * sum;
}
// Only used with nonpositive arguments. Below -105, exp rounds to 0 in binary32.
double exp_neg(double x) {
    if (x <= -105)
        return 0;
    require(x <= 0, "invalid exponential argument");
    const int e = static_cast<int>(x / std::numbers::ln2 - 0.5);
    const double r = x - e * std::numbers::ln2;
    double p = 1;
    for (int j = 14; j > 0; --j)
        p = 1 + r * p / j;
    return p * std::bit_cast<double>(static_cast<U64>(e + 1023) << 52);
}
void gelu(float *p, Index count) {
    for (Index i = 0; i < count; ++i) {
        const double x = p[i], a = 0.79788456080286535588 * (x + 0.044715 * x * x * x);
        const double e = exp_neg(-2 * std::abs(a));
        const double t = (1 - e) / (1 + e);
        p[i] = static_cast<float>((0.5 * x) * (1 + (a < 0 ? -t : t)));
    }
}
class Pcg32 {
    U64 state_ = 0;
    U32 next() {
        const U64 old = state_;
        state_ = old * 6364136223846793005ULL + 109ULL; // stream 54
        return std::rotr(static_cast<U32>(((old >> 18) ^ old) >> 27), static_cast<int>(old >> 59));
    }

  public:
    explicit Pcg32(U64 seed) {
        next();
        state_ += seed;
        next();
    }
    double uniform() { return (static_cast<double>(next()) + 0.5) * 0x1p-32; }
};

// Row-major X[R,K] W[K,C] + bias[C]. W transposed once on load. Four rows
// share each weight tile; inner products stay in increasing k, even under SIMD.
void linear(const float *x, const float *w, const float *bias, float *out, Index rows, Index kdim,
            Index cols) {
    constexpr Index RB = 4, CB = 32;
    for (Index r = 0; r < rows; r += RB) {
        const Index nr = std::min(RB, rows - r);
        for (Index c = 0; c < cols; c += CB) {
            const Index nc = std::min(CB, cols - c);
            double acc[RB][CB];
            for (Index i = 0; i < nr; ++i)
                for (Index j = 0; j < nc; ++j)
                    acc[i][j] = bias[c + j];
            for (Index k = 0; k < kdim; ++k) {
                const float *wk = w + k * cols + c;
                for (Index i = 0; i < nr; ++i) {
                    const double a = x[(r + i) * kdim + k];
                    for (Index j = 0; j < nc; ++j)
                        acc[i][j] += a * wk[j];
                }
            }
            for (Index i = 0; i < nr; ++i)
                for (Index j = 0; j < nc; ++j)
                    out[(r + i) * cols + c + j] = static_cast<float>(acc[i][j]);
        }
    }
}
void rms(Index d, Index M, const float *x, const float *gamma, float *y, const float *mod = nullptr) {
    for (Index i = 0; i < M; i += d) {
        double squares = 0;
        for (Index j = 0; j < d; ++j)
            squares += double(x[i + j]) * x[i + j];
        const double inv = 1 / std::sqrt(squares / d + 1e-5);
        for (Index j = 0; j < d; ++j) {
            double v = x[i + j] * inv * gamma[j];
            if (mod)
                v = v * (1.0 + mod[d + j]) + mod[j];
            y[i + j] = static_cast<float>(v);
        }
    }
}
void attention(Index d, Index heads, Index N, const float *qkv, float *out) {
    const Index head = d / heads;
    // The legacy scale is rounded directly, not via the rounded square root.
    const double scale = head == 32 ? 0.1767766952966368811 : 1. / std::sqrt(double(head));
    for (Index h = 0; h < heads; ++h) {
        const Index off = h * head;
        for (Index i = 0; i < N; ++i) {
            const float *q = qkv + i * 3 * d + off;
            double score[max_slots], peak = -std::numeric_limits<double>::infinity();
            for (Index j = 0; j < N; ++j) {
                const float *key = qkv + j * 3 * d + d + off;
                double dot = 0;
                for (Index z = 0; z < head; ++z)
                    dot += double(q[z]) * key[z];
                score[j] = dot * scale;
                peak = std::max(peak, score[j]);
            }
            double sum = 0;
            for (double &s : std::span(score, N)) {
                s = exp_neg(s - peak);
                sum += s;
            }
            double value[dit::D];
            std::fill_n(value, head, 0.);
            for (Index j = 0; j < N; ++j) {
                const float *v = qkv + j * 3 * d + 2 * d + off;
                const double p = score[j] / sum;
                for (Index z = 0; z < head; ++z)
                    value[z] += v[z] * p;
            }
            for (Index z = 0; z < head; ++z)
                out[i * d + off + z] = static_cast<float>(value[z]);
        }
    }
}
} // namespace

Model Model::load(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
        throw std::runtime_error("could not open weights");
    const auto n = static_cast<std::streamoff>(in.tellg());
    require(n >= static_cast<std::streamoff>(base_header) && n <= static_cast<std::streamoff>(max_file),
            "weight file size out of range");
    std::vector<std::byte> b(static_cast<Index>(n));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char *>(b.data()), n))
        throw std::runtime_error("short weight read");
    return from_bytes(b);
}

Model Model::from_bytes(Bytes b) {
    require(b.size() >= base_header && b.size() <= max_file, "invalid file size");
    const bool legacy = std::memcmp(b.data(), "OMGMIC01", 8) == 0 && u32(b, 8) == 1;
    const bool house = std::memcmp(b.data(), "OMGMIC02", 8) == 0 && u32(b, 8) == 2;
    const bool general = std::memcmp(b.data(), "OMGMIC03", 8) == 0 && u32(b, 8) == 3;
    require((legacy || house || general) && u32(b, 12) == 0x01020304, "invalid magic/version/endian");
    const Index slots = u32(b, 16), categories = u32(b, 32);
    Model m;
    m.n_ = slots;
    m.c_ = categories;
    m.house_ = house;
    m.d_ = u32(b, 20);
    m.l_ = u32(b, 24);
    m.h_ = u32(b, 28);
    const Index header = general ? 56 : base_header;
    if (general) {
        require(b.size() >= header, "truncated model header");
        m.k_ = u32(b, 48);
        m.f_ = u32(b, 52);
        require(slots && slots <= max_slots && m.d_ && m.d_ <= D && m.l_ && m.l_ <= L &&
                    m.h_ && m.d_ % m.h_ == 0 && m.k_ && m.k_ <= 256 &&
                    m.f_ && m.f_ <= 512 && categories <= m.f_, "invalid patch architecture");
    } else {
        require(m.d_ == D && m.l_ == L && m.h_ == H, "invalid architecture");
    }
    const Index count_tensors = 8 + 12 * m.l_;
    const Index table_end = header + count_tensors * entry;
    require(u32(b, 36) == count_tensors && b.size() >= table_end, "invalid tensor table");
    if (house && slots == 8 && categories == 5) {
        m.f_ = 10;
        m.k_ = 7;
    } else if (house && slots == 24 && categories == 8) {
        m.f_ = 17;
        m.k_ = 28;
    } else if (house && slots == 8 && categories == 9) {
        m.f_ = 14;
        m.k_ = 16;
    } else if (house && slots == 24 && categories == 18) {
        m.f_ = 27;
        m.k_ = 35;
    } else if (legacy && slots == 24 && categories > 0 && categories <= 256) {
        m.f_ = categories + 9;
        m.k_ = 14;
    } else if (!general)
        throw std::invalid_argument("unsupported stage metadata");
    require(u64(b, 40) == b.size(), "wrong model file length");
    struct Extent {
        Index begin = 0, end = 0, width = 0;
    };
    std::array<Extent, tensors> extents{};
    Index total = 0;
    for (Index i = 0; i < count_tensors; ++i) {
        const Index p = header + entry * i;
        const Index id = u32(b, p), dtype = u32(b, p + 4), count = u32(b, p + 8);
        require(id < count_tensors && !extents[id].width, "invalid or duplicate tensor id");
        const Shape s = shape(id, m);
        require((dtype == 1 || dtype == 2) && u32(b, p + 12) == 0 && count == s.rows * s.cols,
                "bad tensor dtype, reserved bits or shape");
        const Index width = dtype == 1 ? 4 : 2;
        const U64 off = u64(b, p + 16);
        require(off >= table_end && off <= b.size() && count * width <= b.size() - off, "bad tensor range");
        const Index begin = static_cast<Index>(off), end = begin + count * width;
        for (const auto &other : extents)
            require(end <= other.begin || begin >= other.end, "overlapping tensor data");
        extents[id] = {begin, end, width};
        m.offsets_[id] = total;
        total += count;
    }
    m.weights_.resize(total);
    for (Index id = 0; id < count_tensors; ++id) {
        const auto &region = extents[id];
        const Shape s = shape(id, m);
        auto *dst = m.weights_.data() + m.offsets_[id];
        for (Index i = 0; i < s.rows * s.cols; ++i) {
            const Index j = region.begin + i * region.width;
            const float v =
                region.width == 4
                    ? std::bit_cast<float>(u32(b, j))
                    : half_to_float(std::to_integer<U32>(b[j]) | (std::to_integer<U32>(b[j + 1]) << 8));
            require(std::isfinite(v), "nonfinite model weight");
            // Position embeddings are not part of a matrix multiply.
            dst[(id != 2 && s.rows > 1) ? (i % s.cols) * s.rows + i / s.cols : i] = v;
        }
    }
    return m;
}

Arena::Arena(const Model &m, Effort effort)
    : pool_(m.scratch() + m.elements() * (profile(effort).heun ? 4 : 1)),
      projection_(profile(effort).heun && m.house_ && m.conditions() == 35 ? 16 * 1024 * 1024 : 0) {}

namespace {
// The checked public entry points and every ODE stage share this kernel.
// An integration validates the condition, time grid and buffers once.
void evaluate(const Model &m, const float *weights, const std::array<Index, tensors> &offsets,
              float *c, Condition cond, double t, std::span<const float> input,
              std::span<float> velocity, std::span<float> trace = {}) {
    const auto w = [&](Index id) { return weights + offsets[id]; };
    const auto width = m.width(), heads = m.heads(), layers = m.layers();
    const Index N = m.slots(), M = N * width, K = m.conditions();
    // Arena layout: condition + time, cond_hidden, modulation, hidden, norm, branch, QKV, FF1, velocity.
    float *emb = c + K + 16;
    float *mod = emb + width;
    float *hidden = mod + 4 * width;
    float *norm = hidden + M;
    float *branch = norm + M;
    float *qkv = branch + M;
    float *ff = qkv + 3 * M;
    std::copy(cond.begin(), cond.end(), c);
    for (Index i = 0; i < 8; ++i) {
        const auto sc = turns(t * static_cast<double>(1u << i));
        c[K + i * 2] = static_cast<float>(sc.s);
        c[K + 1 + i * 2] = static_cast<float>(sc.c);
    }
    linear(c, w(3), w(4), emb, 1, K + 16, width);
    gelu(emb, width);
    linear(input.data(), w(0), w(1), hidden, N, m.features(), width);
    for (Index i = 0; i < M; ++i)
        hidden[i] += w(2)[i];
    if (!trace.empty())
        std::copy_n(hidden, M, trace.data());
    for (Index l = 0; l < layers; ++l) {
        const Index b = 5 + 12 * l;
        linear(emb, w(b + 1), w(b + 2), mod, 1, width, 4 * width);
        rms(width, M, hidden, w(b), norm, mod);
        linear(norm, w(b + 3), w(b + 4), qkv, N, width, 3 * width);
        attention(width, heads, N, qkv, norm);
        linear(norm, w(b + 5), w(b + 6), branch, N, width, width);
        for (Index i = 0; i < M; ++i)
            hidden[i] += branch[i];
        rms(width, M, hidden, w(b + 7), norm, mod + 2 * width);
        linear(norm, w(b + 8), w(b + 9), ff, N, width, 2 * width);
        gelu(ff, 2 * M);
        linear(ff, w(b + 10), w(b + 11), branch, N, 2 * width, width);
        for (Index i = 0; i < M; ++i)
            hidden[i] += branch[i];
        if (!trace.empty())
            std::copy_n(hidden, M, trace.data() + (l + 1) * M);
    }
    const Index final = 5 + 12 * layers;
    rms(width, M, hidden, w(final), norm);
    linear(norm, w(final + 1), w(final + 2), velocity.data(), N, width, m.features());
    finite(velocity);
}
} // namespace

void Model::forward(Arena &a, Condition cond, double t, std::span<const float> input,
                    std::span<float> velocity, std::span<float> trace) const {
    check_fp();
    require(cond.size() == conditions(), "wrong condition size");
    require(!weights_.empty() && a.pool_.size() >= scratch() + elements(), "incompatible model/arena");
    require(input.size() == elements() && velocity.size() == elements(), "invalid input/velocity size");
    require(trace.empty() || trace.size() == (l_ + 1) * slots() * d_, "invalid hidden trace size");
    require(t >= 0 && t <= 1, "time out of range");
    finite(cond);
    finite(input);
    a.peak_ = std::max(a.peak_, scratch());
    evaluate(*this, weights_.data(), offsets_, a.pool_.data(), cond, t, input, velocity, trace);
}
void Model::noise(U64 seed, std::span<float> state) const {
    check_fp();
    require(state.size() == elements(), "invalid noise shape");
    Pcg32 rng(seed);
    for (Index i = 0; i < state.size(); i += 2) {
        const double radius = std::sqrt(-2 * log_unit(rng.uniform()));
        const auto sc = turns(rng.uniform());
        state[i] = static_cast<float>(radius * sc.c);
        if (i + 1 < state.size())
            state[i + 1] = static_cast<float>(radius * sc.s);
    }
}
void Model::integrate(Arena &a, Condition cond, std::span<float> state, std::span<float> trace) const {
    integrate_effort(a, cond, state, trace, profile(Effort::High));
}
void Model::integrate_effort(Arena &a, Condition cond, std::span<float> state, std::span<float> trace,
                             EffortProfile tier) const {
    const auto n = elements();
    const auto used = scratch() + n * (tier.heun ? 3 : 1);
    require(!weights_.empty() && a.pool_.size() >= used && state.size() == n, "invalid integration buffers");
    require(trace.empty() || trace.size() == (tier.steps + 1) * n, "invalid trajectory shape");
    require(cond.size() == conditions(), "wrong condition size");
    check_fp();
    finite(cond);
    finite(state);
    const bool paired = house_ && categories() == 9 && conditions() == 16;
    if (paired)
        require(cond[7] == 0 || cond[7] == 1, "invalid floor_index");
    const bool upper = paired && cond[7] == 1;
    // Inputs describe an already-regularized core relative to the UPPER outline.
    // Slot 0 is a hard inpainting mask. The initial condition remains i.i.d. noise.
    if (upper)
        require(cond[10] > 0 && cond[11] > 0 && std::abs(cond[8]) + cond[10] <= 1.00001f &&
                    std::abs(cond[9]) + cond[11] <= 1.00001f,
                "invalid upper core");
    a.peak_ = std::max(a.peak_, used);
    std::span<float> velocity(a.pool_.data() + scratch(), n);
    const float dt = 1.0f / static_cast<float>(tier.steps);
    auto lock_core = [&](std::span<float> x) {
        if (!upper)
            return;
        x[0] = 3.0f;
        std::fill_n(x.data() + 1, 8, 0.0f);
        std::copy_n(cond.data() + 8, 4, x.data() + 9);
        x[13] = 1.0f;
    };
    if (!trace.empty())
        std::copy_n(state.data(), n, trace.data());
    auto stage = [&](Index i, std::span<const float> x, std::span<float> v) {
        evaluate(*this, weights_.data(), offsets_, a.pool_.data(), cond,
                 static_cast<double>(i) / tier.steps, x, v);
    };
    for (Index i = 0; i < tier.steps; ++i) {
        stage(i, state, velocity);
        if (!tier.heun) {
            for (Index j = 0; j < n; ++j)
                state[j] += velocity[j] * dt;
        } else {
            std::span<float> predicted(velocity.data() + n, n), second(predicted.data() + n, n);
            for (Index j = 0; j < n; ++j)
                predicted[j] = state[j] + velocity[j] * dt;
            lock_core(predicted);
            stage(i + 1, predicted, second);
            for (Index j = 0; j < n; ++j)
                state[j] += (velocity[j] + second[j]) * (0.5f * dt);
        }
        lock_core(state);
        if (!trace.empty())
            std::copy_n(state.data(), n, trace.data() + (i + 1) * n);
    }
    finite(state);
}
void Model::sample(Arena &a, Condition cond, U64 seed, std::span<float> state, std::span<float> trace) const {
    noise(seed, state);
    integrate(a, cond, state, trace);
}
void Model::sample_effort(Arena &a, Condition cond, U64 seed, std::span<float> state,
                          Effort effort, CandidateScorer scorer) const {
    if (effort == Effort::High) {
        sample(a, cond, seed, state);
        return;
    }
    const auto tier = profile(effort);
    if (tier.candidates == 1) {
        noise(seed, state);
        integrate_effort(a, cond, state, {}, tier);
        return;
    }
    const auto n = elements();
    const auto used = scratch() + n * 4;
    require(state.size() == n && a.pool_.size() >= used && scorer.score, "missing candidate arena or scorer");
    std::span<float> candidate(a.pool_.data() + scratch() + 3 * n, n);
    a.peak_ = std::max(a.peak_, used);
    double best = -std::numeric_limits<double>::infinity();
    for (Index i = 0; i < tier.candidates; ++i) {
        // Preserve the baseline noise for candidate zero; additional streams use SplitMix64.
        U64 key = seed + 0x9e3779b97f4a7c15ULL * i;
        key = (key ^ (key >> 30)) * 0xbf58476d1ce4e5b9ULL;
        key = (key ^ (key >> 27)) * 0x94d049bb133111ebULL;
        noise(i == 0 ? seed : key ^ (key >> 31), candidate);
        integrate_effort(a, cond, candidate, {}, tier);
        const double value = scorer.score(scorer.context, candidate);
        require(!std::isnan(value), "NaN candidate score");
        if (i == 0 || value > best) {
            best = value;
            std::copy(candidate.begin(), candidate.end(), state.begin());
        }
    }
}
} // namespace omg::dit
