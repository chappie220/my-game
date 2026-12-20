#include "engine/settlement/continental_highway.hpp"
#include <algorithm>
#include <chrono>
#include <numeric>

namespace omg::city {
namespace {
using D = glm::dvec3;
using Clock = std::chrono::steady_clock;

double milliseconds(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start)
      .count();
}

void completed(std::span<const RegionProgress> jobs) {
  for (const auto &job : jobs)
    if (job.state != Progress::Complete)
      throw std::runtime_error("continental road planning failed: " +
                               job.error);
}

bool intersects(std::span<const HighwayStation> points, D p, double radius) {
  for (size_t i = 1; i < points.size(); ++i) {
    const auto &a = points[i - 1], &b = points[i];
    const D v = b.position - a.position;
    const double t =
        std::clamp(glm::dot(p - a.position, v) / glm::dot(v, v), 0., 1.);
    const auto delta = p - (a.position + t * v);
    const double reach = radius + std::max(a.halfWidth, b.halfWidth);
    if (glm::dot(delta, delta) <= reach * reach)
      return true;
  }
  return false;
}
} // namespace

void planHighways(GlobalPlan &plan, unsigned workers) {
  auto start = Clock::now();
  Scheduling jobs{.workers = workers, .retryLimit = 0};
  std::vector<RegionProgress> progress(plan.regions.size());
  auto network = std::make_shared<ContinentalNetwork>();
  if (!plan.places.empty()) {
    GenerationQueue queue(progress, jobs);
    *network = routeContinents(plan, queue);
    completed(progress);
  }
  const auto routing = milliseconds(start);
  start = Clock::now();
  progress.assign(network->routes.size(), {});
  GenerationQueue queue(progress, jobs);
  queue.run(Stage::Roads, 0, [&](unsigned i) {
    auto &r = network->routes[i];
    try {
      engineerHighway(plan.config.world, r);
    } catch (const std::exception &error) {
      throw std::runtime_error("corridor " + std::to_string(r.edge.id) + ": " +
                               error.what());
    }
  });
  completed(progress);
  network->index();
  plan.ms.routing = routing;
  plan.ms.structures = milliseconds(start);
  plan.transport.highways = std::move(network);
}

void ContinentalNetwork::index() {
  for (auto &town : towns)
    incident_.try_emplace(town.id);
  for (unsigned i = 0; i < routes.size(); ++i) {
    auto &r = routes[i];
    incident_.at(towns[r.edge.a].id).push_back(i);
    incident_.at(towns[r.edge.b].id).push_back(i);
    if (r.nodes.size() < 2)
      throw std::logic_error("empty highway alignment");
    for (unsigned first = 0; first + 1 < r.nodes.size();) {
      const auto last = std::min(first + 32, unsigned(r.nodes.size() - 1));
      D lo = r.nodes[first].position, hi = lo;
      for (unsigned k = first; k <= last; ++k) {
        const auto &n = r.nodes[k];
        lo = glm::min(lo, n.position - n.halfWidth);
        hi = glm::max(hi, n.position + n.halfWidth);
      }
      pages.push_back(
          {i, first, last, (lo + hi) * .5, glm::length(hi - lo) * .5});
      first = last;
    }
  }
  order_.resize(pages.size());
  std::iota(order_.begin(), order_.end(), 0u);
  // Preorder BVH. Reorder keys, never the route or its shared end stations.
  auto split = [&](auto &self, unsigned first, unsigned end) -> unsigned {
    const auto id = unsigned(branches_.size());
    D lo = pages[order_[first]].center, hi = lo;
    for (unsigned i = first; i < end; ++i) {
      auto &page = pages[order_[i]];
      lo = glm::min(lo, page.center - page.radius);
      hi = glm::max(hi, page.center + page.radius);
    }
    branches_.push_back({lo, hi, first, end, 0});
    if (end - first > 8) {
      const auto extent = hi - lo;
      unsigned axis = extent.x > extent.y ? 0 : 1;
      if (extent.z > extent[axis])
        axis = 2;
      const unsigned mid = (first + end) / 2;
      std::nth_element(order_.begin() + first, order_.begin() + mid,
                       order_.begin() + end, [&](unsigned a, unsigned b) {
                         return std::tie(pages[a].center[axis], a) <
                                std::tie(pages[b].center[axis], b);
                       });
      self(self, first, mid);
      const auto right = self(self, mid, end);
      branches_[id].right = right;
    }
    return id;
  };
  if (!pages.empty())
    split(split, 0, unsigned(pages.size()));
}

std::span<const HighwayStation>
ContinentalNetwork::stations(unsigned page) const {
  const auto &p = pages.at(page);
  return std::span(routes[p.route].nodes)
      .subspan(p.first, p.last - p.first + 1);
}

std::vector<unsigned> ContinentalNetwork::connections(Id place) const {
  return incident_.at(place);
}

std::vector<unsigned> ContinentalNetwork::query(D position,
                                                double radius) const {
  if (!(std::isfinite(glm::length(position)) && radius >= 0 &&
        std::isfinite(radius)))
    throw std::invalid_argument("invalid highway query");
  std::vector<unsigned> result;
  auto walk = [&](auto &self, unsigned index) -> void {
    const auto &node = branches_[index];
    const auto d = glm::clamp(position, node.lo, node.hi) - position;
    if (glm::dot(d, d) > radius * radius)
      return;
    if (node.right) {
      self(self, index + 1);
      self(self, node.right);
    } else {
      for (unsigned i = node.first; i < node.end; ++i) {
        const auto key = order_[i];
        const auto &p = pages[key];
        if (glm::distance(position, p.center) <= p.radius + radius &&
            intersects(stations(key), position, radius))
          result.push_back(key);
      }
    }
  };
  if (!branches_.empty())
    walk(walk, 0);
  std::ranges::sort(result);
  return result;
}
} // namespace omg::city
