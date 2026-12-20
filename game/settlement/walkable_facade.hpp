#pragma once
#include "game/settlement/walkable_plan.hpp"
#include "engine/settlement/city_style.hpp"

namespace omg::settlement::walkable {
enum class Finish { Masonry, Trim, Roof, Window, Storefront, Patio, Door, CafeSign, StoreSign,
                    ResidenceSign, OfficeSign, Wood, Stone };
struct FacadePart { Point center, half; Finish finish; bool awning{}; };
// Local to parcel origin and yaw, Z is up. These are visual meshes only.
std::vector<FacadePart> exterior(const Parcel&);
city::CityStyle facadeStyle(const Parcel&, city::Id place);
city::Lettering lettering(const Parcel&, city::Id place, Finish sign);
std::vector<FacadePart> exterior(const Parcel&, city::Id place);
}
