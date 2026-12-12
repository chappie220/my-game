#include "engine/settlement/metro/detail.hpp"
#include "engine/settlement/building_profile.hpp"
#include "engine/settlement/metro/farming.hpp"
#include "engine/settlement/metro/stages.hpp"
#include <algorithm>
#include <bitset>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <numeric>
#include <tuple>
#include <utility>

namespace omg::city::metro {
namespace {
using Clock = std::chrono::steady_clock;
Point blend(const Quad &q, double u, double v) {
  return glm::mix(glm::mix(q[0], q[1], u), glm::mix(q[3], q[2], u), v);
}
Point left(Point u) { return {-u.y, u.x}; }
double rand01(Id id, Id domain) {
  return double(derive(id, domain) >> 11) * 0x1p-53;
}
Quad patch(const Quad &q, double u0, double v0, double u1, double v1) {
  return {blend(q, u0, v0), blend(q, u1, v0), blend(q, u1, v1),
          blend(q, u0, v1)};
}

// Fractional insets on the two transversals. The smaller separation to the
// opposite side is a bound for the entire interpolated edge, including skew.
Quad interior(const Plan &p, const Block &b) {
  auto q = p.outline(b);
  std::array<double, 4> offset;
  for (unsigned j = 0; j < 4; ++j) {
    auto a = q[j], v = left(glm::normalize(q[(j + 1) % 4] - a));
    double separation = std::min(glm::dot(v, q[(j + 2) % 4] - a),
                                 glm::dot(v, q[(j + 3) % 4] - a));
    if (!(separation > 35.))
      throw std::logic_error("degenerate metropolitan block");
    offset[j] = (b.halfWidth[j] + 1.2) / separation;
  }
  return patch(q, offset[3], offset[0], 1. - offset[1], 1. - offset[2]);
}
void validateBase(const Plan &p, const Changes &edits) {
  if ((edits.base && edits.base != p.id) ||
      (!edits.base && !edits.parcels.empty()))
    throw std::invalid_argument("metropolitan edits belong to another plan");
}

// Reserve one byte from the block hash as a cheap rejection test. Even a
// matching prefix still requires the complete, surveyed parcel key below.
constexpr unsigned surveyBits = 64 - parcelPrefixBits;
constexpr Id surveyMask = (Id{1} << surveyBits) - 1;
constexpr unsigned prefix(Id id) { return unsigned(id >> surveyBits); }

struct Plot {
  Id seed;
  unsigned block, side;
  Quad q;

  // The same street slot can move when a plan grows, changes scale, widens
  // a road or repartitions a row. Bind edits to all four surveyed corners in
  // planet coordinates (millimetres), independent of page and raster indices.
  Id parcel(const Plan &p) const {
    Id key = seed;
    for (auto corner : q) {
      auto v = p.frame.planet({corner, 0.});
      for (double x : {v.x, v.y, v.z})
        key = derive(key, parcelCornerDomain,
                     Id(std::llround(x * parcelUnitsPerMetre)));
    }
    return (p.blocks[block].id & ~surveyMask) | (key & surveyMask);
  }
};
struct Address {
  Id seed;
  unsigned side, slot, count;
  Plot split(const Quad &q, unsigned block) const {
    Quad front{q[side], q[(side + 1) % 4], q[(side + 2) % 4],
               q[(side + 3) % 4]};
    return {
        seed, block, side,
        patch(front, double(slot) / count, 0., double(slot + 1) / count, .5)};
  }
};
template <class Emit> void addresses(const Block &b, Emit emit) {
  if (b.space != Space::None)
    return;
  for (unsigned row = 0; row < 2; ++row) {
    auto side = b.axis + row * 2;
    auto count = b.lots[row];
    for (unsigned j = 0; j < count; ++j)
      emit(Address{derive(b.id, 968, side * 16 + j), side, j, count});
  }
}
template <class Emit> void parcels(const Plan &p, unsigned k, Emit emit) {
  auto &b = p.blocks[k];
  if (b.space != Space::None)
    return;
  auto q = interior(p, b);
  addresses(b, [&](Address address) { emit(address.split(q, k)); });
}
struct Mass {
  Quad shape;
  double width, depth, height, apron;
  Use use;
  Roof roof;
  unsigned floors;
};
Use activity(const Block &b, Function role, Id id, const Fabric &f) {
  switch (b.use) {
  case Zone::Industrial:
    return Use::Factory;
  case Zone::Agricultural:
    return Use::House;
  case Zone::Public:
    return Use::Civic;
  case Zone::Commercial:
    return rand01(id, 993) < .19 - .13 * f.core ? Use::Shop : Use::Office;
  case Zone::Mixed:
    return id % 4 == 0 ? Use::Shop : Use::Apartment;
  case Zone::Residential:
    return rand01(id, 994) <
                       .77 * (1. - glm::smoothstep(.27, .55, b.density)) ||
                   role == Function::Village
               ? Use::House
               : Use::Apartment;
  }
  throw std::logic_error("unassigned building program");
}

// The same analytical envelope drives the planning ledger and each LOD.
// No persistent vertex arrays, floor meshes or per-lot heap storage here.
std::optional<Mass> mass(const Plan &p, const Plot &lot) {
  auto &b = p.blocks[lot.block];
  auto &c = p.cells[b.cell];
  auto role = p.districts[c.district].role;
  auto &f = p.fabric[c.fabric];
  auto use = activity(b, role, lot.seed, f);
  // Under pressure convert the better served house plots first. Village
  // housing, farmsteads and the market are independent of urban infill.
  double infill = c.urban() && role != Function::Village ? p.infill : 0.;
  if (infill > 0. && use == Use::House && b.use == Zone::Residential &&
      rand01(lot.seed, 997) < infill * (.72 + .28 * c.access))
    use = Use::Apartment;
  bool store = b.use == Zone::Agricultural && lot.side >= 2;
  if (store)
    use = Use::Factory;
  bool village = p.scale == Scale::Village || role == Function::Village;
  if (village && b.use == Zone::Commercial)
    use = Use::Shop;
  double intensity = b.density;
  double step = rand01(lot.seed, 969);
  double market = std::clamp(
      double(p.place.residents) / p.budget.target / 12000., .35, 1.6);
  double jobs =
      std::clamp(double(p.place.jobs) / p.budget.target / 4900., .4, 1.6);
  double levels = 1., storey = 3.35, front = 3.5, depth = 25., gap = 2.;
  switch (use) {
  case Use::House:
    levels = 1. + step * 2.2;
    depth = 13. + 6. * step;
    front = 5. + step * 3.;
    gap = 3.6;
    break;
  case Use::Apartment:
    levels = 2. + market * (2. + intensity * intensity * (12. + 14. * step));
    levels += 4. * f.high;
    levels = std::lerp(levels, 3. + 4. * step, f.historic);
    levels = std::lerp(levels, 2. + 3. * step, f.low);
    levels *= 1. - .20 * f.waterfront;
    if (p.place.type >= SettlementType::Town)
      levels = 2. + step * 2.;
    depth = 17. + 9. * intensity + step * 4.;
    front = 4. + 2. * step;
    gap = 2.8 + intensity * 1.8;
    if (infill > 0.) {
      depth = std::lerp(depth, 34., infill);
      gap = std::lerp(gap, std::min(3., gap), infill);
    }
    break;
  case Use::Office:
    levels = 3. + jobs * intensity * intensity * (5. + 17. * step * step);
    // Large floor plates on accessible core lots support a small number of
    // much taller office towers. Keep the distribution continuous across CBD
    // edges instead of handing every lot the same height bonus.
    if (p.budget.target > 5.) {
      double premium = std::pow(rand01(lot.seed, 970), 6.);
      double floorDemand =
          std::clamp(std::sqrt(double(p.place.jobs) / 3500000.), .35, 1.35);
      levels += f.core * glm::smoothstep(5., 50., p.budget.target) *
                    (3. + 5. * step) +
                f.skyline * (3. + premium * 79.) * floorDemand *
                    (.67 + .33 * c.access);
    }
    levels = std::lerp(levels, 3. + 4. * step, f.historic);
    depth = 26. + step * 9.;
    storey = 3.95;
    gap = 3.2;
    front = 3. + step * 4.;
    break;
  case Use::Shop:
    levels = 2. + intensity * 3.;
    depth = 21. + step * 8.;
    front = 2.;
    storey = 4.2;
    break;
  case Use::Factory:
    levels = store ? 1. : 1. + step * 1.45;
    storey = store ? 5. : 7.;
    front = 11.;
    gap = 5.;
    depth = store ? 18. + step * 12. : 52. + step * 17.;
    break;
  case Use::Civic:
    levels = 2. + (role == Function::Health ? 8. : 4.) * step;
    storey = 4.1;
    depth = 32. + step * 9.;
    front = 7.;
    gap = 4.5;
    break;
  }
  // Apply the citywide vacancy correction to actual floor plates. Retain
  // the skyline hierarchy by taking more floors off ordinary property.
  bool home = use == Use::House || use == Use::Apartment;
  double scale = store ? 1. : home ? p.housingScale : p.workplaceScale;
  double vertical = use == Use::Factory ? .32 : use == Use::House ? .5 : .78;
  vertical *= 1. - .31 * f.core;
  levels *= std::pow(scale, vertical);
  if (use == Use::Apartment || use == Use::Office)
    levels = 1. + (levels - 1.) * f.heightFactor;
  if (home)
    levels = std::lerp(levels, 1. + 1.7 * step, f.fringe * .64);
  if (use == Use::Office)
    levels = std::min(108., levels);
  if (village && (use == Use::Shop || use == Use::Civic))
    levels = std::min(2., levels);
  double horizontal = std::pow(std::min(scale, 1.), (1. - vertical) * .5);
  depth = std::max(8., depth * horizontal);
  // Approach the local caps before the first restricted parcel.
  levels = std::lerp(levels, std::min(levels, 6.),
                     glm::smoothstep(.025, .052, c.slope));
  levels =
      std::lerp(levels, std::min(levels, 14.),
                c.waterfront ? 1. : glm::smoothstep(.01, .5, f.waterfront));
  if (home || use == Use::Office) {
    // Bring residential streets down to the scale of the freight yards.
    // Retain a few taller commercial buildings at the edge of the estate.
    double edge = glm::smoothstep(.015, .53, f.freight);
    levels = std::lerp(levels, std::min(levels, home ? 5. : 8.), edge);
  }
  auto &q = lot.q;
  auto origin = q[0];
  auto u = glm::normalize(q[1] - origin), v = left(u);
  double span = glm::distance(q[1], origin);
  auto a = q[3] - origin, z = q[2] - q[1];
  double h0 = glm::dot(a, v), h1 = glm::dot(z, v);
  double back = std::min({front + depth, h0 - 2.2, h1 - 2.2});
  // Clip a rectangular floor plate against both oblique parcel boundaries.
  // Reduce depth first on acute corners to preserve a street entrance.
  double lo = 0., hi = 0.;
  for (;;) {
    double dx0 = glm::dot(a, u) / h0, dx1 = glm::dot(z, u) / h1;
    lo = std::max({0., front * dx0, back * dx0}) + gap * std::hypot(1., dx0);
    hi = span + std::min({0., front * dx1, back * dx1}) -
         gap * std::hypot(1., dx1);
    if (hi - lo >= 7. || back - front <= 8.)
      break;
    back = std::max(front + 8., back - 3.);
  }
  if (!(hi - lo >= 5. && back - front >= 5.))
    return {};
  // Compact sites can take up spare frontage inside the side setbacks
  // without growing into neighboring lots or lifting the height limit.
  double fill = .83 + .16 * rand01(lot.seed, 971);
  if (use == Use::Apartment)
    fill = std::lerp(fill, 1., glm::smoothstep(1.5, 4., p.housingScale));
  double width = (hi - lo) * fill;
  if (use == Use::House)
    width = std::min(width, 14. + 10. * step);
  if (store)
    width = std::min(width, 18. + 15. * step);
  width = std::max(width * horizontal, 5.);
  double shift = lo + (hi - lo - width) * rand01(lot.seed, 972);
  double shortSide = std::min(width, back - front);
  // A slim lot cannot take the same tower as an entire commercial podium.
  double slenderness = 4. + 3.35 * rand01(lot.seed, 995) + f.skyline;
  levels = std::min(
      levels, 5. + glm::smoothstep(12., 21., shortSide) *
                       std::max(0., shortSide * slenderness / storey - 5.));
  auto floors = std::max(1u, unsigned(std::round(levels)));
  Roof roof = store               ? Roof::Gable
              : use == Use::House ? (lot.seed % 2 ? Roof::Gable : Roof::Hip)
                                  : Roof::Flat;
  double height = floors * storey + (roof != Roof::Flat ? 4.4
                                     : floors >= 12     ? 2.8
                                     : floors >= 5      ? 1.6
                                                        : .95);
  auto base = origin + u * shift + v * front;
  Quad outline{base, base + u * width, base + u * width + v * (back - front),
               base + v * (back - front)};
  return Mass{outline, width, back - front, height, front, use, roof, floors};
}

void account(Totals &t, const Mass &m, Function role, Zone zone, Id seed,
             const Architecture &style) {
  double surface = m.width * m.depth;
  ++t.buildings;
  t.footprint += surface;
  // Allow for setbacks, then deduct cores and circulation. These are
  // planning capacities, not surveyed net lettable or habitable areas.
  BuildingProfile profile(derive(seed, 210), m.floors, m.roof, m.use, m.width,
                          m.depth, m.shape[3].y > m.shape[0].y,
                          style.courtyard);
  double floor = profile.floorArea(m.width, m.depth);
  t.floors += floor;
  double usable = floor * (m.floors < 5 ? .82 : .67);
  auto &jobs = t.capacity.jobs;
  switch (m.use) {
  case Use::Apartment:
  case Use::House:
    t.capacity.residents += Id(usable / 32.);
    break;
  case Use::Office:
  case Use::Shop:
    jobs[unsigned(Sector::Commercial)] +=
        Id(usable / (m.use == Use::Shop ? 35. : 24.));
    break;
  case Use::Factory:
    // Collection and storage of produce count towards logistics. Workers
    // cultivating the fields are counted from the actual planted area.
    if (zone == Zone::Agricultural)
      jobs[unsigned(Sector::Transport)] += Id(usable / 180.);
    else
      jobs[unsigned(role == Function::Logistics ? Sector::Transport
                                                : Sector::Industrial)] +=
          Id(usable / 58.);
    break;
  case Use::Civic:
    ++t.services;
    jobs[unsigned(role == Function::Transit ? Sector::Transport
                                            : Sector::PublicService)] +=
        Id(usable / 35.);
    break;
  }
}

glm::vec3 color(const Fabric &f, Use use, Id id) {
  using V = glm::vec3;
  constexpr std::array palette{
      V{.76, .68, .55}, V{.49, .53, .51}, V{.64, .48, .35}, V{.65, .65, .61},
      V{.42, .47, .42}, V{.72, .54, .43}, V{.82, .79, .7}};
  V value = palette[id % palette.size()];
  if (use == Use::Office)
    value = glm::mix(value, V{.18, .32, .41}, .52f);
  if (use == Use::Factory)
    value = glm::mix(value, V{.26, .36, .42}, .48f);
  value = glm::mix(value, V{.66, .47, .328}, float(.42 * f.historic));
  value = glm::mix(value, V{.48, .57, .635}, float(.35 * f.core));
  return value * float(.73 + .33 * f.architecture.lightness);
}

Lot materialize(const Plan &p, const Plot &plot, Id parcel, const Mass &m) {
  auto &b = p.blocks[plot.block];
  auto &c = p.cells[b.cell];
  auto u = glm::normalize(m.shape[1] - m.shape[0]);
  auto entrance = (m.shape[0] + m.shape[1]) * .5;
  double high = -1.e9, low = 1.e9;
  for (auto q : m.shape) {
    auto z = ground(c, q);
    high = std::max(high, z);
    low = std::min(low, z);
  }
  Building model{derive(parcel, 210),
                 parcel,
                 m.use,
                 Polygon(m.shape.begin(), m.shape.end()),
                 entrance,
                 high + .14,
                 m.height,
                 std::atan2(u.y, u.x),
                 high - low + (m.floors >= 8 ? 3.1 : .7),
                 m.floors,
                 m.roof,
                 color(p.fabric[c.fabric], m.use, plot.seed),
                 0,
                 m.apron};
  model.designSeed = derive(plot.seed, 210);
  model.style = p.fabric[c.fabric].architecture;
  auto frontage = b.frontage[plot.side];
  Point access;
  double nearest = 1.e20;
  for (auto j : {frontage, b.otherFrontage[plot.side]}) {
    if (j == none)
      continue;
    auto &s = p.streets[j];
    auto a = p.nodes[s.a].point, d = p.nodes[s.b].point - a;
    auto q =
        a + d * std::clamp(glm::dot(entrance - a, d) / glm::dot(d, d), 0., 1.);
    auto distance = glm::distance(q, entrance);
    if (distance < nearest) {
      access = q;
      frontage = j;
      nearest = distance;
    }
  }
  if (m.use == Use::Factory) {
    auto base = m.shape[0] - left(u) * 9.;
    double w = std::min(16., m.width);
    model.serviceBay = {base, base + u * w, base + u * w + left(u) * 6.,
                        base + left(u) * 6.};
  }
  return {parcel, plot.block, frontage, plot.q, access, std::move(model)};
}
} // namespace

Point coordinates(const Neighborhood &c, Point point) {
  // Invert the same bilinear patch used by the street lattice.
  auto &q = c.corners;
  auto a = q[1] - q[0], b = q[3] - q[0], cross = q[2] - q[1] - q[3] + q[0];
  Point t{.5, .5};
  for (int k = 0; k < 3; ++k) {
    auto delta = q[0] + t.x * a + t.y * b + t.x * t.y * cross - point;
    t -= glm::inverse(glm::dmat2(a + t.y * cross, b + t.x * cross)) * delta;
  }
  return t;
}
double ground(const Neighborhood &c, Point point) {
  auto t = coordinates(c, point);
  auto &h = c.heights;
  return std::lerp(std::lerp(h[0], h[1], t.x), std::lerp(h[3], h[2], t.x), t.y);
}

// A sidewalk on a shared edge must sample the same side of the terrain crease
// regardless of which street or page requested that corner.
double pavement(const Plan &p, unsigned cell, Point pos) {
  for (unsigned step = 0; step < 2; ++step) {
    auto &q = p.cells[cell].corners;
    unsigned next = cell;
    for (unsigned j = 0; j < 4; ++j)
      if (auto edge = q[(j + 1) % 4] - q[j];
          glm::dot(Point{-edge.y, edge.x}, pos - q[j]) < -1.e-7) {
        next = p.neighbor(cell, j);
        break;
      }
    if (next == cell || next == none ||
        p.cells[next].pattern == Pattern::Outside)
      break;
    cell = next;
  }
  return ground(p.cells[cell], pos);
}

namespace {
struct SurveyedBlock {
  Totals totals{};
  double height{};
  std::array<StreetRow, 2> rows{};
  unsigned failed{none};
};

SurveyedBlock evaluate(const Plan &p, unsigned k, bool subdividing) {
  auto &b = p.blocks[k];
  auto &c = p.cells[b.cell];
  auto role = p.districts[c.district].role;
  SurveyedBlock trial;
  parcels(p, k, [&](Plot lot) {
    auto shape = mass(p, lot);
    // The street right of way and both skewed side setbacks can leave only
    // a narrow sliver. Assemble wider sites before calibrating vacancy.
    bool narrow =
        subdividing && shape && b.lots[lot.side / 2] > 1 &&
        (shape->use == Use::Apartment || shape->use == Use::Office) &&
        shape->width < std::lerp(9., 18., glm::smoothstep(.3, .9, b.density));
    if (!shape || narrow) {
      trial.failed = lot.side / 2;
      return;
    }
    account(trial.totals, *shape, role, b.use, lot.seed,
            p.fabric[c.fabric].architecture);
    trial.height += shape->height;
    auto &r = trial.rows[lot.side / 2];
    r.meanHeight += float(shape->height);
    r.peakHeight = std::max(r.peakHeight, float(shape->height));
    r.width += float(shape->width);
    r.footprint += float(shape->width * shape->depth);
    r.setback += float(shape->apron * shape->width);
    r.facade += color(p.fabric[c.fabric], shape->use, lot.seed);
  });
  return trial;
}

enum class Pass { Subdivide, Calibrate, AdjustHeights };
Capacity measure(Plan &p, Pass pass = Pass::Calibrate) {
  Capacity result;
  for (auto &c : p.cells) {
    if (!c.blockCount)
      continue;
    if (pass == Pass::AdjustHeights && p.fabric[c.fabric].heightFactor == 1.) {
      result += c.totals.capacity;
      continue;
    }
    auto space = c.totals.publicSpace;
    c.totals = {};
    c.totals.publicSpace = space;
    for (unsigned k = c.firstBlock; k < c.firstBlock + c.blockCount; ++k) {
      auto &b = p.blocks[k];
      for (;;) {
        auto trial = evaluate(p, k, pass == Pass::Subdivide);
        if (trial.failed == none) {
          auto &t = trial.totals;
          c.totals += t;
          b.buildings = unsigned(t.buildings);
          b.meanHeight = b.buildings ? trial.height / b.buildings : 0.;
          b.coverage = t.footprint / b.area;
          b.rows = trial.rows;
          if (b.buildings)
            for (unsigned side = 0; side < b.rows.size(); ++side) {
              auto &r = b.rows[side];
              r.meanHeight /= float(b.lots[side]);
              r.facade /= float(b.lots[side]);
              r.setback /= r.width;
            }
          break;
        }
        if (b.lots[trial.failed] <= 1)
          throw std::runtime_error(
              "no feasible frontage in metropolitan block");
        --b.lots[trial.failed];
      }
    }
    result += c.totals.capacity;
  }
  return result;
}

// On steep ground a height limit may bind before there are enough homes.
// Compare real floor plates on convertible sites. Never sacrifice a center,
// a public service, protected land, a freight site or a required job.
void rezone(Plan &p, const Capacity &supply) {
  if (p.scale < Scale::Town || supply.residents >= p.place.residents ||
      supply.employment() <= p.place.jobs)
    return;
  struct Offer {
    double cost;
    unsigned block;
    Id gain, loss;
  };
  std::vector<Offer> offers;
  for (unsigned i = 0; i < p.blocks.size(); ++i) {
    auto &b = p.blocks[i];
    if (b.use != Zone::Commercial && b.use != Zone::Mixed)
      continue;
    auto &c = p.cells[b.cell];
    auto &d = p.districts[c.district];
    if (!c.urban() || p.centers[d.center].cell == b.cell ||
        d.role == Function::Industry || d.role == Function::Logistics)
      continue;
    auto before = evaluate(p, i, false).totals.capacity;
    auto use = std::exchange(b.use, Zone::Residential);
    auto trial = evaluate(p, i, false);
    b.use = use;
    auto after = trial.totals.capacity;
    if (trial.failed != none || after.residents <= before.residents)
      continue;
    Id gain = after.residents - before.residents;
    double rank =
        (1. + p.fabric[c.fabric].retail + 2. * c.slope) / (1. + c.transit);
    offers.push_back({rank * (1. + before.employment()) / gain, i, gain,
                      before.employment()});
  }
  std::ranges::sort(offers, [&](auto &a, auto &b) {
    return std::tie(a.cost, p.blocks[a.block].id) <
           std::tie(b.cost, p.blocks[b.block].id);
  });
  Id occupants = supply.residents;
  Id spare = supply.employment() - p.place.jobs;
  for (auto &o : offers) {
    if (o.loss > spare)
      continue;
    p.blocks[o.block].use = Zone::Residential;
    occupants += o.gain;
    spare -= o.loss;
    if (occupants >= p.place.residents)
      break;
  }
  if (occupants > supply.residents)
    measure(p);
}
} // namespace

void balance(Plan &p) {
  auto start = Clock::now();
  // Calibrate with the measured mix of parcels. Retain room for vacancy and
  // relocations without assigning more residents than the upstream market.
  auto estimate = measure(p, Pass::Subdivide);
  auto factor = [](Id demand, Id capacity) {
    return std::clamp(1.23 * double(demand) / std::max(1., double(capacity)),
                      .10, 2.);
  };
  p.housingScale = factor(p.place.residents, estimate.residents);
  p.workplaceScale = factor(p.place.jobs, estimate.employment());
  auto supplied = measure(p);
  if (gradeHeights(p))
    supplied = measure(p, Pass::AdjustHeights);
  // After rounding floors and clipping sloped sites, allow taller buildings
  // on the remaining suitable city lots, within a bounded number of passes.
  for (unsigned pass = 0; pass < 3; ++pass) {
    auto homes = p.housingScale, work = p.workplaceScale;
    if (supplied.residents < p.place.residents)
      p.housingScale =
          std::min(4., homes * factor(p.place.residents, supplied.residents));
    if (supplied.employment() < p.place.jobs)
      p.workplaceScale =
          std::min(3., work * factor(p.place.jobs, supplied.employment()));
    if (homes == p.housingScale && work == p.workplaceScale)
      break;
    supplied = measure(p);
  }
  rezone(p, supplied);
  // Limited land and slope caps can bind simultaneously. Use remaining
  // depth inside existing plots, retaining both the front and rear setbacks.
  // Stop at the first mix whose measured envelopes can house the population.
  if (p.scale >= Scale::Town && supplied.residents < p.place.residents) {
    Id homes = 0;
    for (auto &c : p.cells)
      homes += c.totals.capacity.residents;
    while (homes < p.place.residents && p.infill < 1.) {
      p.infill += .25;
      homes = measure(p).residents;
    }
  }
  assignFarmJobs(p);
  Capacity all;
  for (auto &c : p.cells)
    all += c.totals.capacity;
  // Cumulative quotas give exact counts even for very small locations. The
  // visiting order is the signed geographic address, never the request order.
  auto quota = [](Id &supply, Id &demand, Id available) {
    if (!supply)
      return Id{};
    auto count = std::min(
        available,
        Id(std::round(static_cast<long double>(available) * demand / supply)));
    supply -= available;
    demand -= count;
    return count;
  };
  Id living = all.residents, employment = all.employment();
  Id residents = std::min(living, p.place.residents);
  Id jobs = std::min(employment, p.place.jobs);
  for (auto &c : p.cells) {
    if (!c.built())
      continue;
    auto &a = c.totals.assigned;
    a.residents = quota(living, residents, c.totals.capacity.residents);
    for (unsigned k = 0; k < a.jobs.size(); ++k)
      a.jobs[k] = quota(employment, jobs, c.totals.capacity.jobs[k]);
    p.districts[c.district].totals += c.totals;
    p.totals += c.totals;
  }
  p.ms.buildings =
      std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

Quad rowOutline(const Plan &p, const Block &b, unsigned row) {
  auto &r = b.rows.at(row);
  if (!b.lots[row] || !(r.width > 0))
    throw std::invalid_argument("empty metropolitan street row");
  auto q = interior(p, b);
  std::rotate(q.begin(), q.begin() + b.axis + 2 * row, q.end());
  auto edge = q[1] - q[0];
  auto normal = left(glm::normalize(edge));
  double depth = glm::dot(normal, (q[2] + q[3] - q[0] - q[1]) * .5);
  // Use the same inset lot coordinates as subdivision. The apron starts
  // beyond the sidewalk, and opposing rows cannot cross the block midpoint.
  double front = std::min(.4, r.setback / depth);
  double back = std::min(.5, front + r.footprint / (r.width * depth));
  double half = std::min(.5, .5 * r.width / glm::length(edge));
  return patch(q, .5 - half, front, .5 + half, back);
}

std::vector<Building> rowBuildings(const Plan &p, unsigned k, unsigned row) {
  auto &b = p.blocks.at(k);
  auto q = interior(p, b);
  std::vector<Building> result;
  result.reserve(b.lots.at(row));
  addresses(b, [&](Address address) {
    if (address.side / 2 != row)
      return;
    auto plot = address.split(q, k);
    result.push_back(
        materialize(p, plot, plot.parcel(p), mass(p, plot).value()).building);
  });
  return result;
}

Page generate(const Plan &p, unsigned i, const Changes &edits) {
  validateBase(p, edits);
  auto &c = p.cells.at(i);
  if (c.pattern == Pattern::Outside)
    throw std::out_of_range("outside metropolitan jurisdiction");
  Page page;
  page.id = c.id;
  page.cell = i;
  std::vector<Plot> plots;
  auto start = Clock::now();
  plots.reserve(c.totals.buildings);
  for (unsigned k = 0; k < c.blockCount; ++k)
    parcels(p, c.firstBlock + k, [&](Plot plot) { plots.push_back(plot); });
  if (c.pattern == Pattern::Farmland)
    for (auto &strip : farmLayout(p, c)) {
      auto &q = strip.boundary;
      double area = p.area(q);
      double demand =
          std::max(0., dailyWater(strip.crop) - p.agriculture.rainfall);
      page.fields.push_back({strip.id,
                             {q.begin(), q.end()},
                             strip.crop,
                             area,
                             strip.suitability,
                             demand * area,
                             strip.practice,
                             c.slope > .04,
                             c.id});
    }
  auto split = Clock::now();
  page.parcelMs =
      std::chrono::duration<double, std::milli>(split - start).count();
  page.lots.reserve(plots.size());
  for (auto &plot : plots) {
    auto parcel = plot.parcel(p);
    auto it = edits.parcels.find(parcel);
    if (it != edits.parcels.end()) {
      if (it->second.rgb > 0xffffff)
        throw std::invalid_argument("invalid metropolitan facade color");
      if (it->second.demolished)
        continue;
    }
    auto lot = materialize(p, plot, parcel, mass(p, plot).value());
    if (it != edits.parcels.end()) {
      auto rgb = it->second.rgb;
      lot.building.facade =
          glm::vec3(rgb >> 16, (rgb >> 8) & 255, rgb & 255) / 255.f;
    }
    page.lots.push_back(std::move(lot));
  }
  page.buildingMs =
      std::chrono::duration<double, std::milli>(Clock::now() - split).count();
  return page;
}

std::vector<unsigned> affectedBlocks(const Plan &p, const Changes &edits) {
  validateBase(p, edits);
  if (edits.parcels.empty())
    return {};

  // A revision may have changed the subdivision without changing Plan::id.
  // Scan all block prefixes, including those after the last match, so that
  // duplicate addresses remain detectable. Only subdivide candidates.
  std::bitset<1u << parcelPrefixBits> targets;
  std::map<Id, bool> matched;
  for (auto &[id, edit] : edits.parcels) {
    if (edit.rgb > 0xffffff)
      throw std::invalid_argument(
          std::format("invalid metropolitan facade color for parcel {}", id));
    targets.set(prefix(id));
    matched.emplace(id, false);
  }
  std::vector<unsigned> blocks;
  for (unsigned k = 0; k < p.blocks.size(); ++k) {
    if (!targets[prefix(p.blocks[k].id)])
      continue;
    parcels(p, k, [&](const Plot &plot) {
      auto parcel = plot.parcel(p);
      auto it = matched.find(parcel);
      if (it == matched.end())
        return;
      if (it->second)
        throw std::invalid_argument(
            std::format("duplicate metropolitan parcel {}", parcel));
      if (!mass(p, plot))
        throw std::invalid_argument(
            std::format("infeasible metropolitan parcel {}", parcel));
      it->second = true;
      if (blocks.empty() || blocks.back() != k)
        blocks.push_back(k);
    });
  }
  for (auto [id, found] : matched)
    if (!found)
      throw std::invalid_argument(
          std::format("metropolitan parcel {} missing in plan revision {}", id,
                      p.revision));
  return blocks;
}
} // namespace omg::city::metro
