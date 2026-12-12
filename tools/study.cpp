#include "engine/settlement/access.hpp"
#include "engine/settlement/envelope.hpp"
#include "engine/settlement/regional_stream.hpp"
#include "engine/settlement/scenarios.hpp"
#include "tools/civilization.hpp"
#include "tools/study_maps.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <sys/resource.h>
namespace omg::city {
void studyReport(const Study &test, const std::filesystem::path &dest) {
  using Clock = std::chrono::steady_clock;
  auto begin = Clock::now();
  auto base = std::make_shared<GlobalPlan>(planSettlements(test.config()));
  auto &plan = *base;
  auto duration = [](auto start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start)
        .count();
  };
  double global = duration(begin);
  Request r{};
  r.config = localStudy(test, plan);
  r.deferPavement = true;
  auto &cfg = r.config;
  TaskSystem workers(2);
  ResourceManager catalog(workers);
  auto regionalStart = Clock::now();
  RegionalStream stream(catalog, base);
  stream.request(test.region, 25000.);
  auto page = stream.wait().page;
  if (!page || page->profile.id != plan.regions.at(test.region).id)
    throw std::runtime_error("unmatched regional detail");
  auto regional = duration(regionalStart);
  auto start = Clock::now();
  stream.request(test.region, 0., r);
  auto lease = stream.wait().local;
  auto latency = duration(start);
  const auto &s = *lease;
  auto access = page->access;
  if (!s.graph.edges.empty()) {
    auto gate = access.attach(cfg.settlement, s.graph,
                              s.site.candidates.at(*s.site.chosen).up);
    if (access.route(cfg.settlement, gate).nodes.empty())
      throw std::runtime_error("disconnected local road gateway");
  }
  std::filesystem::create_directories(dest);
  auto file = [&](const char *name) {
    std::ofstream f;
    f.exceptions(std::ios::failbit | std::ios::badbit);
    f.open(dest / name);
    f.precision(14);
    return f;
  };
  auto zones = file("zones.csv");
  zones
      << "zone,parent,block,use,subtype,area_m2,separation_m,conflict,reason\n";
  double green = 0, industry = 0, commercial = 0;
  for (auto &z : s.zones) {
    if (z.use == Land::Green)
      green += z.area;
    if (z.use == Land::Industrial)
      industry += z.area;
    if (z.use == Land::Commercial)
      commercial += z.area;
    zones << z.id << ',' << z.parent << ',' << z.block << ',' << name(z.use)
          << ',' << z.subtype << ',' << z.area << ',' << z.buffer << ','
          << z.constraint << ",\"" << z.reason << "\"\n";
  }
  zones.close();
  auto farms = file("fields.csv");
  farms << "farm,field,crop,practice,terrace,corners,area_m2,suitability,"
           "delivered_L_day\n";
  double planted = 0;
  for (auto &f : s.fields) {
    if (f.practice != Practice::Fallow)
      planted += f.area;
    farms << f.farm << ',' << f.id << ',' << name(f.crop) << ','
          << int(f.practice) << ',' << f.terrace << ',' << f.boundary.size()
          << ',' << f.area << ',' << f.suitability << ',' << f.irrigation
          << '\n';
  }
  farms.close();
  auto shells = file("buildings.csv");
  shells << "building,parcel,use,floors,height_m,orientation,entrance_x,"
            "entrance_y,windows,structure,cladding,utilities\n";
  unsigned towers = 0;
  for (auto &b : s.buildings) {
    towers += b.floors >= 12;
    auto shell = envelope(b, s.utilities);
    shells << b.id << ',' << b.parcel << ',' << unsigned(b.use) << ','
           << shell.floors.size() << ',' << b.height << ',' << b.orientation
           << ',' << b.entrance.x << ',' << b.entrance.y << ','
           << shell.windows.size() << ',' << unsigned(shell.structure) << ','
           << unsigned(shell.cladding) << ','
           << std::ranges::count_if(shell.services,
                                    [](auto &a) { return a.has_value(); })
           << '\n';
  }
  shells.close();
  auto plants = file("plants.csv");
  plants << "plant,building,zone,freight,treatment,water_m3_h,power_kW,sewage_"
            "m3_h,treated_m3_h,buffer_m,operational,reason\n";
  for (auto &q : s.plants)
    plants << q.id << ',' << q.building << ',' << q.zone << ',' << q.freight
           << ',' << q.treatment << ',' << q.water.served << ','
           << q.power.served << ',' << q.drain.served << ',' << q.treated << ','
           << q.buffer << ',' << q.operational << ",\"" << q.reason << "\"\n";
  plants.close();
  auto &m = plan.ms;
  auto &l = s.ms;
  rusage stats{};
  getrusage(RUSAGE_SELF, &stats);
  auto record = file("study.csv");
  record << "key,plan,region,layout,centers,places,links,roads,buildings,"
            "highrise,plants,green_m2,industry_m2,commerce_m2,local_residents,"
            "offsite,fields,planted_m2,irrigation_L_day,global_ms,climate_ms,"
            "classification_ms,population_ms,placement_ms,land_ms,routing_ms,"
            "structures_ms,agronomy_ms,access_ms,stream_ms,survey_ms,road_ms,"
            "blocks_ms,lots_ms,buildings_ms,utilities_ms,farm_ms,irrigation_ms,"
            "peak_KiB\n";
  record << test.key << ',' << plan.id << ',' << test.region << ','
         << s.site.layout.id << ',' << plan.centers.size() << ','
         << plan.places.size() << ',' << stream.network().links.size() << ','
         << s.graph.edges.size() << ',' << s.buildings.size() << ',' << towers
         << ',' << s.plants.size() << ',' << green << ',' << industry << ','
         << commercial << ',' << s.residents << ',' << s.offsite << ','
         << s.fields.size() << ',' << planted << ',' << s.irrigation.delivered
         << ',' << global << ',' << m.climate << ',' << m.classification << ','
         << m.population << ',' << m.placement << ',' << m.land << ','
         << m.routing << ',' << m.structures << ',' << m.agronomy << ','
         << regional << ',' << latency << ',' << l.survey << ',' << l.roads
         << ',' << l.blocks << ',' << l.parcels << ',' << l.buildings << ','
         << l.utilities << ',' << l.farms << ',' << l.irrigation << ','
         << stats.ru_maxrss << '\n';
  record.close();
  writeStudyMaps(dest, test, plan, cfg, s);
  std::cout << test.key << " plan=" << plan.id << " layout=" << s.site.layout.id
            << " fields=" << s.fields.size()
            << " buildings=" << s.buildings.size()
            << " industrial=" << s.plants.size() << " latency_ms=" << latency
            << '\n';
}
} // namespace omg::city
