#include "game/runtime/settlement_pages.hpp"
#include <algorithm>
#include <format>
namespace omg::city {
namespace {
constexpr double size = 108;
}
Pages::Cell Pages::owner(Point p) {
  return {int(std::floor(p.x / size)), int(std::floor(p.y / size))};
}
void Pages::init(const Snapshot &s, std::string key) {
  key_ = std::move(key);
  for (auto &e : s.graph.edges)
    cells_.insert(owner((e.line.front() + e.line.back()) * .5));
  for (auto &j : s.graph.intersections)
    cells_.insert(owner(s.graph.nodes[j.node].p));
  for (auto &b : s.buildings)
    cells_.insert(owner(b.entrance));
}
Pages::Page Pages::generate(const Snapshot &s, Cell cell) {
  Page p;
  auto graph = s.graph;
  p.roads = pave(graph, std::cref(*s.grid),
                 [cell](Point q) { return owner(q) == cell; });
  for (unsigned i = 0; i < s.buildings.size(); ++i) {
    auto &b = s.buildings[i];
    if (owner(b.entrance) != cell)
      continue;
    p.homes.push_back(i);
    auto m = buildingMesh(b, false);
    unsigned offset = p.distant.vertices.size();
    p.distant.vertices.insert(p.distant.vertices.end(), m.vertices.begin(),
                              m.vertices.end());
    for (auto index : m.indices)
      p.distant.indices.push_back(index + offset);
  }
  if (!p.homes.empty())
    p.distant.finalize();
  return p;
}
void Pages::release(Entry &e) {
  if (e.task) {
    catalog_.cancelIfExclusive(*e.task);
    catalog_.release(*e.task);
    e.task.reset();
  }
}
Pages::~Pages() {
  for (auto &[_, e] : active_)
    release(e);
}
bool Pages::draw(Frame &frame, const Lease &s, bool buildings) {
  std::array<Material, 8> materials{};
  bool ready = true;
  unsigned issued = 0, published = 0;
  for (auto cell : cells_) {
    Point center = (Point{cell.first, cell.second} + .5) * size;
    double altitude = frame.eyeWorld.z - (*s->grid)(Point{}).height;
    double d = glm::distance(glm::dvec3(center, 0),
                             glm::dvec3(Point(frame.eyeWorld), altitude));
    auto it = active_.find(cell);
    // Conservative XY envelope for whole road segments assigned by midpoint.
    Bounds bounds{glm::vec3(center - 155., frame.eyeWorld.z - altitude - 160),
                  glm::vec3(center + 155., frame.eyeWorld.z - altitude + 160)};
    if (!intersectsFrustum(bounds, frame.viewProjection) &&
        (!frame.shadows ||
         !intersectsFrustum(bounds, frame.light.shadowViewProjection))) {
      if (it != active_.end()) {
        release(it->second);
        active_.erase(it);
      }
      continue;
    }
    auto &entry = active_[cell];
    if (!entry.task && !entry.page && issued < 3) {
      entry.task = catalog_.request<Page>(
          ResourceType::mesh,
          std::format("{}/page/{}/{}", key_, cell.first, cell.second),
          [s, cell] { return generate(*s, cell); });
      ++issued;
    }
    if (entry.task && published < 2 &&
        catalog_.state(*entry.task) != ResourceState::loading) {
      catalog_.wait(*entry.task);
      entry.page = catalog_.get(*entry.task);
      release(entry);
      ++published;
    }
    if (!entry.page) {
      ready = false;
      continue;
    }
    auto draw = [&](const Mesh &m, bool casts) {
      if (!m.indices.empty())
        submitInstance(
            frame, Geometry{std::shared_ptr<const Mesh>(entry.page, &m), {}},
            glm::mat4(1), materials, casts);
    };
    auto &page = *entry.page;
    draw(page.roads.streets, false);
    draw(page.roads.sidewalks, true);
    draw(page.roads.junctions, false);
    if (!buildings)
      continue;
    if (d > 335) {
      if (d > 385)
        entry.near.clear();
      draw(page.distant, true);
    } else
      for (auto i : page.homes) {
        auto &b = s->buildings[i];
        auto &model = entry.near[b.id];
        if (!model.mesh)
          model.mesh = std::make_shared<Mesh>(buildingMesh(b, true));
        submitInstance(frame, model, glm::mat4(1), materials);
      }
  }
  return ready;
}
} // namespace omg::city
