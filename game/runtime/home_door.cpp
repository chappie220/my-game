#include "game/runtime/home_joinery.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace omg::city::home {
namespace {
using namespace joinery;

Finish mouldingFinish(Finish base) {
  return base == Finish::Lacquer ? Finish::LacquerMoulding
                                 : Finish::WalnutMoulding;
}

// The short returns from a stile or rail into a recessed field see the
// opposite lip at grazing angles. Keep both broad faces and the exposed
// perimeter of the door in the original finish. Local X runs across stock.
enum class Rebate { Both, NegativeX, PositiveX };
void rebatedMember(const Maker &m, Vec center, Vec size, Paint p,
                   Rebate rebate = Rebate::Both) {
  auto first = m.start();
  m.box(center, size, p);
  auto across = glm::vec3(m.axes[0]);
  auto cut = finish(mouldingFinish(p.finish), p.roughness);
  for (auto i = first; i < m.start(); ++i) {
    auto &v = m.fit.mesh.vertices[i];
    float side = glm::dot(v.normal, across);
    if ((side < -.5f && rebate != Rebate::PositiveX) ||
        (side > .5f && rebate != Rebate::NegativeX))
      v.metalRough = cut;
  }
}

// Continuous mitred panel profiles. Each step is actual section geometry,
// including the narrow shadow line, concave cove and raised central field.
void panel(const Maker &m, const Joinery &j, double x0, double x1, double z0,
           double z1, double side) {
  auto ring = [&](double inset, double depth) {
    double y = side * (j.half + depth);
    std::array<Vec, 4> points{
        Vec{x0 + inset, y, z0 + inset}, Vec{x1 - inset, y, z0 + inset},
        Vec{x1 - inset, y, z1 - inset}, Vec{x0 + inset, y, z1 - inset}};
    if (side > 0.)
      std::reverse(points.begin(), points.end());
    return points;
  };
  // Lap the first moulding under the rails and stiles. A butt joint
  // creates sub-pixel holes where a short edge meets a long one.
  auto last = ring(-.0015, -.001);
  auto edge = [&](double inset, double depth, Paint p) {
    auto next = ring(inset, depth);
    p.finish = mouldingFinish(p.finish);
    for (unsigned i = 0; i < 4; ++i) {
      unsigned k = (i + 1) % 4;
      auto first = m.start();
      m.quad(last[i], last[k], next[k], next[i], p);
      // The strips are mitred. Their fibres run along the long edge.
      for (unsigned t = first; t < first + 4; ++t) {
        auto &v = m.fit.mesh.vertices[t];
        auto cross = glm::cross(v.normal, glm::vec3(v.tangent));
        v.tangent = {cross, -1.f};
        v.uv = {v.uv.y + float(inset) + .27f * float(i), v.uv.x};
      }
    }
    last = next;
  };
  auto wood = j.timber;
  edge(.003, -.003, tint(wood, .48f));
  edge(.009, -.003, tint(wood, .64f));
  edge(.014, .002, tint(wood, 1.24f));
  edge(.022, .002, wood);
  edge(.027, -.002, tint(wood, .83f));
  edge(.033, -.010, tint(wood, .67f));
  edge(.038, -.012, tint(wood, .38f));
  edge(.045, -.012, tint(wood, .71f));
  edge(.061, -.004, tint(wood, 1.10f));
  // Mirror the veneer on the two upper panels. Keep each face in the
  // leaf's reference frame so the grain moves with the wood.
  auto first = m.start();
  m.quad(last[0], last[1], last[2], last[3], tint(wood, .96f));
  for (unsigned i = 0; i < 4; ++i) {
    auto &v = m.fit.mesh.vertices[first + i];
    v.uv = {x1 <= 0. ? -last[i].x : last[i].x, last[i].z};
    if (x1 <= 0.)
      v.tangent = -v.tangent;
    // Reversing the face flips N x T, but the grain still runs upward.
    if (side > 0.)
      v.tangent.w = -v.tangent.w;
  }
}

void join(const Maker &m, const Joinery &j, bool six) {
  auto w = j.width, h = j.height, thickness = 2. * j.half;
  auto wood = j.timber;
  double stile = j.d.from ? .111 : .131;
  double a = w * .5 - stile, bottom = j.d.from ? .172 : .19;
  double lower = .934, upper = 1.105, top = h - .119;
  // The solid core behind the recessed panels seals the full rebate at
  // grazing angles. Keep 1.5 mm of clearance to the deepest cut on each face.
  m.box({0., 0., (bottom + top) * .5},
        {2. * a + .008, thickness - .027, top - bottom + .008},
        tint(wood, .54f));
  // Stiles span both faces. Rails run horizontally between the stiles.
  for (double s : {-1., 1.}) {
    auto start = m.start();
    rebatedMember(m, {s * (w - stile) * .5, 0., (h + .012) * .5},
                  {stile, thickness, h - .012},
                  tint(wood, s < 0 ? .99f : 1.02f),
                  s < 0 ? Rebate::PositiveX : Rebate::NegativeX);
    // The two stiles are separate cuts, unlike the matched veneer.
    if (s > 0.)
      for (auto n = start; n < m.start(); ++n)
        m.fit.mesh.vertices[n].uv.y += 2.41f;
  }
  auto rail = [&](double lo, double hi, Rebate rebate = Rebate::Both) {
    auto horizontal = m.at({0., 0., (lo + hi) * .5}, Z, -X);
    auto start = m.start();
    rebatedMember(horizontal, {}, {hi - lo, thickness, 2. * a},
                  tint(wood, .92f), rebate);
    for (auto n = start; n < m.start(); ++n)
      m.fit.mesh.vertices[n].uv.y += float(lo);
  };
  rail(.012, bottom, Rebate::PositiveX);
  rail(lower, upper);
  rail(top, h, Rebate::NegativeX);
  auto mullion = [&](double lo, double hi) {
    rebatedMember(m, {0., 0., (lo + hi) * .5}, {.079, thickness, hi - lo},
                  wood);
  };
  double cap = top - .32;
  if (!j.d.from) {
    if (six) {
      mullion(bottom, lower);
      mullion(upper, cap);
      rail(cap, cap + .079);
      mullion(cap + .079, top);
    } else
      mullion(upper, top);
  }
  for (double s : {-1., 1.}) {
    auto pair = [&](double lo, double hi) {
      panel(m, j, -a, -.0395, lo, hi, s);
      panel(m, j, .0395, a, lo, hi, s);
    };
    if (six) {
      pair(bottom, lower);
      pair(upper, cap);
      pair(cap + .079, top);
    } else {
      panel(m, j, -a, a, bottom, lower, s);
      if (j.d.from)
        panel(m, j, -a, a, upper, top, s);
      else
        pair(upper, top);
    }
    if (!j.d.from) {
      // A fine brass drip strip protects the foot of the entry.
      m.box({0., s * (j.half + .0015), .045}, {w - .027, .003, .019}, bronze);
      auto eye = m.at({0., s * j.half, Door::viewerHeight}, X, s * Y);
      eye.turn({}, {{.018, 0.}, {.018, .004}, {.012, .007}}, bronze, 16);
      eye.turn({0., 0., .007}, {{.009, 0.}, {.008, .003}}, graphite, 16);
    }
  }
}

// A flush plank leaf for newer houses. Chamfered edges and a
// full-height metal inlay allow one continuous solid stile under the lock.
void boards(const Maker &m, const Joinery &j, Id design) {
  double w = j.width, h = j.height;
  double edge = .5 * w, jamb = plankStile;
  auto wood = tint(j.timber, .82f);
  m.box({0., 0., (h + .012) * .5}, {w, 2. * j.half - .011, h - .012},
        tint(wood, .37f));
  for (double side : {-1., 1.}) {
    double y = side * (j.half - .00325);
    m.box({-edge + .5 * jamb, y, (h + .012) * .5}, {jamb, .0065, h - .012},
          wood);
    double strip = -edge + jamb + .012;
    m.box({strip, y, (h + .012) * .5}, {.009, .0065, h - .012}, bronze);
    double pitch = (h - .012) / plankCourses;
    for (unsigned i = 0; i < plankCourses; ++i) {
      auto z = .012 + pitch * (side > 0. ? i + 1 : i);
      auto block = m.at({edge, side * j.half, z}, Z * -side, -X);
      plank(block, pitch, .0055, w - boardStart, coursePaint(wood, design, i),
            double(i) * .79);
    }
    auto eye = m.at({0., side * j.half, Door::viewerHeight}, X, side * Y);
    eye.turn({}, {{.017, 0.}, {.016, .005}, {.011, .006}}, bronze, 16);
    eye.turn({0., 0., .006}, {{.009, 0.}, {.008, .002}}, graphite, 16);
    m.box({0., side * (j.half + .0015), .041}, {w - .028, .003, .015},
          graphite);
  }
}

// Paired escutcheons, square spindle, a short lever with a turned ferrule,
// and a mortise latch that retracts into the actual edge of the door.
void hardware(const Joinery &j, const Maker &m, const Maker &handles,
              const Maker &latch) {
  for (double s : {-1., 1.}) {
    Vec at{j.lock, j.half * s, 1.025};
    auto face = m.at(at, X, s * Y);
    auto lever = handles.at(at, X, s * Y);
    auto alloy = j.d.from ? bronze : bright;
    face.turn({}, {{.036, 0.}, {.036, .005}, {.033, .008}}, graphite, 20);
    face.turn({0., 0., .008}, {{.031, 0.}, {.030, .002}, {.027, .003}}, alloy,
              20);
    lever.turn({0., 0., .01},
               {{.021, 0.},
                {.021, .007},
                {.014, .011},
                {.014, .034},
                {.016, .038},
                {.015, .051},
                {.011, .055}},
               bronze, 16);
    double h = j.hand;
    auto grip = handles.at(at + .051 * s * Y, Y, h * X);
    grip.turn({}, {{.013, 0.}, {.014, .027}, {.0135, .032}}, alloy, 12);
    grip.turn({0., 0., .032}, {{.012, 0.}, {.013, .008}, {.011, .086}},
              j.d.from ? graphite : darkOak, 12, true, .89);
    grip.turn({0., 0., .118}, {{.012, 0.}, {.012, .008}, {.009, .011}}, alloy,
              12);
    // Independently seated cylinder below the working lever.
    auto cylinder = m.at(at - Z * .114, X, s * Y);
    cylinder.turn({}, {{.028, 0.}, {.028, .006}, {.024, .01}}, graphite, 16);
    cylinder.turn({0., 0., .01}, {{.017, 0.}, {.015, .003}}, bronze, 16);
    if (s < 0.) {
      cylinder.box({0., 0., .0135}, {.0034, .017, .002}, recess);
      cylinder.box({.0014, .004, .014}, {.005, .004, .002}, recess);
    } else if (j.d.from)
      cylinder.soft({0., 0., .018}, {.038, .010, .015}, .004, bright);
  }
  double s = -j.hand;
  m.box({s * (.5 * j.width + .0007), 0., 1.025}, {.0014, .03, .153}, graphite);
  auto bolt = latch.at({s * (.5 * j.width + .001), 0., 1.025});
  bolt.box({s * .004, 0., 0.}, {.016, .014, .024}, bronze);
  // Loose knuckles occupy the gaps between the fixed hinge sleeves.
  for (double z : {.233, 1.08, j.height - .212}) {
    m.box({j.axis - j.hand * .018, j.half + .0015, z}, {.036, .003, .096},
          bronze);
    m.turn({j.axis, j.pin, z}, {{.008, -.023}, {.008, .023}}, bright, 10);
  }
}

void privacyBolt(const Joinery &j, const Maker &m, const Maker &thumb,
                 const Maker &bolt) {
  auto h = j.d.cylinder().z - j.base.z;
  auto c = Vec{j.lock, j.half, h};
  auto knob = thumb.at(c, X, Y);
  knob.turn({0., 0., .013}, {{.013, 0.}, {.013, .008}, {.011, .010}}, bronze,
            20);
  knob.soft({0., 0., .026}, {.052, .017, .018}, .005, bright);
  knob.box({0., 0., .035}, {.032, .0038, .001}, graphite);
  double edge = -j.hand * .5 * j.width;
  m.box({edge - j.hand * .0006, 0., h}, {.0012, .030, .068}, graphite);
  bolt.box({edge + j.hand * .012, 0., h}, {.024, .016, .031}, bronze);
}
} // namespace

DoorLeaf buildDoor(const Door &d, Id design, Use use) {
  joinery::Joinery j(d, design);
  Fitout panel, handles, latch, glass, thumbturn, deadbolt;
  auto m = j.make(panel);
  if (!d.from && !d.hasViewer(use)) {
    glazedEntry(j, m, j.make(glass), use, design);
  } else if (!d.from && design % 3 == 2) {
    boards(m, j, design);
  } else {
    bool six = !d.from && design % 3 == 1;
    if (six)
      j.timber = sixPanelFinish(design);
    join(m, j, six);
  }
  // Cut successive doors from separate lengths of the same timber.
  auto shift = float((design >> 15) & 1023u) * .008f;
  for (auto &v : panel.mesh.vertices)
    if (v.metalRough.x == finish(Finish::Walnut, 1.f).x ||
        std::round(v.metalRough.x) == finish(Finish::BevelledWood, 1.f).x)
      v.uv.y += shift;
  hardware(j, m, j.make(handles), j.make(latch));
  if (!d.from)
    privacyBolt(j, m, j.make(thumbturn), j.make(deadbolt));
  for (auto *part : {&panel.mesh, &handles.mesh, &latch.mesh, &glass.mesh,
                     &thumbturn.mesh, &deadbolt.mesh}) {
    if (part->indices.empty())
      continue;
    part->finalize();
    part->vertices.shrink_to_fit();
    part->indices.shrink_to_fit();
  }
  return {std::move(panel.mesh),     std::move(handles.mesh),
          std::move(latch.mesh),     std::move(glass.mesh),
          std::move(thumbturn.mesh), std::move(deadbolt.mesh)};
}

DoorPose doorPose(const Door &d, double progress, double deadbolt,
                  double rattle) {
  if (!(progress >= 0. && progress <= 1. && deadbolt >= 0. && deadbolt <= 1. &&
        rattle >= 0. && rattle <= 1.) ||
      ((progress != 0. || d.from) && (deadbolt != 0. || rattle != 0.)))
    throw std::invalid_argument("invalid hinge progress");
  joinery::Joinery j(d, 0);
  auto about = [](Vec p, Vec axis, double angle) {
    auto rotation = glm::rotate(glm::dmat4{1.}, angle, axis);
    rotation[3] = glm::dvec4(p - glm::dmat3(rotation) * p, 1.);
    return rotation;
  };
  auto leaf = about(Vec(d.hinge, 0.), joinery::Z, d.angle(progress));
  double release = Door::depression(progress);
  auto lever =
      about(d.spindle(), j.v, j.hand * (.34 * release + .123 * rattle));
  auto latch = glm::translate(leaf, j.u * (.015 * j.hand * release));
  double secured = Door::ease(deadbolt);
  auto knob = about(d.cylinder(), j.v, std::numbers::pi * .5 * secured);
  auto bolt = glm::translate(leaf, j.u * (-.021 * j.hand * secured));
  return {leaf, leaf * lever, latch, leaf * knob, bolt};
}
} // namespace omg::city::home
