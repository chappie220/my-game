#include "game/industrial/commute.hpp"
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <unistd.h>
using namespace omg;
using namespace underground;
using namespace geology;
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      throw std::runtime_error(std::string(#x) + " at " +                      \
                               std::to_string(__LINE__));                      \
  } while (false)
void deposits() {
  std::set<Resource> kinds;
  std::set<Id> seen;
  namespace fs = std::filesystem;
  auto dir =
      fs::temp_directory_path() / ("mineral-" + std::to_string(getpid()));
  CHECK(fs::create_directory(dir));
  industrial::Commute base({});
  unsigned count = 0;
  for (int i = 0; i < 128; i++) {
    planet::Definition d;
    d.seed = 74821 + i;
    Survey s{d, planet::Tangent::at(planet::geographic(.372, .9) * d.radius),
             1181};
    auto a = explore(s, {});
    auto b = explore(s, {});
    CHECK(a == b);
    CHECK(std::abs(s.at({}).karst - s.at({.01, 0, 0}).karst) < 1.e-4);
    CHECK(a.size() % 5 == 0);
    planet::WorldSave world;
    world.industrial = base.state();
    auto &deltas = world.industrial->mined;
    count += a.size();
    for (auto &o : a) {
      kinds.insert(o.type);
      CHECK(seen.insert(o.id).second);
      CHECK(o.richness(o.center) > 0 &&
            o.richness(o.center + o.extent() * 2.) == 0);
      CHECK(std::abs(o.richness(o.center) - o.richness(o.center + V(.001))) <
            .002);

      CHECK(o.extract(deltas, 1) && !o.extract(deltas, o.tonnes));
      CHECK(o.remaining(deltas) == o.tonnes - 1 &&
            o.status(deltas) == Status::Working);
    }
    auto path = dir / std::to_string(i);
    planet::saveWorld(path, d, world);
    auto restored = planet::loadWorld(path, d);
    CHECK(restored && restored->industrial->mined == deltas);
    for (auto &o : b)
      CHECK(o.remaining(restored->industrial->mined) == o.tonnes - 1);
  }
  fs::remove_all(dir);
  CHECK(kinds.size() == 17 && count < 128 * 17 * 5);
  std::cout << "128/128 seeds " << count << " deposits 17 resources\n";
}
void occupancy() {
  using enum Purpose;
  Reservation slab{1, 9, Foundation, {{0, 0, -5}, {4, 4, 0}}, 1., 7, {}, {}};
  Reservation tunnel{
      2,  9, Rail, {{-2, -2, -4}, {10, 10, -2}},
      .5, 5, {},   Reservation::Tube{{-1, -1, -3}, {9, 9, -3}, 1}};
  CHECK(conflict(slab, tunnel));
  Reservation corner{3, 9, Basement, {{0, 8, -4}, {1, 9, -2}}, 1., 7, {}, {}};
  CHECK(!conflict(corner, tunnel));
  Index ix;
  CHECK(ix.reserve(slab));
  CHECK(ix.reserve(tunnel).error() == Unbuilt::Occupied);
  std::array<V, 3> options{{{.5, .5, 0}, {0, 0, -7}, {18, 0, 0}}};
  auto resolved = ix.reserve(tunnel, options);
  CHECK(resolved && resolved->bounds.lo.z == -11);
  for (auto p : {Cave, Parking, Retail, Metro, Road, Mine, Laboratory, Utility,
                 Station, River}) {
    slab.id++;
    slab.id += 3;
    slab.purpose = p;
    slab.priority = 1;
    CHECK(!ix.reserve(slab));
  }
}
void caves() {
  industrial::Commute game({});
  for (int i = 0; i < 8; i++) {
    Passage c =
        i < 4 ? Passage{Kind(i), {}, .813, 3., -2.4} : game.field.routes[i - 4];
    std::clog << "testing form " << i << " phase " << c.phase << " span "
              << c.span << " table " << c.lake << "\n";
    Volume vol(c);
    CHECK(c.daylight(0) == 1 && c.daylight(14) == 0 &&
          c.density({0, 3, 1.7}) > 0);
    std::map<std::pair<unsigned, unsigned>, int> edges;
    for (auto &f : vol.mesh.faces)
      for (int k = 0; k < 3; k++)
        edges[std::minmax(f.v[k], f.v[(k + 1) % 3])]++;
    for (auto [edge, n] : edges)
      CHECK(n == 2);
    for (auto n : vol.normals)
      CHECK(std::abs(length(n) - 1.) < 1.e-6);
    auto chunks = Volume::chunks();
    std::ranges::reverse(chunks);
    sdf::Field field([&](sdf::Vec p) { return c.density({p.x, p.y, p.z}); });
    auto m = sdf::extract(field, Volume::grid(), chunks);
    CHECK(m.vertices.size() == vol.mesh.vertices.size());
    for (unsigned k = 0; k < m.vertices.size(); k++)
      CHECK(sdf::dot(m.vertices[k].p - vol.mesh.vertices[k].p,
                     m.vertices[k].p - vol.mesh.vertices[k].p) == 0);
    for (double y = 0; y < 31; y += .091)
      CHECK(vol.ground({0, y}));
    CHECK(!vol.ground({13, 15}));
    std::cout << "volume " << i << " vertices " << m.vertices.size()
              << " sealed edges " << edges.size() << '\n';
  }
}
void migration(const std::filesystem::path &dir) {
  // Reconstruct the seven older career layouts from a fresh on-foot V3 slot.
  industrial::Commute game(dir / "fresh");
  game.save();
  std::ifstream file(dir / "fresh");
  std::string data((std::istreambuf_iterator<char>(file)), {});
  auto at = data.find("industrial-city/8\n");
  CHECK(at != std::string::npos);
  auto start = data.find('\n', at) + 1;
  std::istringstream body(data.substr(start));
  std::vector<std::string> rows;
  for (std::string line; std::getline(body, line);)
    rows.push_back(line + "\n");
  // Shared motion + inventory + six axes + player + trade precede careers.
  CHECK(rows.size() ==
        54 + 4 * economy::goods + 5 + industry::Civilization::rowCount + 2);
  for (unsigned ver : {1u, 2u, 3u, 4u, 5u, 6u, 7u}) {
    std::string old =
        data.substr(0, at) + "industrial-city/" + std::to_string(ver) + "\n";
    for (unsigned i = 0; i < 19 + (ver == 7   ? 10u
                                   : ver == 6 ? 9u
                                   : ver == 5 ? 8u
                                   : ver == 4 ? 7u
                                   : ver == 3 ? 5u
                                              : ver + 1);
         i++)
      old += rows.at(i);
    old += rows.at(34) + rows.at(35);
    if (ver >= 2)
      old += rows.at(36) + rows.at(37);
    if (ver >= 3)
      old += rows.at(38) + rows.at(39);
    if (ver >= 4)
      for (size_t k = 40;
           k < rows.size() - industry::Civilization::rowCount - 2 -
                   (ver == 7   ? 2
                    : ver == 4 ? 16
                    : ver == 5 ? 11
                               : 7);
           k++)
        old += rows.at(k);
    old += rows.at(rows.size() - 2);
    std::uint64_t hash = 14695981039346656037ULL;
    for (unsigned char ch : old)
      hash = (hash ^ ch) * 1099511628211ULL;
    auto path = dir / std::to_string(ver);
    std::ofstream(path) << old << hash << '\n';
    auto world = planet::loadWorld(path, {});
    CHECK(world && *world->industrial == game.state());
    planet::saveWorld(path, {}, *world);
    CHECK(*planet::loadWorld(path, {})->industrial == game.state());
  }
}
void career() {
  namespace fs = std::filesystem;
  auto dir = fs::temp_directory_path() / ("drift-" + std::to_string(getpid()));
  CHECK(fs::create_directory(dir));
  auto slot = dir / "planet";
  industrial::Commute g(slot);
  for (unsigned i = 0; i < 8; i++)
    g.explore(i);
  g.save();
  industrial::Commute loaded(slot);
  auto &s = loaded.state();
  CHECK(g.state() == s);
  auto &j = s.line.jobs;
  CHECK(j.careers[3].qualified == 1 && j.careers[4].qualified == 1 &&
        j.careers[0].qualified == 0 && j.careers[2].qualified == 0);
  CHECK(j.task.retries == 1 && j.ledger.wallet() == 92000 &&
        j.accept(10000).credit == 80000);
  auto &ore = loaded.field.mine.seam;
  CHECK(ore.remaining(s.mined) + 1 == ore.tonnes);
  for (int i = 0; i < 9000; i++)
    loaded.step({});
  CHECK(j.ledger.wallet() == 92000 && j.ledger.entries().size() == 2);
  auto &line = s.line;
  for (auto occupation : {employment::Occupation::IndustrialRobotOperator,
                          employment::Occupation::AutomotiveAssembler}) {
    CHECK(j.switchTo(occupation));
    using enum industry::Action;
    auto act = [&](industry::Action a) {
      return line.act(a, loaded.site.plant);
    };
    for (auto a : {Claim, SelectPart, Reserve, SelectFixture, Clamp, Run})
      CHECK(act(a) == industry::Result::Changed);
    if (occupation == employment::Occupation::IndustrialRobotOperator) {
      for (unsigned step = 0; step < industry::Robot::duration; step++)
        line.step();
    } else
      for (int i = 0; i < 4; i++)
        CHECK(act(Tighten) == industry::Result::Changed);
    CHECK(act(Submit) == industry::Result::Paid);
  }
  CHECK(j.ledger.wallet() == 117000 && j.ledger.entries().size() == 4);
  loaded.save();
  CHECK(planet::loadWorld(slot, {})->industrial->line.jobs == j);
  migration(dir);
  fs::remove_all(dir);
}
int main(int argc, char **argv) {
  CHECK(argc == 2);
  std::map<std::string, void (*)()> tests{
      {"geology.deposits_128seeds", deposits},
      {"underground.occupancy_conflicts", occupancy},
      {"underground.caves_and_dc_seams", caves},
      {"underground.mine_and_lab_careers", career}};
  tests.at(argv[1])();
}
