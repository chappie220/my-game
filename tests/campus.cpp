#include "game/industrial/commute.hpp"
#include <future>
#include <iostream>
#include <set>
#include <unistd.h>
namespace {
using namespace omg;
using namespace architecture;
using namespace industry;
#define REQUIRE(x)                                                             \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " line " +                    \
                               std::to_string(__LINE__));                      \
  } while (false)
struct Study {
  city::Snapshot snap = manufacturing(1);
  Site selected = select(snap);
  Campus make(Id seed) const {
    auto result = generateCampus(snap, selected, seed);
    if (!result)
      throw std::runtime_error("campus unbuilt reason " +
                               std::to_string(int(result.error())));
    return std::move(*result);
  }
};
bool overlap(Point delta, Point extent) {
  return std::abs(delta.x) < extent.x && std::abs(delta.y) < extent.y;
}
void validate(const Campus &c) {
  REQUIRE(c.halls.size() == 8);
  std::set<Id> ids;
  std::set<std::vector<Machine>> silhouettes;
  for (auto &h : c.halls) {
    REQUIRE(h.height > 5 && h.width > 10 && h.frame.spans >= 3 &&
            h.frame.plinth > 0);
    REQUIRE(h.building.id == h.plan.building &&
            h.envelope.building == h.plan.building);
    REQUIRE(h.envelope.footprint == h.building.footprint &&
            h.envelope.floors.size() == h.building.floors);
    REQUIRE(!h.plan.doors.empty() &&
            h.plan.levels.size() == h.building.floors && h.plan.powered);
    REQUIRE(h.services.ductHeight < h.height && h.services.circuits > 0);
    REQUIRE(ids.insert(h.building.id).second);
    auto center = h.yard({0, h.depth * .5});
    for (auto &other : c.halls)
      if (&h != &other) {
        Point ds = center - other.yard({0, other.depth * .5});
        REQUIRE(!overlap(ds, {(h.width + other.width) * .5 + .85,
                              (h.depth + other.depth) * .5 + .85}));
      }
    std::vector<Machine> signature;
    for (auto &u : h.units) {
      auto spec = specification(u.type);
      REQUIRE(spec.size.z < h.services.ductHeight);
      REQUIRE(std::abs(u.at.x) + spec.size.x * .5 + spec.service <=
              h.width * .5);
      REQUIRE(u.at.y - spec.size.y * .5 > spec.service);
      REQUIRE(u.at.y + spec.size.y * .5 + spec.service < h.depth);
      signature.push_back(u.type);
      for (auto &v : h.units)
        if (&u != &v) {
          auto vs = specification(v.type);
          REQUIRE(
              !overlap(u.at - v.at, Point(spec.size + vs.size) * .5 +
                                        std::max(spec.service, vs.service)));
        }
    }
    REQUIRE(silhouettes.insert(signature).second);
    auto path = c.path(h.program);
    for (size_t i = 1; i < path.size(); i++) {
      int count = int(std::ceil(glm::distance(path[i], path[i - 1]) / .077));
      for (int j = 0; j <= count; j++) {
        Point p = glm::mix(path[i - 1], path[i], double(j) / count);
        if (!c.clear(p))
          throw std::runtime_error(
              "blocked walk " + std::to_string(int(h.program)) +
              " x=" + std::to_string(p.x) + " y=" + std::to_string(p.y));
        REQUIRE(c.paved(p) || p.y < -3);
      }
    }
  }
  REQUIRE(!c.greenBuffer.empty());
  for (auto p : c.greenBuffer) {
    REQUIRE(!c.paved(p));
    for (auto &h : c.halls)
      REQUIRE(!overlap(h.local(p) - Point(0, h.depth * .5),
                       {h.width * .5 + 1., h.depth * .5 + 1.}));
  }
  auto route = c.truckRoute();
  for (size_t i = 1; i < route.size(); i++) {
    Point u = glm::normalize(route[i] - route[i - 1]), v{-u.y, u.x};
    for (double x : {-3., -1.5, 0., 1.5, 3.})
      for (double y : {-1.19, 1.19}) {
        auto p = route[i] + x * u + y * v;
        if (p.y < -3)
          continue;
        REQUIRE(c.paved(p));
        for (auto &h : c.halls)
          REQUIRE(!overlap(h.local(p) - Point(0, h.depth * .5),
                           {h.width * .5, h.depth * .5}));
        for (auto &unit : c.outdoor)
          REQUIRE(
              !overlap(unit.at - p, Point(specification(unit.type).size) * .5));
      }
  }
  REQUIRE(glm::distance(route.back(),
                        c.hall(Program::Warehouse).yard({7, -3.5})) < .001);
}
void generation() {
  Study study;
  auto campus = study.make(study.snap.site.layout.id);
  validate(campus);
  REQUIRE(campus.plant == study.selected.plant.id &&
          study.selected.plant.freight);
  auto site = study.selected;
  site.plant.operational = false;
  REQUIRE(generateCampus(study.snap, site, 9).error() ==
          Unbuilt::NotCommissioned);
  site = study.selected;
  site.plant.loading.clear();
  REQUIRE(generateCampus(study.snap, site, 9).error() ==
          Unbuilt::MissingFreight);
  site = study.selected;
  site.rooms[1].width = 8;
  REQUIRE(generateCampus(study.snap, site, 9).error() == Unbuilt::Footprint);
}
void seeds() {
  Study a, b;
  std::ranges::reverse(b.snap.buildings);
  std::ranges::reverse(b.snap.plants);
  std::ranges::reverse(b.snap.graph.edges);
  std::set<std::vector<double>> shapes;
  for (unsigned i = 0; i < 128; i++) {
    auto thread = std::async(std::launch::async, [&, i] { return b.make(i); });
    auto c = a.make(i);
    auto d = thread.get();
    validate(c);
    std::vector<double> signature;
    for (auto &h : c.halls) {
      auto &other = d.hall(h.program);
      REQUIRE(h.plan == other.plan && h.units == other.units &&
              h.palette == other.palette && h.profile == other.profile);
      signature.insert(signature.end(), {h.width, h.depth, h.height});
    }
    REQUIRE(shapes.insert(signature).second);
  }
  std::cout << "128/128 rebuilt, " << shapes.size()
            << " unique layouts, 1024 door routes, 128 truck sweeps verified\n";
}
void styles() {
  std::set<double> exposureLevels, spacing;
  for (int i = 0; i < 8; i++) {
    auto wear = exposure(Condition(i));
    REQUIRE(wear == exposure(Condition(i)));
    exposureLevels.insert(wear.oil);
  }
  for (int i = 0; i < 4; i++)
    spacing.insert(style(Region(i)).plantSpacing);
  REQUIRE(exposureLevels.size() == 8 && spacing.size() == 4);
}
void machines() {
  for (unsigned i = 0; i <= unsigned(Machine::Tote); i++) {
    auto spec = specification(Machine(i));
    REQUIRE(spec.service > 0 && glm::all(glm::greaterThan(spec.size, V(0))));
    REQUIRE(spec.inlet.x < 0 && spec.outlet.x > 0);
  }
  Study a;
  auto &p = a.selected.plant;
  auto l = Line::open(p);
  using enum Operation;
  REQUIRE(operation(l) == Idle);
  l.service.shutdown = true;
  REQUIRE(operation(l) == Stopped);
  l.service.shutdown = false;
  l.service.fault = true;
  REQUIRE(operation(l) == Fault);
  l.service.fault = false;
  l.act(Action::Claim, p);
  l.act(Action::Pause, p);
  REQUIRE(operation(l) == Maintenance);
  l.act(Action::Pause, p);
  l.service.power = 0;
  l.refresh(p);
  REQUIRE(operation(l) == Paused);
  l.service.power = p.power.served;
  l.stock.available = l.stock.initial = 0;
  l.refresh(p);
  REQUIRE(operation(l) == Starved);
  for (auto act : {Action::Deliver, Action::SelectPart, Action::Reserve,
                   Action::SelectFixture, Action::Clamp, Action::Run})
    REQUIRE(l.act(act, p) == Result::Changed);
  REQUIRE(operation(l) == Running);
}
void careers() {
  namespace fs = std::filesystem;
  auto dir =
      fs::temp_directory_path() / ("m2-walk-" + std::to_string(getpid()));
  REQUIRE(fs::create_directory(dir));
  auto path = dir / "city";
  industrial::Commute g(path);
  for (int i = 0; i < 8; i++)
    g.walkthrough(i);
  g.save();
  industrial::Commute resumed(path);
  REQUIRE(g.state() == resumed.state());
  auto &line = resumed.state().line;
  auto &j = line.jobs;
  auto &p = resumed.site.plant;
  REQUIRE(j.careers[2].qualified == 1 && j.careers[0].qualified == 1 &&
          j.ledger.wallet() == 25000);
  for (int i = 0; i < 3600 * 60; i++)
    line.step();
  REQUIRE(j.ledger.entries().size() == 2 && j.ledger.wallet() == 25000);
  auto act = [&](Action a) { REQUIRE(line.act(a, p) == Result::Changed); };
  using enum Action;
  for (int i = 1; i < 20; i++) {
    act(Ship);
    act(Deliver);
    act(Claim);
    act(SelectPart);
    act(Reserve);
    act(SelectFixture);
    act(Clamp);
    act(Run);
    for (int k = 0; k < 7200; k++)
      line.step();
    REQUIRE(!j.task.fasteners);
    for (int k = 0; k < 4; k++)
      act(Tighten);
    REQUIRE(line.act(Submit, p) == Result::Paid &&
            line.act(Submit, p) == Result::Duplicate);
  }
  REQUIRE(j.ledger.wallet() == 215000 && j.careers[0].level() == 1 &&
          j.careers[2].level() == 2 && j.careers[2].xp == 200);
  REQUIRE(j.switchTo(employment::Occupation::IndustrialRobotOperator));
  REQUIRE(j.offer(10000).base == 15000 && j.offer(10000).skill == 10000);
  resumed.save();
  REQUIRE(planet::loadWorld(path, {})->industrial->line.jobs == j);
  fs::remove_all(dir);
}
} // namespace
int main(int argc, char **argv) {
  REQUIRE(argc == 2);
  const std::map<std::string_view, void (*)()> cases{
      {"architecture.campus_generation", generation},
      {"architecture.invariants_128seeds", seeds},
      {"architecture.weathering_styles", styles},
      {"industry.equipment_library", machines},
      {"employment.multi_occupation", careers}};
  cases.at(argv[1])();
}
