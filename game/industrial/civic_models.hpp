#pragma once
#include "engine/architecture/archetypes.hpp"
#include "game/industrial/rail_models.hpp"
namespace omg::industrial {
Model quayside();
Model steelworks();
Model drydock();
Model constructionSite();
Model roadHauler();
struct CivicModels {
  Model sky, dry, wet, cell, quay, contact, terrain, kiosk, parking, floorGloss;
  std::array<Model, 3> people;
  Model hospital, school, fire, mill, dock, frame, lab, street, truck, fork,
      racks, pallet, hmi, appliance, van, parcel;

  CivicModels();
  void institutions();
  void publicWay();
};
void drawCivic(Frame &, const Commute &, Models &, float);
std::shared_ptr<Overlay> atlas(const Commute &, int, int);
std::shared_ptr<Overlay> careers(const Commute &, int, int);
} // namespace omg::industrial
