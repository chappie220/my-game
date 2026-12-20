#include "game/runtime/home_garden.hpp"
#include "engine/settlement/approach.hpp"
#include "game/runtime/home_garden_plants.hpp"
#include <array>

namespace omg::city::home {
namespace {
using namespace planting;

constexpr Paint basalt{{.105, .109, .093}, Finish::Stone, .78f};
constexpr Paint coping{{.527, .478, .390}, Finish::Stone, .64f};
constexpr Paint slate{{.076, .093, .082}, Finish::Steel, .42f};
constexpr Paint bronze{copper, Finish::Brass, .37f};
constexpr Paint teak{{.345, .177, .088}, Finish::Oak, .52f};

struct Court {
  const Plan &p;
  const Grid &grid;
  Point start;
  Polygon lot;
  Point bayLo{1.e9}, bayHi{-1.e9};

  Ground sampleAt(Point q) const { return grid(Point(p.world(Vec(q, 0.)))); }
  double pavement(Point q) const {
    auto xy = glm::clamp(Point(p.world(Vec(q, 0.))), Point(-grid.extent()),
                         Point(grid.extent()));
    return grid(xy).height - p.origin.z + approachLift;
  }
  double inward(size_t j, Point q) const {
    auto edge = lot[(j + 1) % lot.size()] - lot[j];
    Point n = glm::normalize(Point{-edge.y, edge.x});
    return glm::dot(q - lot[j], n);
  }
  bool legal(std::span<const Point> tile, auto point) const {
    Point lo{1.e9}, hi{-1.e9};
    for (auto t : tile) {
      auto q = point(t);
      for (size_t i = 0; i < lot.size(); ++i)
        if (!(inward(i, q) >= .015))
          return false;
      lo = glm::min(lo, q);
      hi = glm::max(hi, q);
    }
    return hi.x < bayLo.x - .13 || lo.x > bayHi.x + .13 ||
           hi.y < bayLo.y - .13 || lo.y > bayHi.y + .13;
  }
  // Intersect the convex parcel's half planes with a full-depth band.
  // Keep clear of service bays and both the sloped walk and the porch.
  Point interval(Point span, double front, double rear) const {
    for (size_t i = 0; i < lot.size(); ++i) {
      auto e = lot[(i + 1) % lot.size()] - lot[i];
      double dx = -e.y / glm::length(e);
      auto margin =
          std::min(inward(i, {0., front}), inward(i, {0., rear})) - .075;
      if (dx > 1.e-9)
        span.x = std::max(span.x, -margin / dx);
      else if (dx < -1.e-9)
        span.y = std::min(span.y, -margin / dx);
      else if (margin < 0.)
        return {};
    }
    if (front < bayHi.y + .15 && rear > bayLo.y - .15) {
      double left = bayLo.x - .15 - span.x, right = span.y - .15 - bayHi.x;
      if (left >= right)
        span.y = std::min(span.y, bayLo.x - .15);
      else
        span.x = std::max(span.x, bayHi.x + .15);
    }
    return span;
  }
  std::optional<Box> base(Point lo, Point hi, double rise) const {
    double z0 = 1.e6, z1 = -1.e6;
    for (unsigned y = 0; y <= 4; ++y)
      for (unsigned x = 0; x <= 8; ++x) {
        auto g = sampleAt(glm::mix(lo, hi, Point{x / 8., y / 4.}));
        if (g.water > .1 || g.river >= .5 || g.slope > .18)
          return {};
        z0 = std::min(z0, g.height - p.origin.z);
        z1 = std::max(z1, g.height - p.origin.z);
      }
    if (z1 - z0 > .335)
      return {};
    return Box{Vec(lo, z0 - .065), Vec(hi, z1 + rise)};
  }
};

// A tile can gain one vertex at each of three clipping planes: parcel
// frontage, porch toe and the diagonal of the approach survey triangles.
struct Tile {
  std::array<Point, 7> points{};
  unsigned count{};
  void cut(auto distance) {
    if (!count)
      return;
    Tile dst;
    auto prev = points[count - 1];
    auto d = distance(prev);
    for (unsigned i = 0; i < count; ++i) {
      auto q = points[i];
      auto h = distance(q);
      if (h * d < 0) {
        auto t = d / (d - h);
        // Snap an intersection to the kept endpoint if less than .1mm
        // apart. Avoid slivers collapsing in the float vertex buffer.
        if ((h > 0 ? 1. - t : t) * glm::distance(q, prev) > .00006)
          dst.points[dst.count++] = glm::mix(prev, q, t);
      }
      if (h >= 0)
        dst.points[dst.count++] = q;
      prev = q;
      d = h;
    }
    *this = dst;
  }
};

// Match appendGroundStrip: the ground below each cross-section
// is sampled only at its ends; the left-to-right diagonal splits each quad.
void pavers(Builder &m, const Court &court, Point door, double toe) {
  auto delta = door - court.start;
  auto length = glm::length(delta);
  auto side = Point{-delta.y, delta.x} * (.5 * approachWidth / length);
  int count = int(std::ceil(length / 2.));
  constexpr double seams[] = {0., .083, .363, .637, .917, 1.};
  for (int k = 0; k < count; ++k) {
    auto left = court.start + delta * (double(k) / count) - side;
    auto u = side * 2., v = delta / double(count);
    auto point = [&](Point t) { return left + u * t.x + v * t.y; };
    auto z = [&](Point t) { return court.pavement(point(t)); };
    double a = z({0, 0}), b = z({1, 0}), c = z({0, 1}), d = z({1, 1});
    for (int i = 0; i < 5; ++i)
      for (int j = 0; j < 4; ++j) {
        constexpr double inset = .0023;
        auto x0 = seams[i] + inset, x1 = seams[i + 1] - inset,
             y0 = j * .25 + inset, y1 = (j + 1) * .25 - inset;
        Tile tile{{Point{x0, y0}, Point{x1, y0}, Point{x1, y1}, Point{x0, y1}},
                  4};
        tile.cut([&](Point t) { return toe - .009 - point(t).y; });
        tile.cut([&](Point t) { return court.inward(0, point(t)) - .025; });
        if (tile.count < 3 ||
            !court.legal(std::span(tile.points).first(tile.count), point))
          continue;
        auto face = i == 0 || i == 4 ? basalt : coping;
        face.color *= float(
            .69 + .18 * sample(court.p.building, 100 + 20 * k + 4 * i + j));
        for (double sign : {-1., 1.}) {
          auto part = tile;
          part.cut([&](Point t) { return sign * (t.x - t.y); });
          if (part.count < 3)
            continue;
          Vec du{u, sign < 0 ? d - c : b - a}, dv{v, sign < 0 ? c - a : d - b};
          auto normal = glm::normalize(glm::cross(dv, du));
          auto tangent = glm::normalize(dv);
          auto across = glm::cross(normal, tangent);
          unsigned first = unsigned(m.m.vertices.size());
          for (unsigned t = 0; t < part.count; ++t) {
            auto q = Vec(left, a + .003) + du * part.points[t].x +
                     dv * part.points[t].y;
            m.m.vertices.push_back(
                {V(q),
                 V(normal),
                 face.color,
                 finish(face.kind, face.roughness),
                 {float(glm::dot(q, tangent)), float(glm::dot(q, across))},
                 {V(tangent), 1}});
            if (t >= 2)
              m.m.indices.insert(m.m.indices.end(),
                                 {first, first + t, first + t - 1});
          }
        }
      }
  }
}

void mailbox(Builder &m, Box box, Id id) {
  const auto [a, b] = box;
  Vec c = box.center();
  c.z = b.z;
  auto enamel = id & 1 ? Paint{green, Finish::Steel, .35f}
                       : Paint{{.37, .066, .037}, Finish::Steel, .36f};
  m.trim({c.x, c.y, a.z + box.size().z * .5 - .13},
         {.11, .11, box.size().z - .26}, teak);
  m.trim({c.x, c.y, a.z + .128}, {.136, .136, .25}, slate);
  m.trim(c - .174 * Z, {.41, .246, .295}, enamel);
  m.trim(c - .028 * Z, {.451, .285, .059}, slate);
  m.trim(c - .132 * Y - .123 * Z, {.304, .024, .039}, slate);
  m.trim(c - .151 * Y - .095 * Z, {.336, .045, .018}, bronze);
  m.trim(c - .128 * Y - .232 * Z, {.139, .016, .063}, coping);
  m.rod(c - .144 * Y - .21 * Z + X * .146, c - .149 * Y - .21 * Z + X * .146,
        .014, bronze);
  m.trim(c - .151 * Y - .21 * Z + X * .146, {.015, .008, .026}, bronze);
  for (int j = 0; j < 3; ++j)
    m.trim(c - .138 * Y - .224 * Z + X * (.031 * (j - 1)), {.016, .008, .024},
           slate);
}

void seat(Builder &m, Box base) {
  auto c = base.center();
  c.z = base.hi.z;
  double half = base.size().x * .5;
  for (double side : {-1., 1.}) {
    auto q = c + side * (half - .15) * X;
    for (double row : {-.152, .152}) {
      auto p = q + Y * row;
      m.trim({p.x, p.y, base.lo.z + .5 * (base.size().z - .47)},
             {.061, .07, base.size().z - .47}, slate);
    }
    m.trim(q - .48 * Z, {.09, .436, .071}, slate);
    m.trim(q - .245 * Z + .221 * Y, {.061, .061, .489}, slate);
    m.trim(q - .216 * Z, {.061, .426, .052}, teak);
    m.trim(q - .346 * Z - .179 * Y, {.045, .045, .224}, slate);
  }
  for (int j = 0; j < 5; ++j)
    m.trim(c - .428 * Z + Y * (-.195 + j * .089), {half * 2., .081, .048},
           teak);
  for (int j = 0; j < 3; ++j)
    m.trim(c + .165 * Y - Z * (.052 + j * .106), {half * 2., .046, .092}, teak);
}

void planter(Builder &m, Box bed, Id key, bool tree, const Growth &growth,
             bool timber) {
  auto [a, b] = bed;
  auto c = bed.center(), d = bed.size();
  Paint ash = timber ? teak : Paint{limestone, Finish::Stone, .77f};
  m.box({a + Vec{.018, .018, 0}, b - Vec{.018, .018, .084}}, basalt);
  int n = int(std::ceil(d.x / (timber ? 1.55 : .52)));
  double width = d.x / n;
  for (int i = 0; i < n; ++i) {
    auto paint = ash;
    paint.color *= float(.78 + .28 * sample(key, i));
    for (int side : {-1, 1})
      m.trim(
          {a.x + width * (i + .5), c.y + side * (d.y * .5 - .045), c.z - .039},
          {width - .006, .084, d.z - .083}, paint);
  }
  for (double side : {-1., 1.}) {
    m.trim({c.x + side * (d.x * .5 - .048), c.y, c.z - .041},
           {.09, d.y - .179, d.z - .082}, ash);
    m.trim({c.x + side * (d.x * .5 - .064), c.y, b.z - .043}, {.128, d.y, .086},
           coping);
    m.trim({c.x, c.y + side * (d.y * .5 - .064), b.z - .043},
           {d.x - .265, .128, .086}, coping);
  }
  m.trim({c.x, c.y, b.z - .094}, {d.x - .242, d.y - .242, .053},
         {{.094, .051, .032}, Finish::Stone, .98f});
  auto soil = b.z - .072;
  double rootX = c.x;
  if (tree) {
    auto radius = std::min({.97, d.x * .49, d.y * .5 + .285});
    rootX = c.x + std::clamp((sample(key, 32) - .5) * .56, -d.x * .5 + radius,
                             d.x * .5 - radius);
    smallTree(m, {rootX, c.y, soil}, radius, key, growth);
  }
  int stems = std::min(11, int(d.x / .285));
  double step = (d.x - .52) / stems;
  for (int i = 0; i < stems; ++i) {
    auto id = derive(key, 987, i);
    double x = a.x + .26 + (i + .5) * step;
    for (int row : {-1, 1}) {
      auto seed = derive(id, 988, row > 0);
      double y = c.y + row * (d.y * .5 - .302) + .076 * (sample(seed, 2) - .5);
      if (tree && std::abs(x - rootX) < .16 && std::abs(y - c.y) < .159)
        continue;
      auto size = (row > 0 ? 1.14 : .83) * (.76 + .408 * sample(seed, 9));
      tuft(m, {x + .095 * (sample(seed, 4) - .5), y, soil}, seed, growth, size,
           sample(seed, 53) > .27);
    }
    if (tree && !(i % 2) && std::abs(x - rootX) > .26)
      shrub(m, {x, c.y + .087 * (sample(id, 4) - .5), soil}, id, growth);
  }
}
} // namespace

Fitout garden(const Plan &p, const Building &b, const Parcel &parcel,
              const Grid &grid, double kelvin, double wetness) {
  if (p.building != b.id || parcel.id != b.parcel || p.doors.empty() ||
      parcel.boundary.size() < 3 || b.footprint.size() != 4 ||
      !std::isfinite(kelvin) || !std::isfinite(wetness))
    throw std::invalid_argument("invalid garden site");
  auto local = [&](Point q) { return Point(p.local(Vec(q, 0.))); };
  auto access = local(parcel.access);
  Court court{p, grid, local(approachStart(parcel)), {}};
  for (auto q : parcel.boundary)
    court.lot.push_back(local(q));
  for (auto q : b.serviceBay) {
    court.bayLo = glm::min(court.bayLo, local(q));
    court.bayHi = glm::max(court.bayHi, local(q));
  }
  double toe = 0.;
  auto door = local(b.entrance);
  double clearLo = std::min({access.x, court.start.x, door.x}) - 1.19;
  double clearHi = std::max({access.x, court.start.x, door.x}) + 1.19;
  for (const auto &t : p.surfaces) {
    // Upper slab edges can round just below local y=0. Only exterior
    // treads end on or in front of the threshold.
    if (t.hi.y > 0.) continue;
    toe = std::min(toe, t.lo.y);
    // Industrial jambs and their treads extend beyond the pedestrian strip.
    // Keep the same side clearance as the original residential nosing.
    clearLo = std::min(clearLo, t.lo.x - .14);
    clearHi = std::max(clearHi, t.hi.x + .14);
  }
  Fitout out;
  Builder m{out.mesh};
  if (!(access.y < -1. && door.x > 1. && court.start.y < -.20))
    return out;
  // A typical two-bed frontage has 17k vertices. Reserve both buffers
  // once and release surplus capacity on constrained or unplantable sites.
  out.mesh.vertices.reserve(18000);
  out.mesh.indices.reserve(39600);
  pavers(m, court, door, toe);
  double depth = std::min(2.68, -access.y - .13);
  const auto facade = local(b.footprint[1]).x;
  auto key = derive(b.designKey(), 989);
  bool house = b.use == Use::House || b.use == Use::Apartment;
  bool timber = house && (b.style ? b.style->timber > .5 : bool(key & 8));
  bool haveTree = false;
  for (int i = 0; i < 2; ++i) {
    bool left = bool(i) ^ bool(key & 2);
    Point bounds = left ? Point(.12, clearLo) : Point(clearHi, facade - .12);
    auto span = court.interval(bounds, -depth, -.24);
    double width = span.y - span.x;
    if (width < .90 || depth < 1.4)
      continue;
    auto seed = derive(key, 990, left);
    auto length = std::min(width, 3.73);
    auto x0 = left ? span.y - length : span.x;
    auto tree = (!haveTree && length >= 2.0 && depth > 2.15);
    double size = tree ? std::min(1.36, depth - 1.2) : .84;
    double y = tree ? -depth * .535 : -.94;
    auto box = court.base({x0, y - size * .5}, {x0 + length, y + size * .5},
                          tree ? .325 : .359);
    if (!box)
      continue;
    auto growth =
        season(kelvin, wetness, court.sampleAt(Point(box->center())), seed);
    planter(m, *box, seed, tree, growth, timber);
    out.obstacles.push_back(*box);
    haveTree |= tree;
    if (tree || depth < 2.23)
      continue;
    double u = left ? x0 + length - .402 : x0 + .402;
    if (house) {
      auto post =
          court.base({u - .232, -depth + .04}, {u + .232, -depth + .394}, 1.16);
      if (post) {
        mailbox(m, *post, seed);
        out.obstacles.push_back(*post);
      }
    } else if (length > 1.90) {
      auto center = x0 + .5 * length;
      auto bench = court.base({center - .795, -depth},
                              {center + .795, -depth + .52}, .82);
      if (bench) {
        seat(m, *bench);
        out.obstacles.push_back(*bench);
      }
    }
  }
  seal(out.mesh);
  if (out.mesh.vertices.size() * 9 < out.mesh.vertices.capacity() * 8)
    out.mesh.vertices.shrink_to_fit();
  if (out.mesh.indices.size() * 9 < out.mesh.indices.capacity() * 8)
    out.mesh.indices.shrink_to_fit();
  return out;
}
} // namespace omg::city::home
