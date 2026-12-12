#include "game/runtime/metro_display.hpp"
#include <algorithm>
#include <format>
#include <iostream>
#include <sys/resource.h>

namespace omg::city::metro {
namespace {
using Ms = std::chrono::duration<double, std::milli>;
size_t peakKiB() {
  rusage info{};
  return getrusage(RUSAGE_SELF, &info) == 0 ? info.ru_maxrss : 0;
}
} // namespace
Display::Display(ResourceManager &catalog, std::string key,
                 std::function<Plan()> load, std::filesystem::path journal)
    : catalog_(catalog),
      task_(catalog.request<CityModel>(
          ResourceType::mesh,
          std::format("metropolis/{}/{}", key, journal.string()),
          [load = std::move(load), journal] {
            return CityModel(load(), journal);
          })) {}

void Display::release(Slot &s) {
  if (!s.task)
    return;
  if (catalog_.cancelIfExclusive(*s.task))
    ++cancelled_;
  catalog_.release(*s.task);
  s.task.reset();
}
Display::~Display() {
  for (auto &[_, s] : slots_)
    release(s);
  catalog_.cancelIfExclusive(task_);
  catalog_.release(task_);
}
const CityModel *Display::poll() {
  if (data_)
    return data_.get();
  if (catalog_.state(task_) == ResourceState::loading)
    return nullptr;
  catalog_.wait(task_);
  data_ = catalog_.get(task_);
  auto &p = data_->plan;
  auto &ms = p.ms;
  std::cout << std::format(
      "Metropolitan id={} revision={} source={} region={} place={} "
      "scale={} built_km2={:.4f} main_km2={:.4f} districts={} roads={} "
      "buildings={} "
      "fields={} edited={} planning_ms={:.3f} survey_ms={:.3f} "
      "growth_ms={:.3f} "
      "district_ms={:.3f} road_ms={:.3f} parcel_ms={:.3f} building_ms={:.3f} "
      "analysis_ms={:.3f} overview_ms={:.3f} overview_bytes={} "
      "load_ms={:.3f}\n",
      p.id, p.revision, p.source, p.place.region, p.place.id, name(p.scale),
      p.continuity.built * 1.e-6, p.continuity.main * 1.e-6, p.districts.size(),
      p.streets.size(), p.totals.buildings, data_->farms,
      data_->changes.parcels.size(), ms.total(), ms.survey, ms.growth,
      ms.districts, ms.roads, ms.parcels, ms.buildings, ms.analysis,
      data_->overviewMs, data_->bytes, Ms(Clock::now() - started_).count());
  return data_.get();
}
bool Display::stream(Point eye, double altitude) {
  auto &p = data_->plan;
  if (!last_ || *last_ != eye || altitude_ != altitude) {
    auto next = data_->index.select(p, eye, altitude);
    last_ = eye;
    altitude_ = altitude;
    if (next != desired_) {
      desired_ = std::move(next);
      logged_ = false;
      for (auto &[_, slot] : slots_)
        slot.wanted = false;
      for (auto &s : desired_)
        slots_[s.cell].wanted = true;
      std::erase_if(slots_, [&](auto &entry) {
        auto &slot = entry.second;
        if (slot.wanted)
          return false;
        release(slot);
        ++evicted_;
        return true;
      });
    }
  }
  bool ready = true;
  unsigned launched = 0, consumed = 0;
  for (auto &s : desired_) {
    auto &slot = slots_.at(s.cell);
    auto id = pageKey(p, s, data_->editKey);
    if (slot.task && slot.pending != id)
      release(slot);
    if (slot.page && id == slot.active)
      continue;
    if (!slot.task && launched < 24) {
      slot.pending = id;
      slot.issued = Clock::now();
      slot.task = catalog_.request<GeometryPage>(
          ResourceType::mesh, std::format("metro/page/{}", id),
          [data = data_, s] { return geometry(*data, s); });
      ++launched;
      ++requests_;
    }
    if (slot.task && consumed < 24 &&
        catalog_.state(*slot.task) != ResourceState::loading) {
      catalog_.wait(*slot.task);
      // Old slices remain usable until the exact requested version arrives.
      slot.page = catalog_.get(*slot.task);
      slot.active = id;
      release(slot);
      double latency = Ms(Clock::now() - slot.issued).count();
      accumulated_ += latency;
      highLatency_ = std::max(highLatency_, latency);
      ++consumed;
      ++published_;
    } else
      ready = false;
  }
  if (ready && !logged_) {
    report();
    logged_ = true;
  }
  return ready;
}
void Display::report() const {
  std::array<unsigned, 4> levels{};
  size_t bytes = 0;
  unsigned proxies = 0, facades = 0, plots = 0;
  double lots = 0., buildings = 0., mesh = 0.;
  for (auto &s : desired_) {
    auto &g = *slots_.at(s.cell).page;
    ++levels[unsigned(s.lod)];
    bytes += meshBytes(g.mesh);
    proxies += g.proxies;
    facades += g.facades;
    plots += g.plots;
    lots += g.parcelMs;
    buildings += g.buildingMs;
    mesh += g.meshMs;
  }
  std::cout << std::format(
      "Metro stream pages={} district={} neighborhood={} building={} "
      "proxies={} facades={} plots={} page_bytes={} page_parcel_ms={:.3f} "
      "page_building_ms={:.3f} page_mesh_ms={:.3f} mean_latency_ms={:.3f} "
      "peak_latency_ms={:.3f} requests={} published={} evicted={} cancelled={} "
      "rss_kib={}\n",
      desired_.size(), levels[1], levels[2], levels[3], proxies, facades, plots,
      bytes, lots, buildings, mesh, accumulated_ / std::max(1u, published_),
      highLatency_, requests_, published_, evicted_, cancelled_, peakKiB());
}
bool Display::draw(Frame &frame, const glm::mat4 &model, Point eye,
                   double altitude) {
  if (!poll())
    return false;
  bool ready = stream(eye, altitude);
  constexpr std::array<Material, 1> palette{};
  for (auto &chunk : data_->overview) {
    auto start = frame.draws.size();
    submitInstance(frame, {std::shared_ptr<const Mesh>(data_, &chunk.mesh), {}},
                   model, palette);
    if (start == frame.draws.size() || slots_.empty())
      continue;
    // A chunk has one immutable index buffer. Cut out exactly the replaced
    // sections, retaining all ground and coalescing adjacent unchanged spans.
    auto draw = frame.draws.back();
    frame.draws.pop_back();
    unsigned pos = draw.first, last = pos + draw.count;
    auto submit = [&](unsigned end) {
      if (end <= pos)
        return;
      draw.first = pos;
      draw.count = end - pos;
      frame.draws.push_back(draw);
    };
    for (auto &section : chunk.sections) {
      auto it = slots_.find(section.cell);
      if (it == slots_.end() || !it->second.page)
        continue;
      submit(section.first);
      pos = section.first + section.count;
    }
    submit(last);
  }
  for (auto &[_, slot] : slots_) {
    if (!slot.page || slot.page->mesh.indices.empty())
      continue;
    submitInstance(
        frame, {std::shared_ptr<const Mesh>(slot.page, &slot.page->mesh), {}},
        model, palette);
  }
  return ready;
}
} // namespace omg::city::metro
