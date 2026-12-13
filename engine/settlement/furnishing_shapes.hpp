#pragma once
#include "engine/settlement/furnishing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/mat3x3.hpp>
#include <numbers>

// Geometry primitives in the maker's right-handed, metric reference frame.
namespace omg::city::home::craft {
using Color = glm::vec3;
struct Paint {
  Color color;
  Finish finish;
  float roughness;
};
constexpr Vec X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
constexpr double tau = 2. * std::numbers::pi;

struct Maker {
  Fitout &fit;
  Vec origin{};
  glm::dmat3 axes{1.};

  Vec position(Vec p) const { return origin + axes * p; }
  Maker at(Vec p, Vec right = X, Vec up = Z) const {
    return {fit, position(p),
            axes * glm::dmat3(right, glm::cross(up, right), up)};
  }
  Maker tilted(Vec p, double pitch) const {
    return at(p, X, {0, -std::sin(pitch), std::cos(pitch)});
  }
  void block(Vec c, Vec size) const {
    // Only the room and quarter-turn furniture frames issue colliders.
    auto a = position(c - size * .5), b = position(c + size * .5);
    fit.obstacles.push_back({glm::min(a, b), glm::max(a, b)});
  }
  void vertex(Vec p, Vec n, Vec t, Point uv, Paint paint) const {
    fit.mesh.vertices.push_back(
        {glm::vec3(position(p)), glm::vec3(axes * n), paint.color,
         finish(paint.finish, paint.roughness), glm::vec2(uv),
         glm::vec4(glm::vec3(axes * t), 1.f)});
  }
  unsigned start() const { return unsigned(fit.mesh.vertices.size()); }
  void triangle(unsigned a, unsigned b, unsigned c) const {
    auto &idx = fit.mesh.indices;
    idx.push_back(a);
    idx.push_back(b);
    idx.push_back(c);
  }
  void quad(Vec a, Vec b, Vec c, Vec d, Paint paint) const {
    Vec t = glm::normalize(b - a), n = glm::normalize(glm::cross(t, c - a));
    auto i = start();
    for (Vec p : {a, b, c, d})
      vertex(p, n, t, {glm::dot(p - a, t), glm::dot(p - a, glm::cross(n, t))},
             paint);
    triangle(i, i + 1, i + 2);
    triangle(i, i + 2, i + 3);
  }
  void panel(Vec c, Vec width, Vec height, Paint paint) const {
    auto a = c - (width + height) * .5;
    quad(a, a + width, a + width + height, a + height, paint);
  }
  void box(Vec c, Vec size, Paint paint) const {
    const Vec u = X * size.x, v = Y * size.y, w = Z * size.z;
    panel(c - v * .5, u, w, paint);
    panel(c + v * .5, -u, w, paint);
    panel(c + u * .5, v, w, paint);
    panel(c - u * .5, -v, w, paint);
    panel(c + w * .5, u, v, paint);
    panel(c - w * .5, u, -v, paint);
  }

  // Closed counterclockwise loops, with the first vertex repeated for the
  // texture seam. The separate caps keep normals sharp on turned wood.
  void join(unsigned row, unsigned count) const {
    for (unsigned k = 0; k < count; ++k) {
      auto i = row + k, j = i + count + 1;
      triangle(i, i + 1, j + 1);
      triangle(i, j + 1, j);
    }
  }
  void cap(std::span<const Vec> loop, bool top, Paint paint) const {
    const Vec n = top ? Z : -Z;
    unsigned i = start();
    for (Vec p : loop)
      vertex(p, n, X, {p.x, p.y * n.z}, paint);
    for (unsigned j = 2; j < loop.size(); ++j) {
      if (top)
        triangle(i, i + j - 1, i + j);
      else
        triangle(i, i + j, i + j - 1);
    }
  }

  // Revolve a radial section. Profiles may curl over a rim and descend
  // inside the object, e.g. a washbasin with an interior floor.
  void turn(Vec base, std::initializer_list<Point> profile, Paint paint,
            unsigned sides = 12, bool capped = true,
            double stretch = 1.) const {
    std::array<Vec, 24> loop;
    if (sides < 3 || sides > loop.size() || profile.size() < 2)
      throw std::invalid_argument("invalid profile");
    std::array<Vec, 24> direction;
    for (unsigned i = 0; i < sides; ++i) {
      auto a = tau * i / sides;
      direction[i] = {std::cos(a), std::sin(a), 0};
    }
    auto first = profile.begin();
    double length = 0;
    for (auto p = first; p != profile.end(); ++p) {
      Point tangent{};
      if (p != first) {
        tangent += glm::normalize(p[0] - p[-1]);
        length += glm::length(p[0] - p[-1]);
      }
      if (p + 1 != profile.end())
        tangent += glm::normalize(p[1] - p[0]);
      tangent = glm::normalize(tangent);
      auto row = start();
      double along = 0;
      for (unsigned i = 0; i <= sides; ++i) {
        Vec radial = direction[i == sides ? 0 : i];
        Vec q = base + p->x * Vec(stretch * radial.x, radial.y, 0.) + p->y * Z;
        if (i)
          along += glm::length(q - loop[i - 1]);
        if (i < sides)
          loop[i] = q;
        auto n =
            tangent.y * Vec(radial.x / stretch, radial.y, 0) - tangent.x * Z;
        Vec t{-radial.y * stretch, radial.x, 0};
        vertex(q, glm::normalize(n), glm::normalize(t), {along, length}, paint);
      }
      if (p != first)
        join(row - sides - 1, sides);
      if (capped && p + 1 == profile.end())
        cap(std::span(loop).first(sides), true, paint);
    }
    if (capped) {
      for (unsigned i = 0; i < sides; ++i) {
        loop[i] = base + Vec(stretch * direction[i].x * first->x,
                             direction[i].y * first->x, first->y);
      }
      cap(std::span(loop).first(sides), false, paint);
    }
  }

  // Furniture struts join other surfaces. Leave embedded end caps off.
  void rod(Vec a, Vec b, double radius, Paint paint,
           double endRadius = 0.) const {
    auto up = glm::normalize(b - a);
    auto right = glm::normalize(glm::cross(std::abs(up.z) > .9 ? Y : Z, up));
    at(a, right, up)
        .turn({},
              {{radius, 0},
               {endRadius > 0 ? endRadius : radius, glm::distance(a, b)}},
              paint, 7, false);
  }

  // Continuous rounded profile for upholstery and tabletops. The edge
  // normals interpolate through the bevel, meeting a flat planar centre.
  void soft(Vec c, Vec size, double radius, Paint paint) const {
    constexpr double c45 = std::numbers::sqrt2 * .5;
    constexpr Vec arc[]{X,  {c45, c45, 0},   Y,  {-c45, c45, 0},
                        -X, {-c45, -c45, 0}, -Y, {c45, -c45, 0},
                        X};
    constexpr unsigned count = 12;
    constexpr Point profile[] = {{0, -1}, {c45, -c45}, {1, 0},
                                 {1, 0},  {c45, c45},  {0, 1}};
    Vec h = size * .5;
    radius = std::min({radius, h.x * .94, h.y * .94});
    double edge = std::min(radius * .82, h.z * .9);
    std::array<Vec, count> loop;
    for (unsigned k = 0; k < 6; ++k) {
      auto z = (k < 3 ? -1 : 1) * (h.z - edge) + profile[k].y * edge;
      auto r = radius - edge + edge * profile[k].x;
      auto row = start();
      double s = 0;
      for (unsigned j = 0; j <= count; ++j) {
        unsigned corner = (j % count) / 3;
        Vec radial = arc[corner * 2 + j % 3];
        Vec p = c +
                Vec((corner == 1 || corner == 2 ? -1. : 1.) * (h.x - radius),
                    (corner >= 2 ? -1. : 1.) * (h.y - radius), z) +
                r * radial;
        if (j)
          s += glm::distance(loop[j - 1], p);
        if (j < count)
          loop[j] = p;
        vertex(p, radial * profile[k].x + Z * profile[k].y,
               glm::cross(Z, radial), {s, z}, paint);
      }
      if (k)
        join(row - count - 1, count);
    }
    // Top and bottom are coplanar with their respective edge rings.
    cap(loop, true, paint);
    for (auto &v : loop)
      v.z = c.z - h.z;
    cap(loop, false, paint);
  }
};
} // namespace omg::city::home::craft
