#pragma once
#include "engine/core/frame_clock.hpp"
#include "engine/platform/window.hpp"
#include "engine/scene/scene.hpp"
#include "engine/settlement/regional_stream.hpp"
#include "game/runtime/foliage.hpp"
#include "game/runtime/home_view.hpp"
#include "game/runtime/runtime.hpp"
#include "game/runtime/metro_view.hpp"
#include "game/runtime/settlement_landscape.hpp"
#include "game/runtime/settlement_pages.hpp"
namespace omg::city {
class SettlementView {
  const RuntimeConfig &launch_;
  Config config_;
  Stream stream_;
  std::optional<RegionalStream> regional_;
  Pages pages_;
  std::optional<metro::View> metro_;
  std::optional<home::View> walk_;
  std::string key_;
  bool ready_{};
  Entity camera_;
  Lease data_;
  unsigned layers_;
  std::string view_;
  Planting planting_;
  double distance_{}, yaw_{-.47}, pitch_{.88};
  Point center_{};
  env::Foliage plants_;
  std::vector<glm::mat4> trees_;
  std::shared_ptr<Mesh> terrain_, horizon_, backdrop_, overlay_;
  std::shared_ptr<Mesh> crossing_;
  std::shared_ptr<Mesh> farms_;
  std::map<Id, Geometry> homes_;
  void prepare();
  void debug();

public:
  SettlementView(const RuntimeConfig &, ResourceManager &, Scene &);
  bool ready() const { return ready_; }
  void finish() { if(walk_) walk_->finish(); }
  void update(Frame &, Scene &, const Window &, const FrameTiming &,
              float aspect, unsigned index);
};
} // namespace omg::city
