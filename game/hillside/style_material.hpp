#pragma once
#include "game/hillside/style.hpp"
#include "engine/settlement/furnishing_items.hpp"

namespace omg::hillside::design {
using city::home::Finish;
using namespace city::home::craft;
using Vec = city::home::Vec;

struct Palette {
  std::string_view id;
  Paint wall, roof, frame, wood, floor, textile, accent, outdoor;
};
inline constexpr std::array<Palette, 3> library{{
    {"urban_modern", {{.81,.80,.76},Finish::Plaster,.78},
     {{.081,.083,.092},Finish::Stone,.76}, {{.024,.028,.032},Finish::Steel,.38},
     {{.19,.073,.031},Finish::Walnut,.51}, {{.63,.46,.28},Finish::Parquet,.49},
     {{.38,.44,.43},Finish::Linen,.86}, {{.70,.255,.084},Finish::Linen,.78},
     {{.24,.28,.27},Finish::Linen,.74}},
    {"rural_cabin", {{.58,.274,.102},Finish::Oak,.72},
     {{.066,.093,.08},Finish::Brushed,.55}, {{.44,.214,.072},Finish::Walnut,.5},
     {{.35,.134,.04},Finish::Oak,.61}, {{.405,.204,.083},static_cast<Finish>(24),.56},
     {{.72,.608,.436},Finish::Linen,.91}, {{.15,.245,.127},Finish::Linen,.88},
     {{.56,.27,.084},Finish::Linen,.74}},
    {"coastal_villa", {{.91,.816,.62},Finish::Plaster,.86},
     {{.68,.577,.426},Finish::Stone,.76}, {{.14,.44,.61},Finish::Lacquer,.47},
     {{.63,.36,.146},Finish::Oak,.62}, {{.73,.698,.612},static_cast<Finish>(25),.37},
     {{.804,.777,.67},Finish::Linen,.87}, {{.081,.352,.454},Finish::Linen,.81},
     {{.052,.263,.459},Finish::Linen,.86}}
}};
inline const Palette &palette(StylePack pack) {
  return library.at(static_cast<std::size_t>(pack));
}
inline Paint paint(StylePack pack, std::string_view tag) {
  const auto &p = palette(pack);
  if (tag == "extwall") return p.wall;
  if (tag == "floor") return p.floor;
  if (tag == "glazing" || tag == "glass")
    return {{.57,.748,.818},Finish::Glass,.19};
  if (tag == "terrace") return pack == StylePack::CoastalVilla ?
      Paint{{.83,.71,.53},Finish::Tile,.68} : Paint{{.43,.28,.16},Finish::Parquet,.65};
  if (tag == "rail" || tag == "trim" || tag == "frame") return p.frame;
  if (tag == "innerwall") return {{.855,.807,.709},Finish::Plaster,.87};
  if (tag == "foundation" || tag == "path" || tag == "stair")
    return {{.37,.325,.274},Finish::Stone,.89};
  if (tag == "roof") return p.roof;
  if (tag == "handle" || tag == "brass") return brass;
  if (tag == "metal" || tag == "steel") return steel;
  return p.wood;
}
} // namespace omg::hillside::design
