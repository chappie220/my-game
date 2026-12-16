#include "tools/flow_train.hpp"
#include "engine/diffusion/dit.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numbers>

namespace omg::train {
namespace {
using Vec = std::vector<float>;
constexpr unsigned width = 32, heads = 2, head = width / heads, batch = 8, iterations = 3000;
constexpr float pi = std::numbers::pi_v<float>;

float unit(std::mt19937 &rng) { return float(rng() >> 8) * 0x1p-24f; }
void add(Vec &dst, const Vec &src) {
    for (size_t i = 0; i < dst.size(); ++i)
        dst[i] += src[i];
}

// Parameters and gradients are [input,output] for the two dense kernels.
// The on-disk linear weights are transposed, as for house models.
struct Tensor {
    unsigned rows, cols;
    Vec value, grad, m, v;
    bool matrix;
    Tensor(unsigned r, unsigned c, bool linear = false)
        : rows(r), cols(c), value(r*c), grad(r*c), m(r*c), v(r*c), matrix(linear) {}
    void step(unsigned t, float lr) {
        const float rate = lr * std::sqrt(1.f - std::pow(.999f, float(t))) / (1.f - std::pow(.9f, float(t)));
        for (size_t i = 0; i < value.size(); ++i) {
            float g = grad[i] / batch;
            m[i] = .9f * m[i] + .1f * g;
            v[i] = .999f * v[i] + .001f * g * g;
            if (matrix)
                value[i] *= 1.f - lr * .01f;
            value[i] -= rate * m[i] / (std::sqrt(v[i]) + 1.e-8f);
            grad[i] = 0;
        }
    }
};

Vec linear(const Vec &x, const Tensor &w, const Tensor &b) {
    const auto n = x.size() / w.rows;
    Vec y(n * w.cols);
    for (size_t i = 0; i < n; ++i) {
        float *out = &y[i*w.cols];
        std::copy(b.value.begin(), b.value.end(), out);
        for (unsigned k = 0; k < w.rows; ++k)
            for (unsigned j = 0; j < w.cols; ++j)
                out[j] += x[i*w.rows+k] * w.value[k*w.cols+j];
    }
    return y;
}
Vec backward(const Vec &x, Tensor &w, Tensor &b, const Vec &dy) {
    Vec dx(x.size());
    for (size_t i = 0; i < x.size() / w.rows; ++i) {
        const float *g = &dy[i*w.cols];
        for (unsigned j = 0; j < w.cols; ++j)
            b.grad[j] += g[j];
        for (unsigned k = 0; k < w.rows; ++k) {
            float sum = 0;
            for (unsigned j = 0; j < w.cols; ++j) {
                const unsigned id = k*w.cols+j;
                w.grad[id] += x[i*w.rows+k] * g[j];
                sum += g[j] * w.value[id];
            }
            dx[i*w.rows+k] = sum;
        }
    }
    return dx;
}

struct Gelu {
    Vec y, derivative;
    explicit Gelu(Vec x) : y(std::move(x)), derivative(y.size()) {
        for (size_t i = 0; i < y.size(); ++i) {
            float z = y[i], a = .79788456f, b = .044715f;
            float t = std::tanh(a*z*(1+b*z*z));
            derivative[i] = .5f * (1+t + z*(1-t*t)*a*(1+3*b*z*z));
            y[i] *= .5f * (1+t);
        }
    }
    Vec back(Vec g) const {
        for (size_t i = 0; i < g.size(); ++i)
            g[i] *= derivative[i];
        return g;
    }
};

struct Norm {
    Tensor &gain;
    const float *mod;
    Vec y, normalized, inv;
    Norm(const Vec &x, Tensor &gamma, const float *shift = nullptr)
        : gain(gamma), mod(shift), y(x.size()), normalized(x.size()), inv(x.size()/width) {
        for (size_t r = 0; r < x.size(); r += width) {
            float q = 0;
            for (unsigned j = 0; j < width; ++j)
                q += x[r+j]*x[r+j];
            const float a = inv[r/width] = 1.f / std::sqrt(q / width + 1e-5f);
            for (unsigned j = 0; j < width; ++j) {
                normalized[r+j] = x[r+j] * a;
                float z = normalized[r+j] * gain.value[j];
                y[r+j] = mod ? z*(1+mod[width+j]) + mod[j] : z;
            }
        }
    }
    Vec back(Vec g, float *dmod = nullptr) const {
        for (size_t r = 0; r < y.size(); r += width) {
            float dot = 0;
            for (unsigned j = 0; j < width; ++j) {
                float &v = g[r+j], z = normalized[r+j];
                if (mod) {
                    dmod[j] += v;
                    dmod[width+j] += v*z*gain.value[j];
                    v *= 1+mod[width+j];
                }
                gain.grad[j] += v*z;
                v *= gain.value[j];
                dot += z*v;
            }
            for (unsigned j = 0; j < width; ++j)
                g[r+j] = (g[r+j] - normalized[r+j]*(dot/width)) * inv[r/width];
        }
        return g;
    }
};

struct Attention {
    unsigned n;
    const Vec &qkv;
    Vec y, prob;
    static constexpr float scale = .25f;
    static_assert(head == 16);
    Attention(unsigned slots, const Vec &x)
        : n(slots), qkv(x), y(n*width), prob(heads*n*n) {
        for (unsigned h = 0; h < heads; ++h)
            for (unsigned i = 0; i < n; ++i) {
                auto *p = &prob[(h*n+i)*n];
                for (unsigned j = 0; j < n; ++j)
                    for (unsigned k = h*head; k < (h+1)*head; ++k)
                        p[j] += x[3*i*width+k] * x[(3*j+1)*width+k];
                float peak = *std::max_element(p, p+n), sum = 0;
                for (unsigned j = 0; j < n; ++j) {
                    p[j] = std::exp((p[j]-peak)*scale);
                    sum += p[j];
                }
                for (unsigned j = 0; j < n; ++j) {
                    p[j] /= sum;
                    for (unsigned k = h*head; k < (h+1)*head; ++k)
                        y[i*width+k] += p[j]*x[(3*j+2)*width+k];
                }
            }
    }
    Vec back(const Vec &g) const {
        Vec dx(qkv.size()), dp(n);
        for (unsigned h = 0; h < heads; ++h)
            for (unsigned i = 0; i < n; ++i) {
                const auto *p = &prob[(h*n+i)*n];
                float mean = 0;
                for (unsigned j = 0; j < n; ++j) {
                    dp[j] = 0;
                    for (unsigned k = h*head; k < (h+1)*head; ++k) {
                        const auto v = (3*j+2)*width+k;
                        dx[v] += p[j]*g[i*width+k];
                        dp[j] += qkv[v]*g[i*width+k];
                    }
                    mean += p[j]*dp[j];
                }
                for (unsigned j = 0; j < n; ++j) {
                    const float ds = scale*p[j]*(dp[j]-mean);
                    for (unsigned k = h*head; k < (h+1)*head; ++k) {
                        auto q = 3*i*width+k, key = (3*j+1)*width+k;
                        dx[q] += ds*qkv[key];
                        dx[key] += ds*qkv[q];
                    }
                }
            }
        return dx;
    }
};

// Rectified path x(t) = (1-t) noise + t data. The interpolant and its
// derivative are frozen for validation, including the time and noise.
struct Path {
    Vec c, x, velocity;
    float t;
    Path(Example ex, std::mt19937 &rng)
        : c(std::move(ex.condition)), x(ex.target.size()), velocity(x.size()), t(unit(rng)) {
        for (size_t i = 0; i < x.size(); i += 2) {
            float r = std::sqrt(-2.f*std::log(1.f-unit(rng))), a = 2*pi*unit(rng);
            x[i] = r*std::cos(a);
            x[i+1] = r*std::sin(a);
        }
        for (size_t i = 0; i < x.size(); ++i) {
            velocity[i] = ex.target[i] - x[i];
            x[i] += t*velocity[i];
        }
    }
};
float loss(Vec &prediction, const Vec &target) {
    float mse = 0;
    for (size_t i = 0; i < target.size(); ++i) {
        const float error = prediction[i]-target[i];
        mse += error*error;
        prediction[i] = 2*error/target.size();
    }
    return mse/target.size();
}

struct Network {
    unsigned n, k, f;
    std::vector<Tensor> p;
    Network(unsigned slots, const Path &ex, std::mt19937 &rng)
        : n(slots), k(ex.c.size()), f(ex.x.size()/n) {
        constexpr unsigned d = width;
        p = {{f,d,true}, {1,d}, {n,d}, {k+16,d,true}, {1,d},
             {1,d}, {d,4*d,true}, {1,4*d}, {d,3*d,true}, {1,3*d},
             {d,d,true}, {1,d}, {1,d}, {d,2*d,true}, {1,2*d},
             {2*d,d,true}, {1,d}, {1,d}, {d,f,true}, {1,f}};
        for (auto &w : p)
            if (w.matrix || &w == &p[2]) {
                const float a = w.matrix ? std::sqrt(3.f/w.rows) : .45f;
                for (float &z : w.value)
                    z = a*(2*unit(rng)-1);
            }
        for (int id : {5,12,17})
            std::ranges::fill(p[id].value, 1.f);
    }

    float evaluate(const Path &sample, bool train) {
        Vec c = sample.c;
        for (int i = 0; i < 8; ++i) {
            double angle = 2*std::numbers::pi*sample.t*(1<<i);
            c.push_back(float(std::sin(angle)));
            c.push_back(float(std::cos(angle)));
        }
        Gelu emb(linear(c, p[3], p[4]));
        Vec mod = linear(emb.y, p[6], p[7]);
        Vec x = linear(sample.x, p[0], p[1]);
        add(x, p[2].value);
        Norm a(x, p[5], mod.data());
        Vec qkv = linear(a.y, p[8], p[9]);
        Attention att(n, qkv);
        Vec z = linear(att.y, p[10], p[11]);
        add(z, x);
        Norm b(z, p[12], mod.data()+2*width);
        Gelu ff(linear(b.y, p[13], p[14]));
        Vec y = linear(ff.y, p[15], p[16]);
        add(y, z);
        Norm final(y, p[17]);
        Vec g = linear(final.y, p[18], p[19]);
        float mse = loss(g, sample.velocity);
        if (train) {
            Vec dm(mod.size());
            Vec dy = final.back(backward(final.y, p[18], p[19], g));
            auto df = ff.back(backward(ff.y, p[15], p[16], dy));
            auto dz = b.back(backward(b.y, p[13], p[14], df), dm.data()+2*width);
            add(dz, dy);
            auto dq = att.back(backward(att.y, p[10], p[11], dz));
            auto dx = a.back(backward(a.y, p[8], p[9], dq), dm.data());
            add(dx, dz);
            add(p[2].grad, dx);
            backward(sample.x, p[0], p[1], dx);
            auto de = emb.back(backward(emb.y, p[6], p[7], dm));
            backward(c, p[3], p[4], de);
        }
        return mse;
    }
};

// Positive magnitudes are rounded to the nearest half with ties to even.
uint16_t half(float z) {
    if (!std::isfinite(z) || std::abs(z) > 65504)
        throw std::runtime_error("weight outside binary16 range");
    const uint16_t sign = std::signbit(z) ? 0x8000 : 0;
    float x = std::abs(z);
    if (x < 0x1p-14f)
        return sign | uint16_t(std::nearbyint(x*0x1p24f));
    auto bits = std::bit_cast<uint32_t>(x) - (112u << 23);
    return sign | uint16_t((bits + 4095 + ((bits >> 13) & 1u)) >> 13);
}

struct Writer {
    std::ofstream file;
    Writer(const std::filesystem::path &path, const char *magic) {
        file.exceptions(std::ios::badbit | std::ios::failbit);
        file.open(path, std::ios::binary);
        file.write(magic, 8);
        put(3);
    }
    void put(uint64_t value, unsigned bytes = 4) {
        for (unsigned i = 0; i < bytes; ++i)
            file.put(char(value >> (8*i)));
    }
    void floats(const Vec &x) {
        for (float v : x)
            put(std::bit_cast<uint32_t>(v));
    }
};
void save(const std::filesystem::path &path, const Network &net, unsigned categories) {
    Writer out(path, "OMGMIC03");
    for (auto u : {0x01020304u, net.n, width, 1u, heads, categories, unsigned(net.p.size())})
        out.put(u);
    size_t offset = 56 + 24*net.p.size(), size = offset;
    for (const auto &w : net.p)
        size += 2*w.value.size();
    out.put(size, 8);
    out.put(net.k);
    out.put(net.f);
    unsigned id = 0;
    for (const auto &w : net.p) {
        out.put(id++);
        out.put(2);
        out.put(w.value.size());
        out.put(0);
        out.put(offset, 8);
        offset += w.value.size()*2;
    }
    for (const auto &w : net.p)
        for (size_t i = 0; i < w.value.size(); ++i)
            out.put(half(w.value[w.matrix ? (i%w.rows)*w.cols+i/w.rows : i]), 2);
    out.file.close();
}

void golden(const std::filesystem::path &path, const dit::Model &model, dit::Arena &arena, const Path &ex) {
    constexpr uint64_t seed = 74821;
    Vec state(model.elements()), velocity(state.size()), trajectory(state.size()*(dit::steps+1));
    Vec hidden((1+model.layers())*model.width()*model.slots());
    model.forward(arena, ex.c, ex.t, ex.x, velocity, hidden);
    model.sample(arena, ex.c, seed, state, trajectory);
    Writer out(path, "OMGGLD03");
    out.put(model.categories());
    out.put(seed, 8);
    out.floats(ex.c);
    out.put(std::bit_cast<uint32_t>(ex.t));
    out.floats(ex.x);
    out.floats(hidden);
    out.floats(velocity);
    out.floats(trajectory);
    out.file.close();
}
} // namespace

int run(const std::string &name, unsigned slots, unsigned categories, Simulator simulate) {
    std::mt19937 rng(74821), held(92173);
    std::vector<Path> test;
    for (unsigned i = 0; i < 128; ++i)
        test.emplace_back(simulate(held), held);
    Network net(slots, test.front(), rng);
    auto validate = [&] {
        double sum = 0;
        for (const auto &example : test)
            sum += net.evaluate(example, false);
        return sum/test.size();
    };
    const auto initial = validate();
    std::cout << std::fixed << std::setprecision(8) << name << " initial val=" << initial << std::endl;
    double total = 0;
    for (unsigned step = 1; step <= iterations; ++step) {
        for (unsigned j = 0; j < batch; ++j)
            total += net.evaluate(Path(simulate(rng), rng), true);
        float rate = .00025f + .0015f*(1+std::cos(pi*step/iterations));
        for (auto &w : net.p)
            w.step(step, rate);
        if (step % 250 == 0) {
            std::cout << "step=" << step << " train=" << total/(250*batch)
                      << " val=" << validate() << std::endl;
            total = 0;
        }
    }
    const auto root = std::filesystem::path(OMG_DIFFUSION_ASSETS)/name;
    std::filesystem::create_directories(root);
    const auto weights = root/(name+"_fp16.bin");
    save(weights, net, categories);
    const auto model = dit::Model::load(weights);
    dit::Arena arena(model);
    Vec v(model.elements());
    double quantized = 0;
    for (const auto &ex : test) {
        model.forward(arena, ex.c, ex.t, ex.x, v);
        quantized += loss(v, ex.velocity);
    }
    quantized /= test.size();
    std::cout << "reloaded_fp16 val=" << quantized << " parameters=" << model.parameter_count() << '\n';
    if (!(quantized < .7*initial && std::abs(quantized-validate()) < .001))
        throw std::runtime_error("insufficient convergence or FP16 inference mismatch");
    golden(root/"golden_fp16.bin", model, arena, test.front());
    return 0;
}
} // namespace omg::train
