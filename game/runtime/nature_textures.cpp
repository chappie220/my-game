#include "game/runtime/nature_assets.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace omg::env {
namespace {
using P = glm::vec2;
using RGB = glm::vec3;
constexpr float tau = std::numbers::pi_v<float> * 2.f;

float saturate(float x) { return std::clamp(x, 0.f, 1.f); }
float square(float x) { return x * x; }
float smooth(float x) { return x * x * (3.f - 2.f * x); }
float fract(float x) { return x - std::floor(x); }
float mix(float a, float b, float t) { return a + t * (b - a); }

struct Pixel {
    RGB color; // sRGB byte units
    float height, ao, roughness;
    float alpha = 1;
};

struct Field {
    int size;
    std::vector<Pixel> pixels;
    explicit Field(int n) : size(n), pixels(n * n) {}
    Pixel &at(int x, int y) { return pixels[y * size + x]; }
};

// A separate stream per recipe keeps baking independent of scheduling and residency.
struct Random {
    uint32_t state;
    float operator()() {
        state = 1664525u * state + 1013904223u;
        return float(state >> 8) * (1.f / 16777216.f);
    }
};

struct Noise {
    float lattice[64][64];
    explicit Noise(Random &random) {
        for (auto &row : lattice)
            for (auto &p : row)
                p = random() - .5f;
    }

    // Power-of-two periods make both the value and slope periodic across UV seams.
    float operator()(float u, float v, int w, int h) const {
        const float x = u * w, y = v * h;
        const int i = int(std::floor(x)), j = int(std::floor(y));
        const int a = i & (w - 1) & 63, b = (i + 1) & (w - 1) & 63;
        const auto &lo = lattice[j & (h - 1) & 63], &hi = lattice[(j + 1) & (h - 1) & 63];
        const float t = smooth(x - i);
        return mix(mix(lo[a], lo[b], t), mix(hi[a], hi[b], t), smooth(y - j));
    }

    // Distance gap between the two closest cells gives the joints separating plates.
    float joints(float u, float v, int w, int h) const {
        const float x = u * w, y = v * h;
        const int i = int(std::floor(x)), j = int(std::floor(y));
        float first = 9, second = 9;
        for (int b = j - 1; b <= j + 1; ++b) {
            for (int a = i - 1; a <= i + 1; ++a) {
                const int cy = b & (h - 1), cx = a & (w - 1);
                const float d = square(x - a - .5f + .78f * lattice[cy][cx]) +
                                square(y - b - .5f + .78f * lattice[cx + 7][cy + 9]);
                second = std::min(second, std::max(first, d));
                first = std::min(first, d);
            }
        }
        return std::sqrt(second) - std::sqrt(first);
    }
};

Pixel bark(Surface kind, const Noise &n, float u, float v, float grain) {
    const bool decay = kind == Surface::decay, oak = kind == Surface::deciduousBark;
    const float patch = n(u, v, 4, 4), ridge = n(u, v, 8, 4);
    const float x = u + .054f * patch + .023f * ridge + .009f * n(u, v, 32, 16) +
                    .004f * n(u, v, 64, 64) + .0017f * n(u, v, 256, 256);
    const float y = v + .075f * n(u, v, 8, 8) + .015f * n(u, v, 64, 32);
    const float scales = n(x, y, 32, 8), flake = n(x, v, 128, 32);
    const float fibre = n(x, v, 256, 32), pores = n(x, v, 512, 128);
    const float joint = n.joints(x, y, oak || decay ? 32 : 16, oak ? 4 : 8);
    const float crack = square(saturate(1.f - joint * (oak ? 5.f : 7.5f) + .22f * flake));
    const float cleft = saturate(-4.f * scales - .32f + .54f * fibre);
    const float fissure = saturate(-3.4f * (flake + .44f * fibre + .26f * pores) - .91f);
    const float relief = .32f * scales + .38f * flake + .32f * fibre + .24f * pores + .17f * grain;
    const float plate = saturate(joint * 2.2f) - .5f;
    const float cavity = std::max({crack * (.76f - .55f * scales), cleft * .81f, fissure * .64f});
    const float light = .99f + .24f * plate + relief + .29f * ridge - .57f * cavity;
    RGB base = oak ? RGB(119, 108, 93) : decay ? RGB(99, 80, 62) : RGB(117, 85, 65);
    base = base * light + RGB(16, 3, -4) * n(x, v, 16, 4);
    const float colonies = decay ? .86f * n(x, v, 8, 2) + .15f : patch;
    const float speck = n(x, v, 128, 128) + .6f * grain;
    const float moss = saturate(11.f * (colonies + .52f * n(x, v, 16, 16) +
                                       .23f * n(x, v, 32, 32) + .25f * speck - .42f));
    const RGB lichen = decay ? RGB(98, 108, 46) : RGB(159, 160, 122);
    const float height = 3.f * plate - 3.6f * cavity + 2.5f * relief + moss * (1.f + speck);
    return {glm::mix(base, lichen * (light + .4f * speck), moss), height, .96f - .53f * cavity,
            .72f + .22f * saturate(.49f + .46f * cavity + .52f * flake + .41f * moss - .42f * pores)};
}

Pixel stone(bool coast, const Noise &n, float u, float v, float grain) {
    const float bed = n(u, v, 4, 4), fault = n(u, v, 16, 8);
    const float chips = n(u, v, 128, 128), fleck = n(u, v, 256, 256);
    const float x = u + .081f * bed + .02f * fault + .004f * chips;
    const float y = v + .093f * n(u, v, 4, 2) + .018f * n(u, v, 32, 16) + .005f * chips + .002f * fleck;
    const float layer = n(x, y, 8, coast ? 64 : 32);
    const float strata = n(x, y, 32, 128) * .4f + layer;
    const float edge = n.joints(x, y, 4, coast ? 16 : 8);
    const float split = saturate(1.f - 15.f * edge + .38f * chips);
    const float bevel = saturate(1.f - 3.7f * edge);
    const float crystal = saturate((fleck + .43f * grain - .26f) * 7.f);
    const float mineral = grain * .22f + chips * .36f + .44f * crystal + .32f * fleck;
    const float fracture = (.48f * split + .21f * bevel) * saturate(.73f + 1.37f * fault - .61f * layer);
    RGB color = (coast ? RGB(118, 115, 110) : RGB(136, 131, 121)) *
                (.99f + mineral + .42f * strata - fracture + .44f * fault);
    color += RGB(45, 21, 4) * bed;
    const float carpet = .82f * n(x, y, 4, 4) + .53f * n(x, y, 16, 16) + .31f * n(x, y, 64, 64) +
                         .35f * chips + .21f * grain + .2f * bevel;
    const float moss = saturate((carpet - (coast ? .46f : .19f)) * 7.f);
    const RGB velvet = coast ? RGB(161, 151, 106) : RGB(93, 106, 46);
    const float height = 3.f * strata + 1.6f * mineral - 4.6f * fracture + 1.8f * moss * (1.f + grain);
    return {glm::mix(color, velvet * (1.f + mineral + .52f * bed - .73f * split), moss), height,
            .94f - .58f * fracture, .73f + .19f * moss + .11f * fracture - .18f * mineral};
}

Pixel rings(const Noise &n, float u, float v, float grain) {
    const float x = u - .47f, y = v - .526f;
    const float radius = std::sqrt(x * x + y * y);
    const float angle = std::atan2(y, x) / tau;
    const float stain = n(u, v, 8, 8), streak = n(u, v, 128, 32);
    const float radial = radius + .013f * stain + .0018f * streak + .029f * n(u, v, 4, 4);
    const float latewood = square(saturate(3.6f * fract(67.f * radial) - 2.6f));
    const float ray = angle + .009f * n(u, v, 32, 32) + .001f * grain;
    const float split = saturate(1.f - 24.f * std::abs(fract(13.f * ray) - .5f)) *
                        saturate(4.f * (n(ray, radius, 32, 4) + radius - .18f));
    const float sap = smooth(saturate(14.f * (radial - .33f)));
    const float tint = .98f + .23f * grain + .35f * stain + .13f * streak - .34f * latewood - .77f * split;
    return {glm::mix(RGB(157, 106, 66), RGB(202, 163, 108), sap) * tint,
            .81f * streak + .26f * grain - .76f * latewood - 3.f * split,
            .95f - .57f * split - .09f * latewood, .78f + .14f * split + .13f * grain};
}

// Paint in normalized botanical coordinates, with the petiole at v=0.
// Each blade has its own longitudinal and transverse coordinates, so veins
// and serrations follow the curvature of the midrib.
class Botanical {
    Field &canvas;
    Random &random;
    const Noise &noise;

    template<class Paint>
    void blade(P root, P tip, float width, float bend, Paint paint) {
        const float length = glm::distance(root, tip);
        const P dir = (tip - root) / length, side(-dir.y, dir.x);
        const float margin = width + std::abs(bend);
        const P lo = glm::max(glm::min(root, tip) - margin, P(.0f)) * float(canvas.size);
        const P hi = glm::min(glm::max(root, tip) + margin, P(1.f)) * float(canvas.size);
        for (int j = int(lo.y); j < hi.y; ++j) {
            for (int i = int(lo.x); i < hi.x; ++i) {
                const P delta = (P(i, j) + .5f) / float(canvas.size) - root;
                const float t = glm::dot(dir, delta) / length;
                if (t < 0 || t > 1) continue;
                const float x = (glm::dot(side, delta) - 4.f * bend * t * (1.f - t)) / width;
                if (std::abs(x) <= 1)
                    paint(canvas.at(i, j), t, x);
            }
        }
    }

    void twig(P root, P tip, float width, bool woody = true) {
        const RGB barkColor = woody ? RGB(85, 64, 40) : RGB(150, 162, 62);
        blade(root, tip, width, 0, [&](Pixel &p, float t, float x) {
            const float k = 1.f - .42f * t;
            if (std::abs(x) < k) {
                const float z = std::sqrt(k * k - x * x);
                p = {barkColor * (.74f + .36f * z + .27f * (random() - .5f)),
                     .6f * width * canvas.size * z, .57f + .22f * t, .83f};
            }
        });
    }

    void leaf(P a, P b, float width, bool fern) {
        const float bend = width * .5f * (random() - .5f);
        const RGB dark(47, 90, 32), light(147, 168, 57);
        const RGB tint = glm::mix(dark, light, random() * .65f + (fern ? .24f : .07f));
        const float veinCount = fern ? 12.f : 8.f;
        blade(a, b, width, bend, [&](Pixel &p, float t, float x) {
            const float axial = std::sqrt(t * (1.f - t));
            const float saw = fract(t * veinCount * 2.f + (x > 0 ? .4f : 0.f));
            const float profile = axial * (!fern ? 1.96f : 2.95f - 2.32f * t) *
                                  (!fern ? 1.f : .89f + .11f * saw);
            const float s = std::abs(x);
            if (s > profile) return;
            const float midrib = square(saturate(1.f - s * (fern ? 6.f : 15.f)));
            const float veins = std::abs(fract(t * veinCount - s * (1.f + s) - .5f) - .5f);
            const float vein = saturate(1.f - veins * 12.f) * (1.f - s);
            const float cells = noise(t, x, 64, 32);
            const float green = .79f + .27f * t + .09f * x + .11f * cells + .21f * vein + .34f * midrib;
            const float h = (.17f * (1.f - s) + .09f * x) * width * canvas.size +
                            .93f * midrib + .52f * vein + .22f * cells;
            p = {tint * green, h, .7f + .27f * t - .06f * vein, .61f + .15f * cells + .13f * midrib};
        });
    }

    void pine() {
        const P base(.5f, .044f), end(.49f, .89f);
        twig(base, end, .015f);
        auto spray = [&](P a, P b, float reach) {
            twig(a, b, .005f);
            const P dir = glm::normalize(b - a), side(-dir.y, dir.x);
            const RGB tint = glm::mix(RGB(44, 82, 57), RGB(112, 147, 59), random() * .77f);
            for (int i = 0; i < 145; ++i) {
                const float t = i / 145.f;
                const P origin = glm::mix(a, b, t);
                const float axial = .1f + t * .68f + .5f * random();
                const P growth = dir * axial +
                                 side * ((i % 2 ? 1.f : -1.f) * (.47f + .6f * random() - .33f * t));
                const RGB color = tint * (.73f + .54f * random());
                blade(origin, origin + growth * reach, .00175f, .013f * (random() - .5f),
                      [color, t](Pixel &p, float s, float x) {
                    const float z = 1.f - x * x - square(s * s);
                    if (z > 0)
                        p = {color * (.76f + .28f * s + .21f * z) + RGB(19, 12, 1) * (s * t),
                             z * .74f, .57f + .29f * s + .12f * t, .73f - .17f * s};
                });
            }
        };
        for (float sign : {-1.f, 1.f}) {
            for (int i = 0; i < 9; ++i) {
                const float t = i / 9.f;
                const P start = glm::mix(base, end, .052f + t * .712f + random() * .034f);
                const float span = (.322f - .20f * t) * (.82f + .26f * random());
                spray(start, start + P(sign * span, .112f + random() * .073f), .083f);
            }
        }
        spray(P(.496f, .59f), end, .061f);
    }

    void ovate(P base, P direction, float t) {
        const float size = (.103f + .034f * random()) * (1.f - .21f*t*t);
        const float width = size * (.245f + .093f * random());
        const float bend = width * .58f * (random() - .5f);
        const float age = .76f*random() + .24f*t;
        const RGB tint = glm::mix(RGB(37,76,31), RGB(137,159,55), age);
        const float tilt = random() - .5f;
        blade(base, base + size * direction, width, bend, [&](Pixel &p, float v, float x) {
            const float s = std::abs(x);
            const float tooth = fract(v * 17.f + (x < 0 ? .42f : 0.f));
            const float edge = 1.92f * std::sqrt(v*(1.f-v)) * (1.16f - .34f*v) *
                               (.934f + .066f * tooth);
            if (s > edge) return;
            const float midrib = square(saturate(1.f - 11.f*s));
            const float veins = std::abs(fract(8.f*v - .78f*s - .75f*s*s + .5f) - .5f);
            const float vein = saturate(1.f - 10.f*veins)*(1.f-s);
            const float grain = noise(v,x,64,32);
            const float light = .84f+.23f*v+.28f*tilt*x+.12f*grain+.12f*vein+.24f*midrib;
            const float height = width*canvas.size*(.061f*(1.f-s*s) + .23f*tilt*x) +
                                 .5f*midrib + .22f*vein + .17f*grain;
            p = {tint*light, height, .68f+.3f*v, .56f+.08f*grain+.05f*midrib};
        });
    }

    void broadleaf() {
        // Ten curved shoots, with alternates borne on short petioles.
        // The last shoot continues the leader. Axillary shoots get shorter
        // and tilt more steeply as they approach the growing tip.
        P stem(.5f, .04f);
        for (int i = 0; i < 10; ++i) {
            const float t = i / 9.f;
            const P node(.50f + .025f * std::sin(t * 8.f), .087f + .609f * t);
            twig(stem, node, .007f - .004f * t);
            stem = node;
            const float hand = i % 2 ? 1.f : -1.f;
            const float spread = (.293f - .149f * t * t) * (.90f + .18f * random());
            const P reach = i == 9 ? P(.047f,.132f) : P(hand * spread, .105f + .072f * random());
            const P axis = glm::normalize(reach);
            const P across(-axis.y,axis.x);
            P prev = node;
            for (int j = 0; j < 6; ++j) {
                const float f = .126f + .17f * j + .034f * random();
                const P bud = node + reach * f + across * (.016f * hand * 4.f*f*(1.f-f));
                twig(prev, bud, .0036f - .0019f * f);
                prev = bud;
                const float side = (i+j)%2 ? -1.f : 1.f;
                const float angle = j == 5 ? .18f : .73f + .75f * random();
                const P direction = axis * std::cos(angle) + across * (side * std::sin(angle));
                const float stalk = .014f + .018f * random();
                const P base = bud + direction * stalk;
                twig(bud, base + .004f*direction, .0016f);
                ovate(base,direction,t);
            }
        }
    }

    void shrub() {
        P prev(.5f, 0);
        constexpr int rows = 5;
        for (int i = 0; i < rows; ++i) {
            const float t = float(i) / rows;
            const P node(.49f + .044f * (random() - .5f), .052f + t * .703f);
            twig(prev, node, .011f - .005f * t);
            prev = node;
            for (float s : {-1.f, 1.f}) {
                const P fork = node + P(s * (.17f - .08f * t), .084f + random() * .052f);
                twig(node, fork, .006f);
                constexpr float size = .18f;
                constexpr float width = size * .32f;
                leaf(fork, fork + P(s * size, size * (.49f - .94f * random())), width, false);
                leaf(fork, fork + P(s * size * .41f, size), width, false);
                const P bud = glm::mix(node, fork, .39f);
                const P tip = bud + size * P(s * .16f, .92f);
                leaf(bud, tip, width * .86f, false);
                const P outer = fork + P(s * .173f, .073f);
                twig(fork, outer, .0035f);
                leaf(outer, outer + P(s * .11f, .135f), .051f, false);
            }
        }
        const P bud(.49f, .73f);
        twig(prev, bud, .006f);
        leaf(bud, P(.55f, .988f), .088f, false);
        leaf(bud, P(.278f, .934f), .072f, false);
    }

    void frond() {
        const P a(.5f, 0), b(.5f, .95f);
        twig(a, b, .012f, false);
        for (float s : {-1.f, 1.f}) {
            for (int i = 0; i < 23; ++i) {
                const float t = i / 23.f;
                const float width = (.423f - .346f * t * t) * (.9f + .19f * random());
                const P base(.5f, .093f + .825f * t + s * .006f);
                leaf(base, base + P(s * width, .067f + .042f * random()), .021f - .009f * t, true);
            }
        }
        leaf(P(.5f, .906f), P(.505f, .991f), .034f, true);
    }

    void grass() {
        for (int i = 0; i < 57; ++i) {
            const float spread = random() - .5f;
            const float far = std::abs(spread);
            const float height = (.986f - far * .79f) * (.59f + random() * .41f);
            const float center = .5f + .46f * spread + .15f * (random() - .5f);
            const float brown = random() * .46f;
            const RGB tint = glm::mix(RGB(56, 93, 35), RGB(146, 167, 56), random());
            const float width = .0052f + .0088f * random();
            for (int y = 0; y < height * canvas.size; ++y) {
                const float t = y / (height * canvas.size);
                const float x = center + (.5f + spread * .968f - center) * t * t;
                const float radius = width * (1.f - t * t);
                const RGB color = glm::mix(tint, RGB(196, 165, 92), smooth(saturate(5.f * (t - 1.16f + brown))));
                const int lo = int(std::max(0.f, x - radius) * canvas.size);
                const int hi = int(std::min(1.f, x + radius) * canvas.size);
                for (int j = lo; j < hi; ++j) {
                    const float q = (j / float(canvas.size) - x) / width;
                    const float crease = saturate(1.f - std::abs(q) * 4.f);
                    canvas.at(j, y) = {color * (.65f + .52f * t + .13f * crease + .09f * q),
                                       .53f * crease - 1.44f * q * q, .46f + .52f * t, .62f + .18f * t};
                }
            }
        }
    }

  public:
    Botanical(Field &field, Surface kind, Random &rng, const Noise &pattern)
        : canvas(field), random(rng), noise(pattern) {
        // Pigment beneath transparent texels prevents dark fringes in coarse mips.
        const RGB undercoat = kind == Surface::pine ? RGB(67, 105, 51) : RGB(93, 131, 46);
        std::ranges::fill(canvas.pixels, Pixel{undercoat, 0, .84f, .66f, 0});
        switch (kind) {
        case Surface::pine: pine(); break;
        case Surface::broadleaf: broadleaf(); break;
        case Surface::sprig: shrub(); break;
        case Surface::frond: frond(); break;
        case Surface::grass: grass(); break;
        default: std::unreachable();
        }
    }
};

Material pack(Field &field, bool card) {
    const int size = field.size;
    auto make = [&](bool srgb) {
        return std::make_shared<TextureImage>(uint32_t(size), uint32_t(size), srgb, card,
                                              std::vector<uint8_t>(size * size * 4));
    };
    auto albedo = make(true), normal = make(false), orm = make(false);
    auto byte = [](float x) { return uint8_t(std::clamp(x + .5f, 0.f, 255.f)); };
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const auto &p = field.at(x, y);
            // Centre differences in texels; use one chart for the entire repeating solid.
            const auto height = [&](int u, int v) { return field.at(u & (size - 1), v & (size - 1)).height; };
            const float dx = height(x - 1, y) - height(x + 1, y);
            const float dy = height(x, y - 1) - height(x, y + 1);
            const RGB n = (glm::normalize(RGB(dx, dy, 2.f)) + 1.f) * 127.5f;
            const int k = (x + y * size) * 4;
            for (int c = 0; c < 3; ++c) {
                albedo->rgba[k + c] = byte(p.color[c]);
                normal->rgba[k + c] = byte(n[c]);
            }
            albedo->rgba[k + 3] = byte(p.alpha * 255.f);
            normal->rgba[k + 3] = 255;
            orm->rgba[k] = byte(p.ao * 255.f);
            orm->rgba[k + 1] = byte(p.roughness * 255.f);
            orm->rgba[k + 3] = 255;
        }
    }
    Material m;
    m.albedoMap = albedo;
    m.normalMap = normal;
    m.ormMap = orm;
    m.roughness = m.albedoWeight = 1;
    m.normalScale = card ? .68f : 1.f;
    m.alphaCutoff = card ? .34f : 0;
    return m;
}
} // namespace

Material natureMaterial(Surface kind) {
    const bool large = kind == Surface::pine || kind == Surface::broadleaf || kind == Surface::coniferBark ||
                       kind == Surface::granite || kind == Surface::decay;
    const int size = large ? 1024 : 512;
    Field field(size);
    Random random{0x3109ae2du + unsigned(kind)};
    const Noise pattern(random);
    const bool card = kind >= Surface::pine && kind <= Surface::grass;
    if (card) {
        Botanical(field, kind, random, pattern);
    } else {
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const float u = (x + .5f) / size, v = (y + .5f) / size;
                const float grain = random() - .5f;
                auto &p = field.at(x, y);
                if (kind == Surface::granite || kind == Surface::coastal)
                    p = stone(kind == Surface::coastal, pattern, u, v, grain);
                else if (kind == Surface::rings)
                    p = rings(pattern, u, v, grain);
                else
                    p = bark(kind, pattern, u, v, grain);
            }
        }
    }
    return pack(field, card);
}
} // namespace omg::env
