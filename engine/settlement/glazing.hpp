#pragma once
#include "engine/settlement/model.hpp"

namespace omg::city {
// mesh.frag decodes the integer magnitude minus one. Bits 0-1 select
// coating, 2 office, 3 patio, 4 modeled frame, 5 shop, 6 lobby on physical panes. On proxy walls,
// bits 3/4 describe stagger and fins, and bits 6+ count balcony bays.
inline constexpr unsigned patioGlass = 8, modeledFrame = 16, lobbyGlass = 64;
constexpr float glassTag(Use use, unsigned coating, unsigned features = 0) {
    const unsigned program = use == Use::Office ? 4 : use == Use::Shop ? 32 : 0;
    return -float(1 + (program | features | coating));
}
// Only street displays carry the merchandise bit. Ordinary punched lights
// in an upper storey or a stockroom have the neutral residential coating.
constexpr float surveyedGlass(Use use, double sill, unsigned coating, unsigned features = 0) {
    return glassTag(use == Use::Shop && sill >= .60 ? Use::House : use, coating, features);
}
}
