#include "engine/architecture/archetypes.hpp"
#include "game/industrial/models.hpp"
namespace omg::industrial {
namespace {
Model shell(const architecture::ArchetypePlan &p) {
  using enum architecture::FacadeBay;
  Tooling b;
  Finish render = {{.61, .589, .54}, Surface::Concrete};
  bool works = p.type.facade == Loading || p.type.facade == Louvre;
  auto cladding = works ? Finish{{.48, .56, .59}, Surface::Rib} : render;
  for (auto &m : p.masses) {
    auto size = m.hi - m.lo, mid = .5 * (m.lo + m.hi);
    b.box(cladding, mid, size);
    b.box(steel, {mid.x, mid.y, m.hi.z + .085},
          {size.x + .25, size.y + .25, .17});
    for (int side : {-1, 1})
      for (unsigned k = 0; k < m.floors; k++) {
        auto h = p.type.storey;
        b.box(tint, {mid.x + side * size.x * .5, mid.y, m.lo.z + (k + .55) * h},
              {.09, size.y * .84, std::min(2.1, h * .52)});
      }
  }
  for (auto &a : p.bays) {
    auto mid = .5 * (a.hi + a.lo), size = a.hi - a.lo;
    b.box(navy, mid - .03 * Y, size + V(.17, .09, .18));
    b.box(a.entrance ? teal : tint, mid - .093 * Y, size + .04 * Y);
    if (size.x > 1.7)
      b.box(silver, mid - .145 * Y, {.065, .066, size.z});
    if (a.entrance || p.type.facade == Balcony)
      b.box(steel,
            {mid.x, mid.y - .45, a.entrance ? a.hi.z + .21 : a.lo.z - .1},
            {size.x + .5, .93, .16});
  }
  for (auto &r : p.roofMembers)
    b.beam(navy, r.from, r.to, r.section, r.section);
  for (auto &r : p.services)
    b.tube(silver, r.from, r.to, r.diameter * .5);
  return b.finish();
}
} // namespace
std::optional<std::pair<const Model *, glm::dmat4>>
TransitModels::frontage(const transport::Plot &lot) {
  auto &a = lot.program();
  auto it = facades.find(a.name);
  if (it == facades.end()) {
    if (!remainingBytes)
      return {};
    auto m = shell(architecture::generateArchetype(a, lot.id));
    std::size_t bytes = 0;
    for (auto &x : m)
      bytes += x.mesh->indices.size() * sizeof(unsigned) +
               x.mesh->vertices.size() * sizeof(x.mesh->vertices[0]);
    if (bytes > remainingBytes) {
      remainingBytes = 0;
      return {};
    }
    remainingBytes -= bytes;
    it = facades.emplace(a.name, std::move(m)).first;
  }
  auto tr = glm::translate(glm::dmat4(1), V(-lot.half, 0));
  // Keep the authored storey height, fitting the plot only in plan.
  return std::pair{
      &it->second,
      glm::scale(tr, V(2. * lot.half / Point(a.width, a.depth), 1))};
}
} // namespace omg::industrial
