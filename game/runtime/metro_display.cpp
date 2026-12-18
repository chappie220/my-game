#include "game/runtime/metro_display.hpp"
#include <algorithm>
#include <format>
#include <iostream>

#ifdef _WIN32
#include <system_error>
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

namespace omg::city::metro {
namespace {
using Ms = std::chrono::duration<double, std::milli>;
size_t peakKiB() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS info{};
  if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info)))
    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                            "query process memory");
  return info.PeakWorkingSetSize / 1024;
#else
  rusage info{};
  return getrusage(RUSAGE_SELF, &info) == 0 ? info.ru_maxrss : 0;
#endif
}
} // namespace
Display::Display(ResourceManager &catalog, std::string key,
                 std::function<Plan()> load, std::filesystem::path journal,
                 bool standalone)
    : catalog_(catalog),
      task_(catalog.request<CityModel>(
          ResourceType::mesh,
          std::format("metropolis/{}/{}/{}", key, standalone, journal.string()),
          [load = std::move(load), journal, standalone] {
            return CityModel(load(), journal, standalone);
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
bool Display::stream(Point eye, double altitude, double seconds, bool recorded) {
  auto &p = data_->plan;
  if (!last_ || *last_ != eye || altitude_ != altitude) {
    auto next = data_->index.select(p, eye, altitude, {}, desired_);
    last_ = eye;
    altitude_ = altitude;
    if (next != desired_) {
      desired_ = std::move(next);
      for (auto &[_, slot] : slots_)
        slot.wanted = 0;
      for (auto &s : desired_)
        slots_[s.cell].wanted = pageKey(p, s, data_->editKey);
    }
  }
  bool ready = true;
  unsigned inFlight = 0;
  for (auto &[_, slot] : slots_) {
    if (slot.task && slot.pending != slot.wanted)
      release(slot);
    inFlight += slot.task.has_value();
    auto &fade = slot.fade;
    if (fade.active()) {
      auto key = fade.current;
      fade.advance(seconds, slot.wanted);
      if (!fade.active()) {
        if (key != fade.current)
          slot.page = std::move(slot.previous);
        slot.previous.reset();
      }
    }
    if (!slot.wanted && !fade.active() && slot.page) {
      slot.previous = std::move(slot.page);
      logged_ = false;
      fade.begin(0);
    }
    ready &= !fade.active();
  }
  std::erase_if(slots_, [&](auto &entry) {
    auto &slot = entry.second;
    if (slot.wanted || slot.fade.active())
      return false;
    ++evicted_;
    return true;
  });
  unsigned launched = 0;
  for (auto &s : desired_) {
    auto &slot = slots_.at(s.cell);
    auto id = slot.wanted;
    if (slot.fade.active() || (slot.page && id == slot.fade.current))
      continue;
    ready = false;
    if (!slot.task && launched < 18 && inFlight < 36) {
      logged_ = false;
      slot.pending = id;
      slot.issued = Clock::now();
      slot.task = catalog_.request<GeometryPage>(
          ResourceType::mesh, std::format("metro/page/{}", id),
          [data = data_, s] { return geometry(*data, s); });
      ++launched;
      ++requests_;
      ++inFlight;
    }
  }
  // Queue the full batch before awaiting any worker. A recorded descent
  // samples at 30 Hz even on a slow host. Keep the work per sample bounded
  // and charge the actual wait to update_ms. Live views never wait here.
  unsigned consumed = 0;
  for (auto &s : desired_) {
    auto &slot = slots_.at(s.cell);
    if (slot.task &&
        (recorded || catalog_.state(*slot.task) != ResourceState::loading)) {
      catalog_.wait(*slot.task);
      slot.previous = std::move(slot.page);
      slot.page = catalog_.get(*slot.task);
      slot.fade.begin(slot.wanted);
      release(slot);
      double latency = Ms(Clock::now() - slot.issued).count();
      accumulated_ += latency;
      highLatency_ = std::max(highLatency_, latency);
      ++published_;
      if (++consumed == 18)
        break;
    }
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
  unsigned proxies = 0, facades = 0, plots = 0, trees = 0;
  double lots = 0., buildings = 0., mesh = 0.;
  for (auto &s : desired_) {
    auto &g = *slots_.at(s.cell).page;
    ++levels[unsigned(s.lod)];
    bytes += meshBytes(g.mesh);
    proxies += g.proxies;
    facades += g.facades;
    plots += g.plots;
    trees += g.trees;
    lots += g.parcelMs;
    buildings += g.buildingMs;
    mesh += g.meshMs;
  }
  std::cout << std::format(
      "Metro stream pages={} district={} neighborhood={} building={} "
      "proxies={} facades={} plots={} trees={} page_bytes={} "
      "page_parcel_ms={:.3f} "
      "page_building_ms={:.3f} page_mesh_ms={:.3f} mean_latency_ms={:.3f} "
      "peak_latency_ms={:.3f} requests={} published={} evicted={} cancelled={} "
      "rss_kib={}\n",
      desired_.size(), levels[1], levels[2], levels[3], proxies, facades, plots,
      trees, bytes, lots, buildings, mesh,
      accumulated_ / std::max(1u, published_), highLatency_, requests_,
      published_, evicted_, cancelled_, peakKiB());
}
bool Display::draw(Frame &frame, const glm::mat4 &model, Point eye,
                   double altitude, double seconds, float opacity,
                   const std::optional<glm::mat4> &destination, Paging pacing) {
  if (!poll())
    return false;
  bool ready = stream(eye, altitude, seconds, pacing != Paging::Live);
  // Very short exports can have just two samples, the overview and the
  // street. Finish the fixed destination without dropping a requested frame.
  if (pacing == Paging::Endpoint && !ready) {
    unsigned steps = 0;
    do {
      ready = stream(eye, altitude, 1. / 30., true);
      ++steps;
    } while (!ready);
    std::cout << std::format("Metro endpoint extra_steps={}\n", steps);
  }
  const std::array<Material, 1> palette{};
  if (!data_->horizon.indices.empty())
    submitInstance(frame,
                   {std::shared_ptr<const Mesh>(data_, &data_->horizon), {}},
                   model, palette, false);
  for (auto &chunk : data_->overview) {
    auto start = frame.draws.size();
    submitInstance(frame, {std::shared_ptr<const Mesh>(data_, &chunk.mesh), {}},
                   model, palette);
    if (start == frame.draws.size())
      continue;
    frame.draws.back().coverage = {0, opacity};
    if (slots_.empty())
      continue;
    // Retain all ground and coalesce adjacent unchanged spans. During a fade
    // a section is drawn only on the complement of its replacement page.
    auto draw = frame.draws.back();
    frame.draws.pop_back();
    unsigned pos = draw.first, last = pos + draw.count;
    auto submit = [&](unsigned end, Coverage coverage) {
      if (end > pos && !coverage.empty()) {
        draw.first = pos;
        draw.count = end - pos;
        draw.coverage = coverage;
        frame.draws.push_back(draw);
      }
      pos = end;
    };
    for (auto &section : chunk.sections) {
      auto it = slots_.find(section.cell);
      if (it == slots_.end())
        continue;
      auto &slot = it->second;
      if (!slot.page && !slot.previous)
        continue;
      auto split = slot.fade.weight() * opacity;
      submit(section.first, {0, opacity});
      if (!slot.page)
        submit(section.first + section.count, {0, split});
      else if (!slot.previous)
        submit(section.first + section.count, {split, opacity});
      else
        pos += section.count;
    }
    submit(last, {0, opacity});
  }
  auto drawPage = [&](const std::shared_ptr<const GeometryPage> &page,
                      Coverage coverage) {
    if (!page || page->mesh.indices.empty() || coverage.empty())
      return;
    auto first = frame.draws.size();
    auto mesh = std::shared_ptr<const Mesh>(page, &page->mesh);
    submitInstance(frame, {mesh, {}}, model, palette);
    // Pages outside the intermediate view may be visible from the landing
    // point. Stage them as they arrive, while respecting the stream budget.
    if (destination && frame.draws.size() == first &&
        intersectsFrustum(mesh->bounds, *destination))
      frame.residentMeshes.push_back(std::move(mesh));
    if (frame.draws.size() != first)
      frame.draws.back().coverage = coverage;
  };
  for (auto &[_, slot] : slots_) {
    auto split = opacity * slot.fade.weight();
    drawPage(slot.page, {0, split});
    drawPage(slot.previous, {split, opacity});
  }
  return ready;
}
} // namespace omg::city::metro
