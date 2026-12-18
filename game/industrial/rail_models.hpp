#pragma once
#include "game/industrial/models.hpp"
namespace omg::industrial {
struct RailModels {
  Model lead, leadInside, body, cap, shield, canopyGlass, windshield, doors,
      vestibule, interior, row, pantograph, desk, localCap, farCar, gate,
      glassLeaf, signals[3], flatSteel;
  Model contact, harbor, terminal, office, conventional;
  std::map<int, Model> corridor;
  std::map<int, Model> displays;
  std::map<int, Model> timetables;
  void bullet();
  void harborStation();
  Model page(const world::RailPage &, const transport::Corridor &);
  RailModels();
};
Model deskScreens(unsigned speed, unsigned limit, transport::Aspect);
using Matrix = glm::dmat4;
using Submit = std::function<void(const Model &, Matrix)>;
using Illuminate = std::function<void(V, double, double, Color)>;
void drawRail(Frame &, const Commute &, const Models &, V, const Submit &,
              const Illuminate &);
} // namespace omg::industrial
