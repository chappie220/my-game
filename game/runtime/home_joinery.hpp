#pragma once

#include "engine/settlement/furnishing_shapes.hpp"
#include "game/runtime/home_door.hpp"

namespace omg::city::home::joinery {
using namespace craft;
constexpr Paint bronze{{.626, .362, .125}, Finish::Brushed, .245f};
constexpr Paint bright{{.82, .576, .25}, Finish::Brushed, .215f};
constexpr Paint graphite{{.043, .051, .049}, Finish::Steel, .38f};
constexpr Paint recess{{.016, .013, .009}, Finish::Plaster, .88f};
constexpr Paint darkOak{{.123, .049, .023}, Finish::Walnut, .39f};
constexpr Paint reveal{{.268, .115, .041}, Finish::Walnut, .45f};
constexpr Paint casing{{.722, .635, .495}, Finish::Plaster, .44f};

// +X crosses the closed opening, +Y enters the destination room. The
// frame is right handed for either wall of the hall and either hinge.
struct Joinery {
  const Door &d;
  Vec u, v, base;
  double hand, width, height, half, axis, lock, pin;
  Paint timber;

  Joinery(const Door &door, Id design) : d(door) {
    auto b = d.panel();
    if (!glm::all(glm::greaterThan(b.size(), Vec(0.))))
      throw std::invalid_argument("invalid door assembly");
    base = {Point(b.center()), d.closed.lo.z};
    u = !d.from ? X : d.hinge.x > base.x ? -Y : Y;
    v = glm::cross(Z, u);
    auto pivot = Vec(d.hinge, base.z) - base;
    axis = glm::dot(pivot, u);
    hand = axis > 0 ? 1. : -1.;
    height = b.hi.z - base.z;
    width = glm::dot(glm::abs(u), b.size());
    half = .5 * glm::dot(glm::abs(v), b.size());
    lock = glm::dot(d.spindle() - base, u);
    pin = glm::dot(pivot, v);
    constexpr Color walnut[] = {{.261, .078, .028},
                                {.174, .054, .026},
                                {.185, .074, .032},
                                {.258, .096, .037}};
    constexpr Color inside[] = {{.738, .685, .553},
                                {.658, .592, .473},
                                {.566, .625, .564},
                                {.75, .722, .64}};
    auto variation = (design >> 8) % 4;
    timber = !d.from ? Paint{walnut[variation], Finish::Walnut, .33f}
                     : Paint{inside[variation], Finish::Lacquer, .42f};
  }
  Maker make(Fitout &out) const { return {out, base, glm::dmat3{u, v, Z}}; }
};
inline Paint tint(Paint p, float scale) {
  p.color *= scale;
  return p;
}
// Front at local Y=0, stock behind it, fibres along +Z. Full and
// reduced meshes share the pitch and stain of every individual board.
constexpr unsigned plankCourses = 9;
constexpr double plankStile = .145, boardStart = plankStile + .024;
inline Paint coursePaint(Paint wood, Id design, unsigned index) {
  return tint(wood, .82f + .05f * float((design >> (3 * index)) & 7));
}
void plank(const Maker &, double pitch, double depth, double length, Paint,
           double cut);

// Share the entrance palette and rail positions between the articulated
// model and the reduced survey mesh.
struct GlazedOpening {
  Paint stock;
  double stile, low, top;
};
GlazedOpening glazedOpening(const Joinery &, Use, Id design);
Paint casingFinish(const Building &);
inline Paint sixPanelFinish(Id design) {
  constexpr Color paint[] = {
      {.029, .116, .091}, {.036, .076, .123}, {.216, .039, .028}};
  return {paint[(design >> 9) % 3], Finish::Lacquer, .36f};
}
// Replaces only the slab on a non-residential entrance. The spindle,
// hinges, knob and latch are mounted separately by buildDoor.
void glazedEntry(const Joinery &, const Maker &frame, const Maker &glass, Use,
                 Id design);
} // namespace omg::city::home::joinery
