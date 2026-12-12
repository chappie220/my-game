#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <sys/resource.h>
using namespace omg::city;
int main(int argc, char **argv) {
  try {
    if (argc != 2)
      throw std::invalid_argument(
          "usage: omg_settlement_bench village|town|urban|terrain-name");
    std::string name(argv[1]);
    omg::TaskSystem pool(2);
    omg::ResourceManager resources(pool);
    Request r{};
    bool bench = name == "town" || name == "urban" || name == "village";
    r.config = scenario(bench ? "plain" : name);
    if (name == "town") {
      r.config.rings = 2;
      r.config.kind = Kind::Town;
    }
    if (name == "urban") {
      r.config.rings = 4;
      r.config.kind = Kind::Urban;
    }
    std::cout
        << "run,site_ms,survey_ms,road_ms,junction_ms,block_ms,parcel_ms,"
           "building_ms,utility_ms,stream_ms,mesh_ms,peak_rss_KiB,meshes,"
           "edges,junctions,blocks,parcels,buildings,expanded,outer_strips\n";
    for (int k = 0; k < (bench ? 6 : 1); ++k) {
      Stream stream(resources);
      using Clock = std::chrono::steady_clock;
      using Ms = std::chrono::duration<double, std::milli>;
      auto t = Clock::now();
      stream.request(r);
      auto s = stream.wait();
      auto ready = Clock::now();
      auto &m = s->ms;
      size_t count = 0;
      for (auto &b : s->buildings)
        if (!buildingMesh(b, true).indices.empty())
          ++count;
      for (auto mesh : {&s->pavement.streets, &s->pavement.sidewalks,
                        &s->pavement.junctions})
        if (!mesh->indices.empty())
          ++count;
      auto done = Clock::now();
      rusage usage{};
      getrusage(RUSAGE_SELF, &usage);
      auto strips =
          std::ranges::count(s->blocks.blocks, true, &Block::openFrontage);
      std::cout << k << ',' << m.site << ',' << m.survey << ',' << m.roads
                << ',' << m.junctions << ',' << m.blocks << ',' << m.parcels
                << ',' << m.buildings << ',' << m.utilities << ','
                << Ms(ready - t).count() << ',' << Ms(done - ready).count()
                << ',' << usage.ru_maxrss << ',' << count << ','
                << s->graph.edges.size() << ',' << s->graph.intersections.size()
                << ',' << s->blocks.blocks.size() - strips << ','
                << s->parcels.size() << ',' << s->buildings.size() << ','
                << s->graph.expanded << ',' << strips << '\n';
      if (!k) {
        std::cerr
            << "key,east,north,x,y,z,elevation,slope,curvature,temperature,"
               "rain,river,terrain,foundation,water,climate,resources,"
               "transport,flood,slopePenalty,ecology,score,result\n";
        for (auto &a : s->site.candidates) {
          std::cerr.precision(13);
          std::cerr << s->site.layout.id << ',' << a.offset.x << ','
                    << a.offset.y << ',' << a.up.x << ',' << a.up.y << ','
                    << a.up.z << ',' << a.ground.height << ',' << a.ground.slope
                    << ',' << a.ground.curvature << ',' << a.temperature << ','
                    << a.precipitation << ',' << a.river;
          for (auto term : a.terms)
            std::cerr << ',' << term;
          std::cerr << ',' << a.score << ','
                    << (&a == &s->site.candidates[*s->site.chosen] ? "chosen"
                        : a.rejected.empty() ? "lower score"
                                             : a.rejected)
                    << '\n';
        }
      }
    }
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
