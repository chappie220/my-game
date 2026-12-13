#pragma once
#include "game/runtime/home_primitives.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace omg::city::home::planting {
using namespace detail;

constexpr double tau = 2. * std::numbers::pi;
struct Growth {
  double warmth, moisture;
  V green, shoots, flower;
};

// Average climate and local soil control the persistence of new growth.
// No abrupt climate-zone switches. Use a separate ID stream for every stem.
inline Growth season(double kelvin, double wetness, const Ground &g, Id seed) {
  auto warm = glm::smoothstep(266., 296., kelvin);
  auto moist = std::clamp(.38 * g.soil + .19 * g.vegetation +
                              .43 * glm::smoothstep(.01, .47, wetness),
                          0., 1.);
  auto dormant =
      glm::mix(V{.184, .131, .072}, V{.035, .079, .070}, float(moist));
  auto green = glm::mix(V{.18, .17, .065}, V{.020, .136, .043}, float(moist));
  auto fresh = glm::mix(V{.384, .296, .105}, V{.138, .388, .071}, float(moist));
  constexpr V petals[] = {{.934, .208, .085},
                          {.959, .579, .071},
                          {.845, .306, .411},
                          {.734, .704, .563},
                          {.510, .293, .698}};
  return {warm, moist, glm::mix(dormant, green, float(warm)),
          glm::mix(dormant * 1.66f, fresh, float(warm)),
          glm::mix(V{.278, .094, .045}, petals[seed % std::size(petals)],
                   float(warm))};
}

inline double sample(Id key, unsigned i) {
  return double(derive(key, 984, i) >> 11) * 0x1p-53;
}
inline Vec bearing(double theta) {
  return {std::cos(theta), std::sin(theta), 0.};
}

// Tapered, arched leaves. The upper normal follows the bend. Darker bases
// convey self-shading in the dense inner rosette. Coordinates are metric.
inline void blade(Mesh &m, Vec root, Vec direction, double reach, double height,
                  double arch, double spread, V color, bool broad = true) {
  const auto w = glm::cross(Z, direction);
  auto key = unsigned(m.vertices.size());
  auto pair = [&](double t, double halfWidth, float light) {
    auto t0 =
        glm::normalize(direction * reach + Z * (height + arch * (4. - 8. * t)));
    auto n = glm::cross(t0, w);
    Vec pos = root + direction * (reach * t) +
              Z * (t * height + 4. * arch * t * (1. - t));
    for (double sign : {-1., 1.}) {
      auto normal = glm::normalize(n + w * (.27 * sign));
      m.vertices.push_back({V(pos + w * (sign * halfWidth)),
                            V(normal),
                            color * light,
                            finish(Finish::Leaf, .64f),
                            {float(t * reach), float(sign * halfWidth)},
                            {V(t0), 1}});
    }
  };
  pair(0., .105 * spread, .34f);
  if (broad) {
    pair(.32, spread * .76, .72f);
    pair(.68, spread, 1.03f);
  } else
    pair(.47, spread, .91f);
  pair(1., .035 * spread, 1.17f);
  for (; key + 3 < m.vertices.size(); key += 2)
    m.indices.insert(m.indices.end(),
                     {key, key + 2, key + 1, key + 1, key + 2, key + 3});
}

// A radial flower with a raised, contrasting centre and folded petal tips.
inline void blossom(Mesh &m, Vec centre, V color, double radius, double angle) {
  auto normal = glm::normalize(Z + .9 * bearing(angle));
  auto side = glm::normalize(glm::cross(normal, Z));
  auto front = glm::cross(normal, side);
  unsigned base = unsigned(m.vertices.size());
  auto vertex = [&](Vec p, V shade) {
    m.vertices.push_back({V(centre + p),
                          V(normal),
                          shade,
                          finish(Finish::Leaf, .67f),
                          {float(glm::dot(p, side)), float(glm::dot(p, front))},
                          {V(side), 1}});
  };
  vertex(normal * (radius * .14), {.95, .525, .053});
  for (unsigned i = 0; i < 6; i++) {
    double a = angle + i * tau / 6.;
    auto axis = side * std::cos(a) + front * std::sin(a);
    auto tangent = glm::cross(normal, axis);
    vertex(axis * (radius * .28), color * .69f);
    vertex((axis * .74 - tangent * .31 + normal * .33) * radius, color);
    vertex((axis + normal * .30) * radius, color * 1.04f);
    vertex((axis * .74 + tangent * .31 + normal * .33) * radius, color);
  }
  for (unsigned i = 0; i < 6; i++) {
    unsigned j = base + i * 4 + 1, next = base + ((i + 1) % 6) * 4 + 1;
    m.indices.insert(m.indices.end(),
                     {base, j, next, j, j + 1, j + 2, j, j + 2, j + 3});
  }
}

inline void tuft(Builder &m, Vec base, Id id, const Growth &g, double scale,
                 bool broad) {
  double offset = sample(id, 0) * tau;
  auto bloom = float(sample(id, 1));
  double tall = (.31 + .22 * g.warmth + .10 * g.moisture) * scale;
  for (unsigned j = 0; j < 13; ++j) {
    auto phase = offset + j * 2.39996323;
    auto side = bearing(phase);
    auto alt = sample(id, j + 2);
    auto color = glm::mix(g.green, g.shoots, float(.25 + .70 * alt));
    if (!broad)
      color =
          glm::mix(color, V{.41, .289, .119}, float(.38 - .29 * g.moisture));
    double pitch = .20 + .74 * alt;
    blade(m.m, base + side * .013, side, scale * (.229 - .114 * alt),
          tall * pitch * .73, tall * (.294 - .17 * alt),
          scale * (broad ? .049 : .014), color, broad);
  }
  if (!broad || bloom > .82f)
    return;
  for (unsigned i = 0; i < 3; ++i) {
    auto head = base + bearing(offset + 2.1 * i) * (.084 * scale) +
                Z * (tall * (.68 + .32 * sample(id, 23 + i)));
    m.rod(base, head, .004 * scale, {g.green, Finish::Leaf, .71f}, 4);
    blossom(m.m, head, g.flower, (.024 + .036 * g.warmth) * scale,
            offset + 2.06 * i);
  }
}

inline void crown(Builder &m, Vec point, double radius, Id id,
                  const Growth &g) {
  auto tone = float(sample(id, 0));
  auto c = glm::mix(g.green, g.shoots, .14f + .66f * tone);
  double phase = tau * sample(id, 1);
  for (unsigned i = 0; i < 13; ++i) {
    double t = sample(id, i + 3);
    auto outward = bearing(phase + 2.39996323 * i);
    double l = radius * (.55 + .41 * t);
    double z = radius * (1.04 - 1.53 * t + .12 * g.warmth);
    double bend = radius * (.19 + .17 * t);
    blade(m.m, point, outward, l, z, bend, radius * (.15 + .09 * g.moisture),
          c * float(.62 + .55 * sample(id, 30 + i)));
  }
  if (sample(id, 2) < .192) {
    auto head = point + radius * (bearing(phase) * .55 + Z * .64);
    m.rod(point, head, .004, {g.green, Finish::Leaf, .71f}, 4);
    blossom(m.m, head, g.flower, radius * (.063 + .13 * g.moisture * g.warmth),
            phase);
  }
}

// Stagger the understorey between the front and rear ribbons of flowers.
inline void shrub(Builder &m, Vec root, Id key, const Growth &g) {
  Paint stem{g.green * .52f, Finish::Oak, .78f};
  double shape = .69 + .31 * sample(key, 0);
  for (unsigned i = 0; i < 3; ++i) {
    auto id = derive(key, 991, i);
    Vec side = bearing(sample(key, 1) * tau + i * tau / 3.);
    double h = shape * (.085 + .16 * g.moisture + .16 * sample(id, 2));
    Vec bud = root + side * (.094 * shape) + Z * h;
    m.tube(root, bud, .013, .005, stem, 5);
    crown(m, bud, shape * (.128 + .091 * g.warmth), id, g);
  }
}

// One forked trunk with three tiers of lateral branches, then smaller
// terminal sprays. Crown and roots stay inside the allotted planting radius.
inline void smallTree(Builder &m, Vec base, double radius, Id code,
                      const Growth &g) {
  const Paint bark{V{.146, .078, .039}, Finish::Oak, .80f};
  auto height = radius * (2.55 + g.warmth * .42 + sample(code, 0) * .33);
  double pitch = tau * sample(code, 1);
  auto axis = bearing(pitch);
  auto stem = base + Z * (height * .276) + axis * (radius * .102);
  auto fork = base + Z * (height * .491) - axis * (radius * .039);
  m.tube(base - .032 * Z, stem, .105 * radius, .070 * radius, bark);
  m.tube(stem, fork, .073 * radius, .056 * radius, bark);
  for (int i = 0; i < 4; ++i)
    m.tube(base + Z * .148, base + bearing(pitch + i * 1.58) * (.281 * radius),
           .061 * radius, .012, bark, 6);
  for (unsigned i = 0; i < 10; ++i) {
    auto id = derive(code, 985, i);
    auto dir = bearing(pitch + i * 2.39996323);
    auto perpendicular = glm::cross(Z, dir);
    double tier = double(i) / 9.;
    auto width = radius * (.554 - .22 * tier * tier - .072 * sample(id, 0));
    auto h = height * (.478 + .414 * tier + .093 * sample(id, 1));
    auto tip = base + dir * width + Z * h;
    auto start =
        glm::mix(stem, fork, i < 3 ? .22 + .17 * i : .71 + .29 * sample(id, 3));
    auto elbow = glm::mix(start, tip, .45 + .22 * sample(id, 4)) +
                 perpendicular * (radius * (.223 * sample(id, 2) - .11));
    m.tube(start, elbow, radius * .045, radius * .024, bark, 7);
    m.tube(elbow, tip, radius * .027, radius * .013, bark, 7);
    for (unsigned j = 0; j < 5; ++j) {
      auto bud = derive(id, 986, j);
      double stage = .18 + .203 * j;
      auto twig = glm::mix(elbow, tip, stage);
      auto end =
          twig +
          perpendicular *
              (radius * (j % 2 ? -.19 : .19) * (.38 + .62 * sample(bud, 7))) +
          Z * (radius * (.018 + .16 * sample(bud, 8))) + dir * (.057 * radius);
      m.tube(twig, end, .013 * radius, .004, bark, 5);
      crown(m, end, radius * (.242 + .083 * sample(bud, 9)), bud, g);
    }
  }
}
} // namespace omg::city::home::planting
