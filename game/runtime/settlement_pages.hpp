#pragma once
#include "engine/renderer/render_world.hpp"
#include "engine/settlement/stream.hpp"
#include <set>
namespace omg::city {
// Ownership uses half-open east/north cells. Neighbours share the full logical
// graph, even when only one side's geometry is resident.
class Pages {
  using Cell = std::pair<int, int>;
  struct Page {
    Pavement roads;
    Mesh distant;
    std::vector<unsigned> homes;
  };
  struct Entry {
    std::optional<ResourceHandle<Page>> task;
    std::shared_ptr<const Page> page;
    std::map<Id, Geometry> near;
  };
  ResourceManager &catalog_;
  std::string key_;
  std::set<Cell> cells_;
  std::map<Cell, Entry> active_;
  static Cell owner(Point);
  static Page generate(const Snapshot &, Cell);
  void release(Entry &);

public:
  explicit Pages(ResourceManager &catalog) : catalog_(catalog) {}
  Pages(const Pages &) = delete;
  ~Pages();
  void init(const Snapshot &, std::string);
  bool draw(Frame &, const Lease &, bool buildings);
};
} // namespace omg::city
