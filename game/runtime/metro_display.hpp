#pragma once
#include "engine/renderer/render_world.hpp"
#include "engine/resources/resource_manager.hpp"
#include "game/runtime/metro_geometry.hpp"
#include <chrono>

namespace omg::city::metro {
enum class Paging { Live, Recorded, Endpoint };
// One owner-thread stream per active metropolitan identity. Workers capture
// immutable leases, so eviction cannot invalidate a mesh under construction.
class Display {
public:
  Display(ResourceManager &, std::string key, std::function<Plan()> load,
          std::filesystem::path journal = {}, bool standalone = true);
  ~Display();
  Display(const Display &) = delete;
  Display &operator=(const Display &) = delete;
  const CityModel *poll();
  std::shared_ptr<const CityModel> snapshot() const { return data_; }
  bool draw(Frame &, const glm::mat4 &model, Point eye, double altitude,
            double seconds, float opacity = 1.f,
            const std::optional<glm::mat4> &destination = {},
            Paging pacing = Paging::Live);

private:
  using Clock = std::chrono::steady_clock;
  struct Slot {
    Id wanted{}, pending{};
    Transition fade;
    std::optional<ResourceHandle<GeometryPage>> task;
    std::shared_ptr<const GeometryPage> page, previous;
    Clock::time_point issued;
  };
  ResourceManager &catalog_;
  ResourceHandle<CityModel> task_;
  std::shared_ptr<const CityModel> data_;
  std::map<unsigned, Slot> slots_;
  std::vector<Selection> desired_;
  std::optional<Point> last_;
  double altitude_{};
  Clock::time_point started_{Clock::now()};
  bool logged_{};
  double highLatency_{}, accumulated_{};
  unsigned requests_{}, published_{}, evicted_{}, cancelled_{};
  void release(Slot &);
  bool stream(Point, double, double, bool recorded);
  void report() const;
};
} // namespace omg::city::metro
