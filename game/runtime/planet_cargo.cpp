#include "game/runtime/planet_cargo.hpp"

#include "engine/planet/coordinates.hpp"
#include "engine/renderer/render_world.hpp"
#include "game/runtime/home_hud_font.hpp"

#include <algorithm>
#include <cassert>
#include <format>
#include <optional>

namespace omg::planet {
namespace {
using V = glm::vec3;
constexpr V x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
constexpr V graphite{.029f, .038f, .048f}, steel{.33f, .37f, .40f}, ink{.016f, .021f, .027f};
constexpr V paper{.90f, .86f, .71f}, amber{1.f, .57f, .044f};
enum Finish : unsigned { enamel, rubber, alloy };

// All dimensions are in the body's local metres. Batch every detail by finish.
struct CaseMesh {
    Mesh mesh;
    std::array<std::vector<std::uint32_t>, 3> indices;

    void face(Finish finish, V tint, V normal, V a, V b, V c, std::optional<V> d = {}) {
        const V t = glm::normalize(b - a);
        const auto first = std::uint32_t(mesh.vertices.size());
        auto add = [&](V p) {
            mesh.vertices.push_back({p, normal, tint, {}, {glm::dot(p, t), glm::dot(p, glm::cross(normal, t))},
                                     {t, 1.f}});
        };
        add(a);
        add(b);
        add(c);
        const bool flip = glm::dot(glm::cross(b - a, c - a), normal) < 0;
        auto triangle = [&](unsigned j, unsigned k) {
            indices[finish].insert(indices[finish].end(),
                                   {first, first + (flip ? k : j), first + (flip ? j : k)});
        };
        triangle(1, 2);
        if (d) {
            add(*d);
            triangle(2, 3);
        }
    }

    // Six inset faces, twelve edge strips and eight three-way corner cuts.
    void shell(Finish finish, V tint, V center, V half, float cut) {
        assert(glm::all(glm::greaterThan(half, V(cut))));
        const V core = half - cut;
        constexpr glm::mat3 axes(1);
        for (unsigned i = 0; i < 3; ++i) {
            const auto j = (i + 1) % 3, k = (i + 2) % 3;
            const V u = axes[j] * core[j], v = axes[k] * core[k];
            for (float side : {-1.f, 1.f}) {
                const V n = axes[i] * side, p = center + n * half[i];
                face(finish, tint, n, p-u-v, p+u-v, p+u+v, p-u+v);
                for (float edge : {-1.f, 1.f}) {
                    const V m = axes[j] * edge;
                    const V a = p + edge * u, b = center + n * core[i] + m * half[j];
                    face(finish, tint, glm::normalize(n + m), a-v, a+v, b+v, b-v);
                }
            }
        }
        for (float i : {-1.f, 1.f})
            for (float j : {-1.f, 1.f})
                for (float k : {-1.f, 1.f}) {
                    const V n(i, j, k), p = center + n * core;
                    face(finish, tint, glm::normalize(n), p+x*i*cut, p+y*j*cut, p+z*k*cut);
                }
    }

    void stripe(V center, V u, V v, V normal) {
        face(enamel, ink, normal, center-u-v, center+u-v, center+u+v, center-u+v);
        for (int i = -2; i <= 2; ++i) {
            const V p = center + u * (.36f * i) + .001f * normal;
            const V a = p - v - .08f * u, b = p + v + .08f * u;
            face(enamel, amber, normal, a-.09f*u, a+.09f*u, b+.09f*u, b-.09f*u);
        }
    }

    void stencil(std::string_view text, V center, V u, V v, V normal, float scale) {
        V pen = center - (3.f * float(text.size()) - .5f) * scale * u + 3.5f * scale * v;
        for (unsigned char c : text) {
            const auto glyph = city::home::hud::bitmap(c, 8);
            for (int j = 0; j < glyph.height; ++j)
                for (int i = 0; i < glyph.width; ++i) {
                    if (!glyph.coverage[j * glyph.width + i])
                        continue;
                    const V a = pen + (float(i) * u - float(j) * v) * scale;
                    face(enamel, paper, normal, a, a+scale*u, a+scale*(u-v), a-scale*v);
                }
            pen += float(glyph.advance) * scale * u;
        }
    }

    std::shared_ptr<const Mesh> build(unsigned index) {
        const V h = crateHalf[index];
        const V paint = index == 0 ? V(.92f, .18f, .022f) : V(.028f, .36f, .36f);
        const float seam = h.z - .17f;
        shell(enamel, paint, -z*.078f, h-V(.034f,.034f,.102f), .036f);
        shell(rubber, ink, z*seam, {h.x-.028f,h.y-.028f,.014f}, .009f);
        shell(enamel, paint*1.06f, z*(h.z-.096f), {h.x-.026f,h.y-.026f,.065f}, .019f);

        for (float i : {-1.f, 1.f}) {
            // The top skids and feet define the exact collision height.
            shell(rubber, graphite, {i*(h.x-.079f),0,h.z-.022f}, {.036f,h.y-.09f,.021f}, .007f);
            shell(enamel, paint*.81f, {i*.077f,0,h.z-.025f}, {.058f,h.y-.14f,.012f}, .006f);
            for (float j : {-1.f, 1.f}) {
                const V post(i*(h.x-.065f),j*(h.y-.065f),0);
                shell(alloy, graphite*1.9f, post, {.055f,.055f,h.z-.062f}, .014f);
                for (float end : {-1.f, 1.f}) {
                    const V corner = post + end*z*(h.z-.061f);
                    shell(rubber, graphite, corner, {.064f,.065f,.061f}, .015f);
                    shell(alloy, steel, corner + .059f*i*x, {.006f,.024f,.023f}, .005f);
                }
            }
        }
        for (V n : {-x, x, -y, y}) {
            const V u = glm::cross(z, n);
            const float extent = glm::dot(glm::abs(n), h), span = glm::dot(glm::abs(u), h);
            auto plate = [&](Finish finish, V tint, float a, float b, float depth,
                             float width, float height, float thickness, float bevel) {
                const V p = u*a + z*b + n*(extent-depth-thickness);
                shell(finish, tint, p, glm::abs(u)*width + z*height + glm::abs(n)*thickness, bevel);
            };
            // Moulded flutes, recessed clasp beds, brushed toggles and pins.
            const float offset = span - .183f;
            for (float sign : {-1.f, 1.f}) {
                const float a = sign * offset;
                plate(enamel, paint*.78f, a,-.13f,.016f, .046f,h.z-.21f,.016f,.009f);
                plate(rubber, ink, a,seam,.012f, .052f,.098f,.017f,.009f);
                plate(alloy, steel, a,seam+.014f,.007f, .038f,.068f,.009f,.006f);
                plate(alloy, graphite, a,seam-.028f,.003f, .029f,.019f,.005f,.004f);
                plate(alloy, steel*1.4f, a,seam+.045f,.001f, .043f,.009f,.006f,.004f);
            }
            const float half = offset-.074f;
            plate(rubber, graphite, 0,seam+.01f,.018f, half,.047f,.012f,.01f);
            plate(alloy, steel*.47f, 0,seam+.01f,.008f, half-.023f,.017f,.009f,.006f);
            const float scale = std::min(.016f, half/12.f);
            const V label = n*(extent-.033f) - z*.081f;
            stencil(index == 0 ? "A-07" : "B-12", label, u, z, n, scale);
            stripe(label-z*(h.z-.167f), u*half, z*.019f, n);
        }
        for (unsigned i = 0; i < indices.size(); ++i) {
            mesh.subsets.push_back({std::uint32_t(mesh.indices.size()), std::uint32_t(indices[i].size()), i});
            mesh.indices.insert(mesh.indices.end(), indices[i].begin(), indices[i].end());
        }
        mesh.finalize();
        assert(glm::length(mesh.bounds.minimum+h)<1.e-6f && glm::length(mesh.bounds.maximum-h)<1.e-6f);
        return std::make_shared<const Mesh>(std::move(mesh));
    }
};
} // namespace

void drawCargo(Frame &frame, unsigned index, const physics::Pose &pose, glm::dvec3 eye) {
    static const std::array cases{CaseMesh{}.build(0), CaseMesh{}.build(1)};
    static const std::array<Material,3> materials{{
        {.metallic=.12f,.roughness=.38f},
        {.roughness=.76f},
        {.metallic=.72f,.roughness=.29f}
    }};
    auto model = glm::mat4_cast(pose.rotation);
    model[3] = glm::vec4(relativeFloat(pose.center, eye), 1.f);
    submitInstance(frame, {cases.at(index), {}}, model, materials);
}

std::shared_ptr<const Overlay> surfaceHud(std::string_view state, bool third, unsigned paceCm, unsigned w, unsigned h) {
    // Straight-alpha sRGB. The caller retains the patch until its text or size changes.
    using Color = std::uint32_t;
    constexpr Color slate=0xdf211811, ivory=0xffeff6fa, sun=0xff50bdff, muted=0xffa99e92;
    auto overlay = std::make_shared<Overlay>();
    const unsigned d = std::clamp(std::min(w/440, h/300), 1u, 4u);
    const unsigned margin = 9*d, key = 77*d;
    const unsigned width = key + 31*d, height = 38*d;
    if (w < width + 2*margin || h < height + 2*margin)
        return overlay;
    Overlay::Patch plate{margin,h-margin-height,width,height,std::vector<Color>(width*height)};
    auto rect = [&](unsigned left, unsigned top, unsigned dx, unsigned dy, Color color) {
        for (unsigned j = top; j < top+dy; ++j)
            std::fill_n(plate.pixels.begin()+j*width+left, dx, color);
    };
    for (unsigned j=0; j<height; ++j) {
        const unsigned cut = 4*d-std::min(4*d,j);
        const unsigned left = 4*d-std::min(4*d,height-1-j);
        rect(left,j,width-left-cut,1,slate);
    }
    auto text = [&](unsigned left, unsigned top, std::string_view value, Color color) {
        for (unsigned char c : value) {
            const auto g = city::home::hud::bitmap(c, int(8*d));
            for (int j=0; j<g.height; ++j)
                for (int i=0; i<g.width; ++i)
                    if (g.coverage[j*g.width+i])
                        plate.pixels[(j+top)*width+left+i] = color;
            left += unsigned(g.advance);
        }
    };
    rect(4*d,5*d,2*d,9*d,sun);
    text(10*d,6*d,state == "SPRINT" ? "GROUNDED" : state,ivory);
    rect(key-4*d,5*d,1,9*d,muted);
    rect(key,4*d,11*d,11*d,ivory);
    text(key+3*d,6*d,"V",0xff211811);
    text(key+15*d,6*d,third ? "3P" : "1P",sun);
    // The dial shows the selected cruise target, independent of slope, drag and acceleration.
    const auto gait = state == "SPRINT" ? "SPRINT" : state != "GROUNDED" ? "PACE" :
                      paceCm < 220 ? "WALK" : "JOG";
    text(6*d,18*d,std::format("{}.{:02} M/S", paceCm/100, paceCm%100),ivory);
    text(60*d,18*d,gait,sun);
    constexpr unsigned segments = 20;
    const unsigned fill = paceCm * segments * 5*d / 600;
    for (unsigned i = 0; i < segments; ++i) {
        const unsigned offset = i*5*d;
        const unsigned top = (i%5 == 0 ? 28 : 30)*d;
        rect(5*d+offset,top,4*d,33*d-top,muted);
        if (offset < fill)
            rect(5*d+offset,top,std::min(4*d, fill-offset),33*d-top,sun);
    }
    overlay->patches.push_back(std::move(plate));
    return overlay;
}
} // namespace omg::planet
