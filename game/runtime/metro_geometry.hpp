#pragma once
#include "engine/settlement/metro/stream.hpp"
#include "game/runtime/metro_surface.hpp"
#include <memory>

namespace omg::city::metro {
struct Section {
  unsigned cell, first, count;
};
struct Overview {
  Mesh mesh;
  std::vector<Section> sections; // ground is permanent, detail is replaceable
};
struct CityModel {
  Plan plan;
  SpatialIndex index;
  SurveySurface surface;
  Mesh horizon;
  Changes changes;
  Id editKey;
  std::vector<Overview> overview;
  size_t bytes{};
  unsigned farms{};
  double overviewMs{};
  explicit CityModel(Plan, const std::filesystem::path &edits = {},
                     bool standalone = true);
};
struct GeometryPage {
  Mesh mesh;
  unsigned proxies{}, facades{}, plots{}, trees{};
  double parcelMs{}, buildingMs{}, meshMs{};
};
GeometryPage geometry(const CityModel &, const Selection &);
// The chart uses rays from the planet center. Convert the chart and height
// to the actual curved planet, in the same tangent basis as the camera.
glm::dvec3 project(const Plan &, Point, double height);
Point chart(const Plan &, glm::dvec3 up);
size_t meshBytes(const Mesh &);
} // namespace omg::city::metro
