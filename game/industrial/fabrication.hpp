#pragma once
#include "game/industrial/models.hpp"
namespace omg::industrial::shop {
inline constexpr Finish inox{{.56, .57, .58}, Surface::Brushed},
    iron{{.238, .211, .192}, Surface::Patina},
    rust{{.466, .23, .108}, Surface::Patina},
    edge{{.198, .218, .236}, Surface::Brushed},
    safety{{.86, .48, .048}, Surface::Enamel},
    oxide{{.39, .244, .202}, Surface::Ore};
V radial(V axis, double angle);
void rim(Tooling &, Finish, V center, V axis, double major, double minor,
         int segments = 40);
void flange(Tooling &, V center, V axis, double radius, int bolts,
            Finish = inox);
void valve(Tooling &, V center, double radius);
void dial(Tooling &, V center, double radius, double reading);
void hose(Tooling &, Finish, V start, V control, V end, double radius,
          bool braided = false);
void dome(Tooling &, Finish, V center, double radius, double rise);
void triangle(Tooling &, Finish, V, V, V, V outward);
void quad(Tooling &, Finish, V, V, V, V, V outward);
void ladder(Tooling &, V base, double width, double height);
void rail(Tooling &, V start, V end, double height, Finish = safety);
void motor(Tooling &, V foot, double radius, double height);
} // namespace omg::industrial::shop
