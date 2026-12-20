#include "game/runtime/highway_stream.hpp"
#include "engine/planet/coordinates.hpp"
#include "engine/settlement/stream.hpp"
#include "game/runtime/highway_grading.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>

namespace omg::planet {
namespace {
namespace r = physics::rigid;
using D = glm::dvec3;
using Clock = std::chrono::steady_clock;
double ms(Clock::time_point t) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}
double distance(const HighwaySlice &slice, D p) {
  double closest = std::numeric_limits<double>::infinity();
  for (auto i = slice.first; i < slice.last; ++i) {
    auto a = slice.nodes[i].position;
    auto v = slice.nodes[i + 1].position - a;
    auto t = std::clamp(glm::dot(p - a, v) / glm::dot(v, v), 0., 1.);
    closest = std::min(closest, glm::distance(p, a + t * v));
  }
  return closest;
}
struct Built {
  std::shared_ptr<const Mesh> mesh;
  std::shared_ptr<const r::CookedChunk> chunk;
  double meshMs{}, cookMs{};
  std::size_t bytes{};
};
Built build(const Definition &world, RoadPage page) {
  const auto start = Clock::now();
  auto geometry = buildHighway(world, page.slice);
  for (auto face : page.street) {
    face.feature = geometry.collision.size() + 1;
    geometry.collision.push_back(face);
  }
  const auto meshTime = ms(start);
  const auto cook = Clock::now();
  const auto id = (1ull << 63) | (std::uint64_t(page.key) + 1);
  auto chunk = r::cook({world.id, id, 0, 0, 0, 0, 0}, page.slice.id,
                       {geometry.origin, glm::dmat3(1.)}, geometry.collision);
  auto bytes = chunk->leaves.size() * sizeof(r::Triangle) +
               chunk->nodes.size() * sizeof(r::Node4) +
               geometry.mesh.vertices.size() * sizeof(Vertex) +
               geometry.mesh.indices.size() * sizeof(unsigned);
  return {std::make_shared<const Mesh>(std::move(geometry.mesh)),
          std::move(chunk), meshTime, ms(cook), bytes};
}
} // namespace

HighwayAtlas::HighwayAtlas(
    std::shared_ptr<const city::ContinentalNetwork> roads,
    std::span<const Portal> links)
    : roads_(std::move(roads)), portals_(links.begin(), links.end()) {
  std::ranges::sort(portals_, {}, &Portal::corridor);
}

HighwayAtlas::HighwayAtlas(
    std::shared_ptr<const city::ContinentalNetwork> roads,
    std::span<const Portal> links, const city::Snapshot &s)
    : HighwayAtlas(std::move(roads), links) {
  const auto &location = s.site.candidates.at(*s.site.chosen);
  for (auto &portal : portals_) {
    const auto &mouth = portal.ramp.front();
    auto frame = Tangent::at(location.up);
    // The planet survey stores ECEF centreline positions, whereas the graded
    // pavement vertices still use the survey datum, not the player chart.
    auto &node = s.graph.nodes.at(portal.junction);
    frame.origin =
        mouth.position - frame.axes * D(node.p, (*s.grid)(node.p).height + .14);
    auto &apron = aprons_[portal.corridor];
    for (auto mesh : {&s.pavement.streets, &s.pavement.junctions}) {
      auto point = [&](unsigned i) {
        return D(mesh->vertices[mesh->indices[i]].position);
      };
      for (unsigned i = 0; i < mesh->indices.size(); i += 3) {
        auto a = point(i), b = point(i + 1), c = point(i + 2);
        auto lo = glm::dvec2(glm::min(a, glm::min(b, c)));
        auto hi = glm::dvec2(glm::max(a, glm::max(b, c)));
        if (glm::distance(glm::clamp(node.p, lo, hi), node.p) > 20.)
          continue;
        apron.push_back({frame.planet(a), frame.planet(b), frame.planet(c),
                         apron.size() + 1});
      }
    }
    if (apron.empty())
      throw std::logic_error("unbuilt junction at highway exit");
  }
}

std::vector<RoadPage> HighwayAtlas::query(D center, double radius) const {
  std::vector<RoadPage> result;
  for (auto key : roads_->query(center, radius)) {
    auto [route, first, last, origin, reach] = roads_->pages[key];
    auto &r = roads_->routes[route];
    for (const auto &link : portals_) {
      if (link.corridor != r.edge.id)
        continue;
      if (link.fromStart)
        first = std::max(first, link.join);
      else
        last = std::min(last, link.join);
    }
    if (first < last)
      result.push_back({key,
                        {r.edge.id, r.edge.road, r.nodes, r.structures, first,
                         last, false, 0., 1.},
                        {}});
  }
  auto key = unsigned(roads_->pages.size());
  for (auto &link : portals_) {
    auto &nodes = link.ramp;
    const auto route = std::ranges::lower_bound(
        roads_->routes, link.corridor, {}, [](auto &v) { return v.edge.id; });
    const double sign = link.fromStart ? 1. : -1.;
    const double offset =
        route->nodes[link.join].distance - sign * nodes.back().distance;
    for (unsigned i = 0; i + 1 < nodes.size(); i += 32, ++key) {
      HighwaySlice ramp{link.corridor,
                        link.road,
                        nodes,
                        {},
                        i,
                        std::min(i + 32, unsigned(nodes.size() - 1)),
                        true,
                        offset,
                        sign};
      if (distance(ramp, center) <= radius + 12.)
        result.push_back(
            {key, ramp,
             (!i && !aprons_.empty())
                 ? std::span<const r::WorldTriangle>(aprons_.at(link.corridor))
                 : std::span<const r::WorldTriangle>{}});
    }
  }
  return result;
}
void HighwayAtlas::grade(Terrain &tile) const {
  if (tile.patch.tile.level < 14)
    return;
  double radius = 0.;
  for (auto &p : tile.mesh.vertices)
    radius = std::max(radius, double(glm::length(p.position)));
  std::vector<HighwaySlice> slices;
  for (auto &page : query(tile.origin, radius + 600.)) {
    auto &s = page.slice;
    if (distance(s, tile.origin) <= radius + 600.)
      slices.push_back(s);
  }
  if (!slices.empty())
    gradeHighways(tile, slices);
}

struct HighwayStream::Impl {
  struct Entry {
    std::shared_ptr<Built> data;
    std::optional<Task> job;
    std::uint64_t used{};
  };
  TaskSystem &workers;
  Definition world;
  std::shared_ptr<const HighwayAtlas> atlas;
  std::map<unsigned, Entry> cache;
  std::vector<std::shared_ptr<const r::CookedChunk>> physics;
  // The foliage pass visits tens of thousands of candidates in a frame.
  // Bin complete active segments in one local chart, independent of tile order.
  std::optional<Tangent> chart;
  std::vector<unsigned> indexed;
  std::map<std::pair<int, int>, std::vector<HighwaySlice>> cells;
  static int cell(double x) { return int(std::floor(x / 48.)); }
  void reindex(D center, const std::vector<unsigned> &keys,
               const std::vector<HighwaySlice> &slices) {
    if (indexed == keys)
      return;
    indexed = keys;
    cells.clear();
    chart = Tangent::at(center);
    for (auto slice : slices) {
      for (unsigned i = slice.first; i < slice.last; ++i) {
        auto &a = slice.nodes[i], &b = slice.nodes[i + 1];
        auto p = chart->local(a.position), q = chart->local(b.position);
        const double pad = std::max(a.halfWidth, b.halfWidth) + 11.;
        auto lo = glm::min(p, q) - pad, hi = glm::max(p, q) + pad;
        auto edge = slice;
        edge.first = i;
        edge.last = i + 1;
        for (int x = cell(lo.x); x <= cell(hi.x); ++x)
          for (int y = cell(lo.y); y <= cell(hi.y); ++y)
            cells[{x, y}].push_back(edge);
      }
    }
  }
  std::vector<Material> materials;
  std::uint64_t tick{};
  bool pending{}, loading{};
  RoadWork work;
  Impl(TaskSystem &tasks, const Definition &d,
       std::shared_ptr<const HighwayAtlas> a)
      : workers(tasks), world(d), atlas(std::move(a)) {}
  ~Impl() {
    for (auto &[k, e] : cache)
      if (e.job)
        workers.cancel(*e.job);
  }
};

HighwayStream::HighwayStream(TaskSystem &jobs, const Definition &world,
                             std::shared_ptr<const HighwayAtlas> atlas)
    : impl_(std::make_unique<Impl>(jobs, world, std::move(atlas))) {}
HighwayStream::~HighwayStream() = default;
bool HighwayStream::settled() const { return !impl_->loading; }
RoadWork HighwayStream::work() const { return impl_->work; }
RoadCover HighwayStream::cover() const {
  return {impl_->physics, impl_->pending};
}

void HighwayStream::update(D center, double range) {
  auto &s = *impl_;
  ++s.tick;
  s.pending = s.loading = false;
  s.physics.clear();
  std::vector<unsigned> keys;
  std::vector<HighwaySlice> slices;
  s.work.active = 0;
  std::vector<std::pair<double, RoadPage>> wanted;
  if (range > 0) {
    for (auto &page : s.atlas->query(center, range)) {
      const double d = distance(page.slice, center);
      wanted.emplace_back(d, page);
    }
    std::ranges::sort(wanted, {}, [](auto &item) {
      return std::pair{item.first, item.second.key};
    });
  }
  unsigned busy = 0;
  for (auto &[k, e] : s.cache) {
    if (!e.job)
      continue;
    auto state = e.job->state();
    if (state == TaskState::queued || state == TaskState::running) {
      ++busy;
      continue;
    }
    e.job->get();
    e.job.reset();
    s.work.meshMs += e.data->meshMs;
    s.work.cookMs += e.data->cookMs;
    ++s.work.built;
    s.work.bytes += e.data->bytes;
  }
  // Keep the entire collision ring. Distant visibility may yield to the page
  // budget.
  constexpr unsigned limit = 48;
  unsigned admitted = 0;
  for (auto &[d, page] : wanted) {
    const bool local = d < 350.;
    if (++admitted > limit && !local)
      break;
    auto pos = s.cache.find(page.key);
    if (pos == s.cache.end() && busy < 4) {
      auto &entry = s.cache[page.key];
      entry.data = std::make_shared<Built>();
      // Pin the exact alignment behind page.slice even after owner
      // cancellation.
      entry.job =
          s.workers.submit([data = entry.data, atlas = s.atlas, world = s.world,
                            page] { *data = build(world, page); },
                           local ? TaskPriority::high : TaskPriority::normal);
      ++busy;
      pos = s.cache.find(page.key);
    }
    if (pos != s.cache.end())
      pos->second.used = s.tick;
    if (pos == s.cache.end() || pos->second.job) {
      s.pending |= local;
      s.loading = true;
      continue;
    }
    auto &entry = pos->second;
    ++s.work.active;
    if (local)
      s.physics.push_back(entry.data->chunk);
    keys.push_back(page.key);
    slices.push_back(page.slice);
  }
  s.reindex(center, keys, slices);
  if (s.work.active && s.materials.empty())
    s.materials = highwayMaterials();
  // Discard abandoned jobs and retire least recently used inactive leases.
  for (auto it = s.cache.begin(); it != s.cache.end();) {
    if (it->second.used != s.tick && it->second.job) {
      s.workers.cancel(*it->second.job);
      it = s.cache.erase(it);
    } else
      ++it;
  }
  while (s.cache.size() > limit || s.work.bytes > (192ull << 20) ||
         (!range && !s.cache.empty())) {
    auto it = std::ranges::min_element(
        s.cache, {}, [](auto &pair) { return pair.second.used; });
    if (it->second.used == s.tick)
      break;
    s.work.bytes -= it->second.data->bytes;
    s.cache.erase(it);
    ++s.work.retired;
  }
}

bool HighwayStream::reserved(D p, double radius) const {
  auto &s = *impl_;
  if (s.cells.empty())
    return false;
  auto point = s.chart->local(p);
  for (int x = s.cell(point.x - radius); x <= s.cell(point.x + radius); ++x)
    for (int y = s.cell(point.y - radius); y <= s.cell(point.y + radius); ++y) {
      auto it = s.cells.find({x, y});
      if (it != s.cells.end() && highwayReserve(p, radius, it->second))
        return true;
    }
  return false;
}
std::optional<Hit> HighwayStream::deck(D p, double reach) const {
  const auto up = glm::normalize(p);
  std::optional<Hit> best;
  for (auto &chunk : impl_->physics) {
    auto hit = r::raycastChunk(*chunk, {p + up * reach, -up, 2. * reach});
    if (hit && glm::dot(hit->normal, up) > .8 &&
        (!best || hit->distance < best->distance))
      best = Hit{hit->point, hit->normal, hit->distance};
  }
  return best;
}
void HighwayStream::draw(Frame &frame, D origin, glm::dmat3 axes) const {
  auto &s = *impl_;
  for (auto &[k, e] : s.cache) {
    if (e.used != s.tick || e.job)
      continue;
    glm::mat4 transform{glm::mat3(axes)};
    transform[3] = glm::vec4(axes * (e.data->chunk->frame.origin - origin), 1.);
    frame.residentMeshes.push_back(e.data->mesh);
    submitInstance(frame, {e.data->mesh, {}}, transform, s.materials);
  }
}
} // namespace omg::planet
