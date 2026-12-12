#include "tools/metropolitan_export.hpp"
#include "engine/settlement/metro/detail.hpp"
#include "tools/metropolitan_page.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <numbers>

namespace omg::city::metro {
namespace {
using Output = std::ostream;
constexpr double km2 = 1'000'000.;
constexpr unsigned sectors = unsigned(Sector::Count);

auto secondary(const Plan &p) {
  return std::ranges::count(p.centers, true, &Center::secondary);
}

// Identifiers are decimal strings: JavaScript numbers cannot hold 64-bit keys.
// All labels come from the engine's enum tables or the checked study registry.
void totals(Output &out, const Totals &t) {
  out << R"({"buildings":)" << t.buildings << R"(,"footprint_m2":)"
      << t.footprint << R"(,"floor_area_m2":)" << t.floors
      << R"(,"public_space_m2":)" << t.publicSpace << R"(,"services":)"
      << t.services << R"(,"residents":)" << t.assigned.residents
      << R"(,"resident_capacity":)" << t.capacity.residents << R"(,"jobs":)"
      << t.assigned.employment() << R"(,"job_capacity":)"
      << t.capacity.employment() << R"(,"sectors":[)";
  for (unsigned i = 0; i < sectors; ++i) {
    if (i)
      out << ',';
    out << R"({"sector":")" << name(Sector(i)) << R"(","assigned":)"
        << t.assigned.jobs[i] << R"(,"capacity":)" << t.capacity.jobs[i] << '}';
  }
  out << "]}";
}

void gradient(Output &out, const Gradient &g) {
  out << R"({"contacts":)" << g.contacts << R"(,"mean":)" << g.mean
      << R"(,"p95":)" << g.p95 << R"(,"maximum":)" << g.maximum << '}';
}
void summary(Output &out, const Report &report) {
  const auto &p = report.plan;
  const auto &c = p.continuity;
  const auto &t = p.ms;
  out << R"({"schema":1,"study":")" << report.scenario << R"(","metro_id":")"
      << p.id << R"(","revision":")" << p.revision << R"(","source_plan":")"
      << p.source << R"(","profile_id":")" << p.profile << R"(","identity":")"
      << city::name(p.policy.identity) << R"(","seed":")" << p.world.seed
      << R"(","generator":)" << p.generator << R"(,"planet_radius_m":)"
      << p.world.radius << R"(,"region":)" << p.place.region
      << R"(,"place_id":")" << p.place.id << R"(","place_residents":)"
      << p.place.residents << R"(,"place_jobs":)" << p.place.jobs
      << R"(,"core_offset_m":)"
      << planet::arcDistance(p.place.up, p.up(p.cells[p.core].center),
                             p.world.radius)
      << R"(,"floor_fit":{"housing":)" << p.housingScale
      << R"(,"workplace":)" << p.workplaceScale << R"(,"infill":)" << p.infill
      << R"(},"initial_target_km2":)" << p.initialTarget << R"(,"scale":")"
      << name(p.scale) << R"(","budget_km2":{)"
      << R"("built":)" << p.budget.target << R"(,"development":)"
      << p.budget.development << R"(,"jurisdiction":)" << p.budget.jurisdiction
      << R"(},"area_km2":{"built":)" << c.built / km2 << R"(,"main":)"
      << c.main / km2 << R"(,"largest_dry":)" << c.largestDry / km2
      << R"(,"development":)" << c.development / km2 << R"(,"jurisdiction":)"
      << c.jurisdiction / km2 << R"(,"protected":)" << c.protectedArea / km2
      << R"(,"water":)" << c.water / km2 << R"(,"farmland":)"
      << c.farmland / km2 << R"(,"cropland":)" << c.cropland / km2
      << R"(,"garden":)" << c.garden / km2 << R"(,"woodland":)"
      << c.woodland / km2 << R"(,"public_space":)" << c.publicSpace / km2
      << R"(,"components":[)";
  for (size_t i = 0; i < c.componentAreas.size(); ++i) {
    if (i)
      out << ',';
    out << c.componentAreas[i] / km2;
  }
  std::array<Id, unsigned(StreetClass::Ramp) + 1> classes{};
  std::array<double, unsigned(Space::Sports) + 1> publicAreas{};
  for (const auto &e : p.streets)
    ++classes.at(unsigned(e.kind));
  for (const auto &b : p.blocks)
    if (b.space != Space::None)
      publicAreas.at(unsigned(b.space)) += b.area;
  const auto &rural = p.budget.rural;
  constexpr std::array basis{"model", "survey", "protection_and_orchards"};
  out << R"(]},"rural_reference":{"basis":")" << basis.at(unsigned(rural.basis))
      << '"';
  if (rural.basis != RuralBasis::Model) {
    out << R"(,"year":)" << rural.year << R"(,"cropland_km2":)"
        << rural.cropland << R"(,"garden_km2":)" << rural.garden
        << R"(,"paddy_preference":)" << rural.paddyShare
        << R"(,"tea_preference":)" << rural.teaShare;
    if (rural.woodland > 0.)
      out << R"(,"woodland_km2":)" << rural.woodland;
  }
  out << R"(},"farmland_budget_km2":)" << p.farmBudget / km2 << R"(,"crops":[)";
  bool first = true;
  for (unsigned i = 0; i < p.crops.size(); ++i) {
    auto &crops = p.crops[i];
    if (!crops.plots)
      continue;
    if (!first)
      out << ',';
    first = false;
    out << R"({"crop":")" << city::name(Crop(i)) << R"(","plots":)"
        << crops.plots << R"(,"planted_km2":)" << crops.area / km2
        << R"(,"irrigation_l_day":)" << crops.irrigation << '}';
  }
  out << R"(],"street_segments":{)";
  for (unsigned i = 0; i < classes.size(); ++i) {
    if (i)
      out << ',';
    out << '"' << name(StreetClass(i)) << R"(":)" << classes[i];
  }
  out << R"(},"public_space_km2":{)";
  for (unsigned i = 1; i < publicAreas.size(); ++i) {
    if (i > 1)
      out << ',';
    out << '"' << name(Space(i)) << R"(":)" << publicAreas[i] / km2;
  }
  out << R"(},"counts":{"districts":)" << p.districts.size() << R"(,"centers":)"
      << p.centers.size() << R"(,"secondary_centers":)" << secondary(p)
      << R"(,"built_neighborhoods":)"
      << std::ranges::count_if(p.cells, &Neighborhood::built) << R"(,"blocks":)"
      << p.blocks.size() << R"(,"nodes":)" << p.nodes.size() << R"(,"streets":)"
      << p.streets.size() << R"(,"bridges":)" << c.bridges << R"(,"ramps":)"
      << c.ramps << R"(,"rail_reservations":)"
      << std::ranges::count(p.streets, true, &Street::railReserve)
      << R"(,"transit_segments":)"
      << std::ranges::count(p.streets, true, &Street::transit)
      << R"(,"freight_segments":)"
      << std::ranges::count(p.streets, true, &Street::freight)
      << R"(,"farm_tracks":)"
      << std::ranges::count(p.streets, true, &Street::farmTrack)
      << R"(,"satellite_cells":)"
      << std::ranges::count(p.cells, Pattern::Satellite, &Neighborhood::pattern)
      << R"(,"village_cells":)"
      << std::ranges::count(p.cells, Pattern::Village, &Neighborhood::pattern)
      << R"(,"farm_cells":)"
      << std::ranges::count(p.cells, Pattern::Farm, &Neighborhood::pattern)
      << R"(},"continuity":{"dry_components":)" << c.dryComponents
      << R"(,"main_components":)" << c.mainComponents
      << R"(,"road_components":)" << c.roadComponents
      << R"(,"unreachable_centers":)" << c.unreachableCenters
      << R"(,"disconnected_blocks":)" << c.disconnectedBlocks
      << R"(,"cross_tile_edges":)" << c.crossTileEdges << R"(,"planet_tiles":)"
      << c.planetTiles << R"(,"cross_region_edges":)" << c.crossRegionEdges
      << R"(,"nearest_center_m":)" << c.nearestCenter
      << R"(,"farthest_center_m":)" << c.farthestCenter << R"(,"core_density":)"
      << c.coreDensity << R"(,"fringe_density":)" << c.fringeDensity
      << R"(,"road_length_km":)" << c.roadLength / 1000.
      << R"(,"farm_track_km":)" << c.farmTrackLength / 1000.
      << R"(,"unreachable_fields":)" << c.unreachableFields
      << R"(,"farm_haul_m":)";
  gradient(out, c.farmHaul);
  out << R"(,"adjacent_share":)" << c.adjacentShare
      << R"(,"incomplete_frontages":)" << c.incompleteFrontages
      << R"(,"adjacent_density_delta":)";
  gradient(out, c.adjacentDensity);
  out << R"(,"district_density_delta":)";
  gradient(out, c.districtDensity);
  out << R"(,"within_density_delta":)";
  gradient(out, c.withinDensity);
  out << R"(,"within_height_delta_m":)";
  gradient(out, c.withinHeight);
  out << R"(,"district_height_delta_m":)";
  gradient(out, c.districtHeight);
  out << R"(,"core_height_delta_m":)";
  gradient(out, c.coreHeight);
  out << R"(,"within_far_delta":)";
  gradient(out, c.withinFar);
  out << R"(,"district_far_delta":)";
  gradient(out, c.districtFar);
  out << R"(},"timing_ms":{"survey":)" << t.survey << R"(,"growth":)"
      << t.growth << R"(,"districts":)" << t.districts << R"(,"roads":)"
      << t.roads << R"(,"parcels":)" << t.parcels << R"(,"buildings":)"
      << t.buildings << R"(,"analysis":)" << t.analysis << R"(,"planning":)"
      << t.total() << R"(,"wall_including_global":)" << report.wallMs
      << R"(},"planning_peak_rss_kib":)" << report.peakKiB << R"(,"totals":)";
  totals(out, p.totals);
  auto method = [&](double request) {
    return !request                      ? "model"
           : report.scenario == "global" ? "user"
                                         : "reference";
  };
  auto &r = report.requested;
  out << R"(,"budget_source":{"built":")" << method(r.target)
      << R"(","development":")" << method(r.development)
      << R"(","jurisdiction":")" << method(r.jurisdiction) << R"("})";
  if (report.scenario != "global") {
    const auto &ref = study(report.scenario);
    if (ref.catchment)
      out << R"(,"reference_population":)" << ref.catchment;
    if (ref.referenceUrbanPercent)
      out << R"(,"reference_urban_percent":)" << *ref.referenceUrbanPercent;
  }
  auto &route = report.journey;
  out << R"(,"external_route":)";
  if (route.legs.empty())
    out << "null";
  else
    out << R"({"center_id":")" << route.center << R"(","start_node":")"
        << route.departure << R"(","destination":")" << route.destination
        << R"(","region":)" << route.region << R"(,"meters":)" << route.meters
        << R"(,"seconds":)" << route.seconds << R"(,"segments":)"
        << route.legs.size() << '}';
  out << '}';
}

void districts(Output &out, const Plan &p) {
  out << "district_id,role,center_id,area_km2,density,neighborhoods,streets,"
         "buildings,"
         "footprint_m2,floor_area_m2,public_space_m2,services,residents,"
         "resident_capacity,jobs,job_capacity";
  for (unsigned i = 0; i < sectors; ++i)
    out << ',' << name(Sector(i)) << "_jobs," << name(Sector(i)) << "_capacity";
  out << '\n';
  for (const auto &d : p.districts) {
    const auto &t = d.totals;
    out << d.id << ',' << name(d.role) << ',' << p.centers.at(d.center).id
        << ',' << d.area / km2 << ',' << d.density << ',' << d.cells.size()
        << ',' << d.streets << ',' << t.buildings << ',' << t.footprint << ','
        << t.floors << ',' << t.publicSpace << ',' << t.services << ','
        << t.assigned.residents << ',' << t.capacity.residents << ','
        << t.assigned.employment() << ',' << t.capacity.employment();
    for (unsigned i = 0; i < sectors; ++i)
      out << ',' << t.assigned.jobs[i] << ',' << t.capacity.jobs[i];
    out << '\n';
  }
}

void centers(Output &out, const Plan &p) {
  out << "center_id,role,secondary,district_id,cell_id,east_m,north_m,latitude_"
         "deg,longitude_deg,influence_m\n";
  for (const auto &c : p.centers) {
    const auto &cell = p.cells.at(c.cell);
    auto ll = planet::angles(p.up(cell.center)) * (180. / std::numbers::pi);
    out << c.id << ',' << name(c.role) << ',' << c.secondary << ','
        << p.districts.at(c.district).id << ',' << cell.id << ','
        << cell.center.x << ',' << cell.center.y << ',' << ll.x << ',' << ll.y
        << ',' << c.influence << '\n';
  }
}

void boundaries(Output &out, const Plan &p) {
  out << "layer,id,start_east_m,start_north_m,end_east_m,end_north_m\n";
  auto edges = [&](std::string_view layer, Id id, const auto &segments) {
    for (auto [a, b] : segments)
      out << layer << ',' << id << ',' << a.x << ',' << a.y << ',' << b.x << ','
          << b.y << '\n';
  };
  edges("jurisdiction", p.id, p.boundary);
  edges("development", p.id, p.developmentBoundary);
  for (const auto &d : p.districts)
    edges("district", d.id, d.boundary);
}

template <class T, class F>
void array(Output &out, const std::vector<T> &items, F emit) {
  out << '[';
  bool first = true;
  for (const auto &item : items) {
    if (!first)
      out << ',';
    first = false;
    emit(item);
  }
  out << ']';
}

// Only the Canvas display stream rounds coordinates to metres. Area and
// capacity values in the report and raw boundary tables retain full precision.
void page(Output &out, const Report &report) {
  const auto &p = report.plan;
  out << pageHead << R"({"summary":)";
  summary(out, report);
  auto xy = [&](Point a) {
    out << std::lround(a.x) << ',' << std::lround(a.y);
  };
  auto line = [&](const Segment &s) {
    out << '[';
    xy(s[0]);
    out << ',';
    xy(s[1]);
    out << ']';
  };
  out << R"(,"jurisdiction":)";
  array(out, p.boundary, line);
  out << R"(,"development":)";
  array(out, p.developmentBoundary, line);
  out << R"(,"districts":)";
  array(out, p.districts, [&](const District &d) {
    out << R"({"id":")" << d.id << R"(","role":)" << unsigned(d.role)
        << R"(,"area":)" << d.area / km2 << R"(,"density":)" << d.density
        << R"(,"streets":)" << d.streets << R"(,"totals":)";
    totals(out, d.totals);
    out << R"(,"edge":)";
    array(out, d.boundary, line);
    out << '}';
  });
  out << R"(,"centers":)";
  array(out, p.centers, [&](const Center &c) {
    out << '[';
    xy(p.cells.at(c.cell).center);
    out << ',' << unsigned(c.role) << ',' << c.district << ',' << c.secondary
        << ']';
  });
  out << R"(,"cells":[)";
  bool first = true;
  for (const auto &n : p.cells) {
    if (n.pattern == Pattern::Outside && n.terrain != GroundType::Ocean)
      continue;
    if (!first)
      out << ',';
    first = false;
    out << '[';
    for (auto q : n.corners) {
      xy(q);
      out << ',';
    }
    out << (n.district == none ? -1 : int(n.district)) << ','
        << unsigned(n.terrain) << ',' << unsigned(n.pattern) << ','
        << n.development << ',' << std::lround(n.area) << ','
        << std::lround(n.density * 1000.) << ',' << n.totals.buildings << ','
        << n.totals.assigned.residents << ',' << n.totals.assigned.employment()
        << ',' << unsigned(n.rural) << ',' << std::lround(n.canopy * 1000.f)
        << ']';
  }
  out << R"(],"nodes":)";
  array(out, p.nodes, [&](const Node &n) {
    out << '[';
    xy(n.point);
    out << ']';
  });
  out << R"(,"blocks":)";
  array(out, p.blocks, [&](const Block &b) {
    out << '[';
    for (auto node : b.nodes)
      out << node << ',';
    out << std::lround(b.area) << ',' << b.buildings << ','
        << std::lround(b.coverage * 1000.) << ',' << unsigned(b.space) << ','
        << std::lround(b.density * 1000.) << ',' << std::lround(b.meanHeight)
        << ',' << unsigned(b.use) << ']';
  });
  out << R"(,"roads":)";
  array(out, p.streets, [&](const Street &s) {
    const bool bridge = s.crossing == Crossing::RiverBridge ||
                        s.crossing == Crossing::ValleyBridge;
    unsigned flags = bridge + 2 * s.transit + 4 * s.railReserve +
                     8 * s.freight + 16 * (s.crossing == Crossing::Tunnel) +
                     32 * s.farmTrack;
    out << '[' << s.a << ',' << s.b << ',' << unsigned(s.kind) << ',' << flags
        << ']';
  });
  out << '}' << pageTail;
}
} // namespace

void printSummary(Output &out, const Report &report) {
  const auto &p = report.plan;
  const auto &c = p.continuity;
  const auto &t = p.totals;
  out << std::setprecision(12) << "study=" << report.scenario
      << " metro_id=" << p.id << " revision=" << p.revision
      << " generator=" << p.generator << " seed=" << p.world.seed
      << " region=" << p.place.region << " place=" << p.place.id
      << " scale=" << name(p.scale) << "\ntarget_km2=" << p.budget.target
      << " built_km2=" << c.built / km2 << " main_km2=" << c.main / km2
      << " largest_dry_km2=" << c.largestDry / km2
      << " development_km2=" << c.development / km2
      << " jurisdiction_km2=" << c.jurisdiction / km2
      << "\npublic_space_km2=" << c.publicSpace / km2
      << " water_km2=" << c.water / km2 << " farmland_km2=" << c.farmland / km2
      << " cropland_km2=" << c.cropland / km2
      << " garden_km2=" << c.garden / km2
      << " woodland_km2=" << c.woodland / km2
      << " protected_km2=" << c.protectedArea / km2
      << "\ndistricts=" << p.districts.size() << " centers=" << p.centers.size()
      << " secondary_centers=" << secondary(p) << " blocks=" << p.blocks.size()
      << " buildings=" << t.buildings << " core_density=" << c.coreDensity
      << " fringe_density=" << c.fringeDensity
      << "\ndistrict_density_delta_p95=" << c.districtDensity.p95
      << " district_height_delta_p95_m=" << c.districtHeight.p95
      << " district_far_delta_p95=" << c.districtFar.p95
      << "\ndry_components=" << c.dryComponents
      << " main_components=" << c.mainComponents
      << " road_components=" << c.roadComponents
      << " unreachable_centers=" << c.unreachableCenters
      << " disconnected_blocks=" << c.disconnectedBlocks
      << "\nfarm_track_km=" << c.farmTrackLength / 1000.
      << " farm_haul_p95_m=" << c.farmHaul.p95
      << " unreachable_fields=" << c.unreachableFields
      << "\nstreets=" << p.streets.size() << " road_km=" << c.roadLength / 1000.
      << " bridges=" << c.bridges << " ramps=" << c.ramps
      << " planet_tiles=" << c.planetTiles
      << " cross_tile_edges=" << c.crossTileEdges
      << " cross_region_edges=" << c.crossRegionEdges
      << "\nresidents=" << t.assigned.residents
      << " resident_capacity=" << t.capacity.residents
      << " jobs=" << t.assigned.employment()
      << " job_capacity=" << t.capacity.employment();
  for (unsigned i = 0; i < sectors; ++i)
    out << ' ' << name(Sector(i)) << "_jobs=" << t.assigned.jobs[i];
  out << "\nplanning_ms=" << p.ms.total() << " survey_ms=" << p.ms.survey
      << " growth_ms=" << p.ms.growth << " districts_ms=" << p.ms.districts
      << " roads_ms=" << p.ms.roads << " parcels_ms=" << p.ms.parcels
      << " buildings_ms=" << p.ms.buildings << " analysis_ms=" << p.ms.analysis
      << " wall_including_global_ms=" << report.wallMs
      << " peak_rss_KiB=" << report.peakKiB << '\n';
}

void writeAtlas(const std::filesystem::path &directory, const Report &report) {
  std::filesystem::create_directories(directory);
  if (!std::filesystem::is_empty(directory))
    throw std::runtime_error("atlas requires a new or empty directory");
  auto save = [&](const char *file, auto write) {
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(directory / file, std::ios::out | std::ios::noreplace);
    out.imbue(std::locale::classic());
    out.precision(17);
    write(out);
    out.close();
  };
  save("summary.json", [&](Output &out) {
    summary(out, report);
    out << '\n';
  });
  save("districts.csv", [&](Output &out) { districts(out, report.plan); });
  save("centers.csv", [&](Output &out) { centers(out, report.plan); });
  save("boundaries.csv", [&](Output &out) { boundaries(out, report.plan); });
  save("access.csv", [&](Output &out) {
    out << "edge_id,from_node,to_node,corridor_id,kind,meters,ramp,transfer\n";
    for (auto &e : report.journey.legs)
      out << e.id << ',' << e.from << ',' << e.to << ',' << e.corridor << ','
          << e.road << ',' << e.meters << ',' << e.ramp << ',' << e.transfer
          << '\n';
  });
  save("farm_routes.csv", [&](Output &out) {
    auto &p = report.plan;
    out << "cell_id,next_cell_id,market_cell_id,from_node,to_node,street_1,"
           "street_2,street_3,street_4,meters,field_km2\n";
    for (auto &leg : p.farmLegs) {
      auto &c = p.cells[leg.cell];
      auto &d = p.cells[c.farmParent];
      out << c.id << ',' << d.id << ','
          << (c.farmService == none ? 0 : p.cells[c.farmService].id) << ','
          << p.nodes[c.node].id << ',' << p.nodes[d.node].id;
      double length = 0.;
      for (auto i : leg.streets) {
        auto &s = p.streets[i];
        auto &a = p.nodes[s.a], &b = p.nodes[s.b];
        length += std::hypot(
            planet::arcDistance(p.up(a.point), p.up(b.point), p.world.radius),
            a.elevation - b.elevation);
        out << ',' << s.id;
      }
      out << ',' << length << ','
          << (c.pattern == Pattern::Farmland ? c.area / km2 : 0.) << '\n';
    }
  });
  save("core_lots.csv", [&](Output &out) {
    auto &p = report.plan;
    out << "parcel_id,building_id,block_id,street_id,x_m,y_m,floors,height_m\n";
    auto page = generate(p, p.core);
    for (auto &lot : page.lots)
      out << lot.id << ',' << lot.building.id << ',' << p.blocks[lot.block].id
          << ',' << p.streets[lot.street].id << ',' << lot.building.entrance.x
          << ',' << lot.building.entrance.y << ',' << lot.building.floors << ','
          << lot.building.height << '\n';
  });
  save("index.html", [&](Output &out) { page(out, report); });
}
} // namespace omg::city::metro
