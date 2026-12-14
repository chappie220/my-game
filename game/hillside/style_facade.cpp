#include "game/hillside/style_material.hpp"

namespace omg::hillside {
StylePack parseStyle(std::string_view name) {
  for (std::size_t i=0; i<design::library.size(); ++i)
    if (name == design::library[i].id)
      return static_cast<StylePack>(i);
  throw std::invalid_argument("unknown hillside style: " + std::string(name));
}
Surface surface(StylePack pack, std::string_view tag) {
  const auto p = design::paint(pack, tag);
  return {p.color, city::home::finish(p.finish, p.roughness)};
}

namespace design {
namespace {
void roof(const Maker &m, const Palette &p, double width, double depth) {
  // A pair of continuous folded steel sheets above the insulated top slab.
  // Slope the ridge across the shorter span, with a projecting eave at each end.
  constexpr double pitch = .44;
  const double rise = pitch*(width+.27);
  for (double sign : {-1.,1.}) {
    const Vec side = X*sign;
    const Vec along = Y*sign;
    const Vec edge = side*(width+.37) + Z*(.08-.10*pitch);
    const Vec ridge = Z*(.08+rise);
    const Vec normal = glm::normalize(side*pitch + Z);
    const auto panel = m.at((edge+ridge)*.5,glm::normalize(edge-ridge),normal);
    const double slant = glm::distance(edge,ridge);
    panel.box({}, {slant, depth*2+.82,.102},p.roof);
    panel.box(Z*(-.065), {slant,depth*2+.81,.028},p.wood);
    // Standing seam returns run along the fall line and meet the ridge cap.
    for (double v = -depth-.35; v < depth+.38; v+=.39)
      panel.box({0,v,.064},{slant,.016,.026},p.roof);
    panel.box({slant*.5,0,-.032},{.026,depth*2+.85,.176},p.frame);
    for (double end : {-1.,1.})
      panel.box({0,end*(depth+.43),-.036},{slant+.024,.046,.174},p.wood);
    // Horizontal cedar weatherboards across both gable ends. Use the
    // exact roof angle for each sawn end; no rectangular stair-stepping.
    const Vec alongWall = -sign*X;
    const auto end = m.at(along*depth,alongWall);
    const double high = rise+.08;
    for (double z=0.;z<high-1e-5;z+=.18) {
      const double top = std::min(high,z+.18);
      const double lo = std::min(width,(high-z)/pitch);
      const double hi = std::min(width,(high-top)/pitch);
      // +Y local points inward for +X local. Face toward the eaves.
      end.quad({-lo,0,z},{lo,0,z},{hi,0,top},{-hi,0,top},p.wall);
      if (hi>.03) end.box({0,-.008,top},{hi*2,.016,.012},p.wood);
    }
  }
  m.box({0,0,.16+rise},{.192,depth*2+.91,.096},p.roof);
}

void shutter(const Maker &m, const Palette &p, double w, double h) {
  // Open coastal louvres at each jamb. Feather the slats; no part crosses
  // the clear glazed region or extends below the sill into a sliding track.
  for (double sign : {-1., 1.}) {
    const auto panel = m.at(X * (w+.142)*sign);
    for (double end : {-1.,1.}) {
      panel.box({end*.092,0,0},{.026,.037,2*h},p.frame);
      panel.box({0,0,end*(h-.025)},{.158,.04,.05},p.frame);
    }
    for (double z=-h+.083;z<h-.068;z+=.078)
      panel.tilted({0,0,z},-.48).box({}, {.158,.022,.079},p.frame);
  }
}

void detail(const SceneData &s, const Maker &m, StylePack pack) {
  const auto &p = palette(pack);
  const auto core = s.upperOuterCenter;
  const auto upper = s.upperOuterHalf;
  const auto base = s.lowerOuterHalf;
  double peak = 0;
  for (const auto &b : s.shell) {
    if (b.material=="roof" || b.material=="trim")
      peak=std::max(peak,b.center.z+b.half.z);
    if (b.material!="extwall" && b.material!="glazing") continue;
    const bool first = b.center.z<3.05;
    const auto half = first ? base : upper;
    const auto midpoint = first ? Point{} : core;
    const Vec at{b.center.x,b.center.y,b.center.z};
    const bool axisX = std::abs(std::abs(b.center.y-midpoint.y) - half.y + .1) < 1e-6;
    const double w = axisX ? b.half.x : b.half.y;
    const double h = b.half.z;
    const auto out = axisX ? (at.y>midpoint.y ? Y:-Y) : (at.x>midpoint.x ? X:-X);
    const auto section = m.at(at+out*.1,glm::cross(Z,out));
    if (b.material=="glazing") {
      // Core geometry contains two panes per frame. Use only the pane
      // on the positive local X side and rebuild its whole clear width.
      const auto adjacent = at - (2*w+.026)*glm::cross(Z,out);
      const auto pair = std::ranges::find_if(s.shell,[&](const Box &q){
        return q.material=="glazing" &&
               glm::length(adjacent-Vec{q.center.x,q.center.y,q.center.z})<1e-5;
      });
      if (pair==s.shell.end()) continue;
      const auto window = section.at(X*(-w-.013));
      const double hw = w*2+.013;
      const bool track = !first && std::ranges::any_of(s.portals,[&](const auto &g){
        if (g.kind!=DoorKind::Terrace) return false;
        const Vec d = window.origin-Vec{g.center.x,g.center.y,g.center.z};
        return std::abs(glm::dot(d,out))<.12 &&
          std::abs(glm::dot(d,glm::cross(Z,out))) < hw + 1.6*g.width + .26;
      });
      if (track) continue;
      window.box({0,-.049,-h-.03},{2*hw+.17,.075,.06},
                 pack==StylePack::RuralCabin ? p.wood : p.frame);
      if (pack==StylePack::CoastalVilla)
        shutter(window.at({0,-.04,0}),p,hw,h);
      else
        window.box({0,-.055,h+.043},{2*hw+.172,.088,.069},p.frame);
    } else if (pack==StylePack::RuralCabin) {
      // Align the board courses across every sliced wall segment.
      double lo = at.z - h;
      const double top = at.z + h;
      while (lo < top-1e-6) {
        double hi = std::min(top, (std::floor((lo+1e-6)/.21)+1)*.21);
        if (hi-lo>.008) {
          Paint timber = p.wall;
          timber.color *= float(.84+.135*std::cos(48.*hi));
          section.box({0,-.009,(lo+hi)*.5-at.z},{w*2,.018,hi-lo-.006},timber);
        }
        lo = hi;
      }
    } else if (pack==StylePack::UrbanModern) {
      const bool pier = w<.78 && h>.15;
      if ((first && h<.42) || pier)
        section.box({0,-.008,0},{w*2,.016,2*h},p.wood);
    }
  }
  if (pack==StylePack::RuralCabin)
    roof(m.at({core.x,core.y,peak}),p,upper.x,upper.y);
  // Thin capping course, warm under-eave liner and visible separation joint.
  for (double end : {-1.,1.}) {
    const auto cap = pack==StylePack::UrbanModern ? p.wood : p.frame;
    m.box({core.x,core.y+end*(upper.y+.215),peak-.119},
          {2*upper.x+.46,.03,.16},cap);
    m.box({core.x+end*(upper.x+.215),core.y,peak-.119},
          {.03,2*upper.y+.4,.16},cap);
    m.box({0,end*(base.y+.024),2.928},{2*base.x+.096,.048,.14},cap);
    m.box({end*(base.x+.024),0,2.928},{.048,2*base.y,.14},cap);
  }
}
} // namespace
} // namespace design

Mesh facadeMesh(StylePack pack, const SceneData &scene) {
  city::home::Fitout fit;
  design::detail(scene, design::Maker{fit}, pack);
  fit.mesh.finalize();
  return std::move(fit.mesh);
}
} // namespace omg::hillside
