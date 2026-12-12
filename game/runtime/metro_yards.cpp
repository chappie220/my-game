#include "game/runtime/metro_yards.hpp"
#include "engine/settlement/metro/courtyard.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace omg::city::metro {
namespace {
using D = glm::dvec3;
using V = glm::vec3;
using enum YardUse;
constexpr V cream{.84, .81, .67};
constexpr D up{0, 0, 1};
float variation(Id id, unsigned k) {
  return float(derive(id, 3182, k) >> 40) * 0x1p-24f;
}

// All rectangles here use a metre frame on the activity, independent of
// the skewed boundaries and of the selected level of detail.
struct Frame {
  Point origin, x, y;
  double w, h;
  explicit Frame(const Quad &q)
      : origin(q[0]), x(glm::normalize(q[1] - q[0])),
        y(glm::normalize(q[3] - q[0])), w(glm::distance(q[1], q[0])),
        h(glm::distance(q[3], q[0])) {}
  Quad rect(double u, double v, double width, double height) const {
    auto a = origin + u * x + v * y;
    return {a, a + x * width, a + x * width + y * height, a + y * height};
  }
};

struct PlotMesh {
  Mesh &m;
  const Neighborhood &cell;

  void vertex(D p, D n, D t, V color) {
    m.vertices.push_back({V(p), V(n), color, {0, .81f}, {}, {V(t), 1}});
  }
  void face(D a, D b, D c, D d, V color) {
    auto first = unsigned(m.vertices.size());
    auto t = glm::normalize(b - a), n = glm::normalize(glm::cross(t, c - a));
    for (auto v : {a, b, c, d})
      vertex(v, n, t, color);
    m.indices.insert(m.indices.end(), {first, first + 1, first + 2, first,
                                       first + 2, first + 3});
  }
  void slab(const Quad &q, double rise, V color, double height = 0.) {
    std::array<D, 4> top;
    for (unsigned i = 0; i < 4; ++i)
      top[i] = {q[i], ground(cell, q[i]) + rise + height};
    face(top[0], top[1], top[2], top[3], color);
    if (height > 0.)
      for (unsigned i = 0; i < 4; ++i) {
        auto a = top[i], b = top[(i + 1) % 4];
        face(a - height * up, b - height * up, b, a, color * .76f);
      }
  }

  // A lenticular canopy with shared normals. The same stem, silhouette
  // and crown extent survive refinement. 16 vertices at neighborhood LOD.
  void tree(const ShadeTree &tree, Id seed, V leaves, bool near) {
    double r = tree.radius;
    D base{tree.center, ground(cell, tree.center) + .13};
    double height = r * (1.05 + .75 * variation(seed, 1));
    double trunk = 1.55 + .56 * r, phase = 6.28 * variation(seed, 2);
    auto join = [&](unsigned a, unsigned sides) {
      for (unsigned j = 0; j < sides; ++j) {
        auto b = a + j, c = a + (j + 1) % sides;
        m.indices.insert(m.indices.end(),
                         {b, c, c + sides, b, c + sides, b + sides});
      }
    };
    auto start = unsigned(m.vertices.size());
    unsigned sides = near ? 5 : 3;
    for (unsigned row = 0; row < 2; ++row)
      for (unsigned j = 0; j < sides; ++j) {
        double a = phase + j * 2. * std::numbers::pi / sides;
        D n{std::cos(a), std::sin(a), 0.};
        vertex(base + n * (row ? .096 : .17) + up * (row * trunk), n, up,
               {.174, .092, .043});
      }
    join(start, sides);
    D root = base + up * (trunk - .78);
    sides = near ? 7 : 4;
    unsigned rows = near ? 3 : 2;
    auto bottom = unsigned(m.vertices.size());
    vertex(root, -up, {1, 0, 0}, leaves * .55f);
    for (unsigned row = 0; row < rows; ++row) {
      double z = (row + 1.) / (rows + 1.);
      double half = 2. * z - 1.;
      double span = std::sqrt(1. - half * half);
      for (unsigned j = 0; j < sides; ++j) {
        double angle = phase + (j + .24 * row) * 2. * std::numbers::pi / sides;
        D dir{std::cos(angle), std::sin(angle), 0.};
        auto k = 5 + row * sides + j;
        auto point = root +
                     dir * (r * span * (.82 + .18 * variation(seed, k))) +
                     up * (height * (z + .09 * (variation(seed, 40 + k) - .5)));
        vertex(point, dir * span + up * half, glm::cross(up, dir),
               leaves * float(.61 + .45 * z + .17 * variation(seed, 80 + k)));
      }
      if (row)
        join(bottom + 1 + (row - 1) * sides, sides);
    }
    auto top = unsigned(m.vertices.size());
    vertex(root + up * height, up, {1, 0, 0}, leaves * 1.18f);
    for (unsigned j = 0; j < sides; ++j) {
      unsigned next = (j + 1) % sides;
      m.indices.insert(m.indices.end(),
                       {bottom, bottom + 1 + next, bottom + 1 + j,
                        top - sides + j, top - sides + next, top});
    }
  }

  void details(const Courtyard &yard, V grass, V paving) {
    auto activity = yard.activity;
    // Face movable furniture and planting rows towards the actual arrival
    // edge, including either side entrance on wide, shallow parcels.
    if (yard.path && yard.use != Badminton) {
      auto entrance = ((*yard.path)[2] + (*yard.path)[3]) * .5;
      for (unsigned k = 0; k < 4; ++k) {
        if (glm::distance(entrance, (activity[0] + activity[1]) * .5) < .01)
          break;
        std::rotate(activity.begin(), activity.begin() + 1, activity.end());
      }
    }
    Frame f(activity);
    auto paint = [&](double x, double y, double w, double h, V tint = cream) {
      slab(f.rect(x, y, w, h), .29, tint);
    };
    switch (yard.use) {
    case KitchenGarden: {
      if (f.w < 3.)
        break;
      unsigned count = std::clamp(unsigned((f.w - 1.4) / 3.), 1u, 4u);
      double band = .5 * (f.w - 1.4) / count;
      for (unsigned k = 0; k < count * 2; ++k) {
        auto tint =
            glm::mix(grass, V(.32, .43, .084), variation(yard.id, 30 + k));
        double u = (k + .15) * band + (k < count ? 0. : 1.4);
        slab(f.rect(u, .24, .7 * band, f.h - .48), .24, tint, .16);
      }
      break;
    }
    case Badminton:
      // The doubles court has a one metre run-off inside the painted slab.
      for (double u : {1., 1.76, 5.72, 9.68, 13.64, 14.4})
        paint(u - .023, 1., .046, 6.1);
      for (double v : {1., 1.46, 6.64, 7.1})
        paint(1., v - .023, 13.4, .046);
      for (double u : {1., 9.68})
        paint(u, 4.027, 4.72, .046);
      break;
    case Service:
    case Parking: {
      double spacing = f.w / yard.bays;
      V ink = yard.use == Service ? V(.86, .52, .07) : cream;
      for (unsigned i = 0; i <= yard.bays; ++i)
        paint(std::clamp(i * spacing - .045, 0., f.w - .09), 0., .09, f.h, ink);
      paint(0., f.h - .12, f.w, .12, ink);
      if (yard.use == Service)
        for (unsigned i = 0; i < yard.bays; i += 3) {
          auto color = glm::mix(V(.104, .219, .29), V(.41, .137, .052),
                                variation(yard.id, 10 + i));
          slab(f.rect(i * spacing + .55, 1., 2.5, 6.), .24, color, 2.52);
        }
      break;
    }
    case Terrace:
    case ShadeCourt: {
      if (f.w < 3.2 || f.h < 2.)
        break;
      // Low masonry seats face into the common space. The entrance at v=0
      // stays clear and the edge planting never cuts across the approach.
      double width = std::min(3.5, f.w * .54), u = .5 * (f.w - width);
      slab(f.rect(u, f.h - .82, width, .5), .24, paving * .72f, .41);
      slab(f.rect(u - .04, f.h - .86, width + .08, .58), .65, {.3, .15, .06},
           .07);
      if (f.w > 6. && f.h > 4.)
        slab(f.rect(.25, .7, .81, f.h - 1.4), .24, grass * .82f, .46);
      break;
    }
    }
  }

  void render(const Courtyard &yard, const Selection &selection) {
    auto id = yard.id;
    auto green = float(yard.greenness), old = float(yard.heritage);
    V grass = glm::mix(V(.29, .3, .098), V(.038, .217, .074), green) *
              (.76f + .41f * variation(id, 1));
    V paving = glm::mix(V(.49, .45, .369), V(.437, .253, .145), old) *
               (.79f + .31f * variation(id, 17));
    V base = grass;
    V surface = paving;
    switch (yard.use) {
    case KitchenGarden:
      surface = {.182, .106, .046};
      break;
    case Badminton:
      surface =
          glm::mix(V(.036, .241, .202), V(.471, .15, .089), variation(id, 2));
      break;
    case Terrace:
      base = glm::mix(grass, paving, .39f + .24f * old);
      break;
    case Parking:
      base = {.138, .151, .15};
      surface = {.109, .118, .132};
      break;
    case Service:
      base = {.254, .241, .21};
      surface = {.157, .174, .177};
      break;
    case ShadeCourt:
      surface = glm::mix(paving, V(.285, .255, .174), .65f * variation(id, 18));
      break;
    }
    auto start = m.vertices.size();
    slab(yard.boundary, .14, base);
    if (!yard.bays)
      for (unsigned i = 0; i < 4; ++i)
        m.vertices[start + i].albedo *= .86f + .28f * variation(id, 20 + i);
    if (selection.lod == Lod::District)
      return;
    slab(yard.approach, .21, yard.bays ? base : paving);
    if (yard.path)
      slab(*yard.path, .21, paving);
    slab(yard.activity, .24, surface);
    if (yard.use == Parking) {
      auto center = yard.trees[0].center;
      Frame island(yard.activity);
      island.origin = center;
      slab(island.rect(-1., -1.6, 2., 3.2), .22, grass);
    }
    bool near = selection.lod == Lod::Building &&
                glm::distance((yard.boundary[0] + yard.boundary[2]) * .5,
                              selection.focus) < 205.;
    if (near)
      details(yard, grass, paving);
    for (unsigned i = 0; i < std::min(yard.treeCount, near ? 6u : 1u); ++i) {
      V leaves = glm::mix(V(.116, .227, .046), V(.018, .127, .065),
                          .46f * green + .54f * variation(id, i + 3));
      tree(yard.trees[i], derive(id, 3183, i), leaves, near);
    }
  }
};
} // namespace

void yards(Mesh &m, const Plan &p, const Page &page,
           const Selection &selection) {
  if (selection.lod == Lod::Metropolitan)
    return;
  PlotMesh builder{m, p.cells.at(page.cell)};
  for (auto &lot : page.lots)
    if (auto yard = courtyard(p, lot))
      builder.render(*yard, selection);
}
} // namespace omg::city::metro
