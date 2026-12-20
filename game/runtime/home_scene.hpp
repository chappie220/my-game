#pragma once
#include "engine/renderer/render_world.hpp"
#include "game/gameplay/neighborhood.hpp"
#include "game/runtime/home_door.hpp"
#include "game/runtime/home_mesh.hpp"

namespace omg::city::home {
class HomeScene {
  struct Resident {
    std::shared_ptr<const Mesh> shell, roof;
    std::vector<std::shared_ptr<const DoorLeaf>> panels;
    std::vector<std::shared_ptr<const Mesh>> details;
    std::vector<std::shared_ptr<const Shell>> levels;
    std::map<Id, double> windowTravel;
    StreetState exterior;
    bool fitted{};
    void unload();
  };
  std::map<Id, Resident> meshes_;
  std::shared_ptr<const Mesh> lamp_;
  std::vector<Draw> glass_;
  struct Source {
    LocalLight light;
    LightVolume volume;
    double distance;
  };
  std::vector<Source> lamps_;
  void building(Frame &, Neighborhood &, const Address &, Resident &,
                float weight, double distance, int cut, double seconds, std::optional<Id> planetPlace);

public:
  void draw(Frame &, Neighborhood &, double seconds, Id inspect = 0,
            int floor = 0, double range = 480., std::optional<Id> planetPlace = {});
};
} // namespace omg::city::home
