#pragma once
#include "game/settlement/walkable_plan.hpp"

namespace omg::settlement::walkable {
enum class Finish { Masonry, Trim, Roof, Window, Storefront, Patio, Door, CafeSign, StoreSign,
                    ResidenceSign, OfficeSign, Wood, Stone };
struct FacadePart { Point center, half; Finish finish; };
// Local to parcel origin and yaw, Z is up. These are visual meshes only.
std::vector<FacadePart> exterior(const Parcel&);
}
