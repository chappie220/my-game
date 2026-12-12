#pragma once

#include "engine/settlement/model.hpp"
#include <utility>

namespace omg::city {
struct Setback {
  double left, right, front, rear;
};

// A terrace is a fractional inset of the preceding level. Both the planning
// ledger and the facade builder traverse this same compact description.
struct BuildingProfile {
  static constexpr double wing =
      .33; // outside wall to courtyard, as a fraction
  Id seed;
  unsigned floors, shape;
  bool flat, narrow, south, court;

  BuildingProfile(Id id, unsigned count, Roof roof, Use use, double width,
                  double depth, bool facingSouth, double courtChance)
      : seed(derive(id, 211, count)), floors(count), shape(unsigned(seed % 4)),
        flat(roof == Roof::Flat), narrow(width < depth), south(facingSouth),
        court(flat && floors <= 4 &&
              (use == Use::Apartment || use == Use::House) && width >= 12. &&
              depth >= 12. &&
              double(derive(id, 966) >> 11) * 0x1p-53 < courtChance) {}

  unsigned endFloor(unsigned part) const {
    // Podium, recessed crown, stepped wing, twin terraces.
    if (!flat || part >= 2 || floors < 5)
      return floors;
    switch (shape) {
    case 0:
      return part == 0 ? 2 + unsigned((seed >> 4) % 2) : floors;
    case 1:
      return part == 0 ? floors - (floors + 3) / 4 : floors;
    case 2:
      return part == 0 ? (floors + 1) / 2 : floors;
    default:
      return part == 0 ? floors / 3 : (2 * floors + 1) / 3;
    }
  }
  Setback setback(unsigned part) const {
    double a = .05, b = .05, c = .05, d = .05;
    switch (shape) {
    case 0:
      a = b = .14;
      c = .13;
      d = .08;
      break;
    case 1:
      c = .25;
      a = b = .10;
      break;
    case 2:
      a = .34;
      c = .09;
      break;
    default:
      a = part ? .06 : .22;
      c = part ? .26 : .04;
      break;
    }
    if (narrow) {
      std::swap(a, c);
      std::swap(b, d);
    }
    if (seed & 128)
      std::swap(a, b);
    if (!south)
      std::swap(c, d);
    return {a, b, c, d};
  }

  // Gross floor area includes walls but not open sky above the court, roof
  // equipment, balconies or terraces. No floor polygons are allocated here.
  double floorArea(double width, double depth) const {
    double plate = width * depth;
    if (court)
      plate *= 1. - (1. - 2. * wing) * (1. - 2. * wing);
    double area = 0.;
    unsigned start = 0;
    for (unsigned part = 0; start < floors; ++part) {
      unsigned end = endFloor(part);
      area += (end - start) * plate;
      start = end;
      if (end < floors) {
        auto [left, right, front, rear] = setback(part);
        plate *= (1. - left - right) * (1. - front - rear);
      }
    }
    return area;
  }
};
} // namespace omg::city
