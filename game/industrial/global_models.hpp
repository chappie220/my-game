#pragma once
#include "game/industrial/rail_models.hpp"
namespace omg::industrial {
// Field textures use physical metres to keep narrow apron joints and
// anti-skid grooves at a consistent scale across modular pavement pieces.
enum class FieldFinish { Grass = 29, Apron, Runway, Hull };
inline void metreChart(Tooling &b, Surface layer, FieldFinish finish) {
  for (auto &v : b.layers.at(layer).vertices) {
    v.metalRough = {0, static_cast<float>(finish)};
    v.uv = finish == FieldFinish::Hull ? glm::vec2(v.position.x, v.position.z)
                                       : glm::vec2(v.position);
  }
}
struct GlobalModels {
  Model jet, door, fan, rotor, strobe, gear, noseGear, cabin, chair, flightDeck,
      visor, windshield;
  Model field[2], bridge, apron, hangars, busSign, airportStop;
  Model hoist, trolley, rope, lines, quay, crane, box, ship, ferry, pier, water;
  Model terrain, sky, displays, surface, base[2];
  int screen{-1};
  glm::dvec3 anchor{};
  unsigned detail{};
  void aircraft();
  void airport(const transport::AirRoute &);
  void port();
};
Model flightScreens(const transport::FlightPose &, unsigned checks);
Model coachSeat();
void drawGlobal(Frame &, const Commute &, Models &, float);
} // namespace omg::industrial
