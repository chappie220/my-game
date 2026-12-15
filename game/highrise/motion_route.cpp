#include "game/highrise/motion.hpp"
#include "engine/hillside/housing_plan.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::highrise {
namespace {
using P = city::Point;
using Intent = city::home::Intent;
P xy(Point p) { return {p.x, p.y}; }
Point at(P p, double z) { return {p.x, p.y, z}; }
constexpr double dt = 1. / 60.;
} // namespace

bool Motion::travel(std::string_view destination, Observer afterTick) {
    auto &s = scene();
    auto tick = [&](Intent in = {}) {
        step(in, dt);
        if (afterTick) afterTick(*this);
    };
    auto settle = [&](int n = 60) { while (n-- > 0) tick(); };
    auto pose = [&](Point p) {
        settle();
        lookAt(p);
        tick();
        return standing();
    };
    auto move = [&](P to) {
        for (int i = 0; i < 1300; ++i) {
            const auto here = xy(feet()), offset = to - here;
            const auto distance = glm::length(offset);
            if (distance < 1e-5) return true;
            Intent in;
            auto forward = facing();
            in.turn = std::atan2(offset.y, offset.x) - std::atan2(forward.y, forward.x);
            in.tilt = -std::asin(std::clamp(forward.z, -1., 1.));
            in.move.y = std::min(distance / (1.82 * dt), 1.);
            tick(in);
            if (glm::distance(here, xy(feet())) < 1e-8) return false;
        }
        return false;
    };
    auto use = [&](std::size_t i) {
        if (open(i) == 1.) return true;
        const auto &p = s.portals.at(i);
        lookAt(at(xy(p.center), p.center.z + 1.33));
        if (target() != int(i)) return false;
        Intent in;
        in.use = true;
        tick(in);
        settle(51);
        return open(i) == 1.;
    };
    auto fire = [&](int i) {
        auto d = std::ranges::find_if(s.portals, [&](const auto &p) {
            return p.level == i && p.kind == Kind::Fire;
        });
        if (d == s.portals.end()) throw std::logic_error("missing fire door");
        return std::size_t(d - s.portals.begin());
    };
    auto stairs = [&](int lower, bool up) {
        auto origin = xy(s.cores.at(lower).stair);
        std::array<P, 6> waypoints{
            origin + P{0., -2.40}, origin + P{-.65, -2.40},
            origin + P{-.65, 1.}, origin + P{.65, 1.},
            origin + P{.65, -2.40}, origin + P{0., -2.40}
        };
        if (!up) std::ranges::reverse(waypoints);
        if (!use(fire(floor()))) return false;
        for (std::size_t i = 0; i < waypoints.size(); ++i) {
            if (!move(waypoints[i])) return false;
            if (destination == "stairs" && i == 3) return true;
        }
        const int level = up ? lower + 1 : lower;
        return floor() == level && use(fire(level)) && move({origin.x, -.12});
    };

    auto entry = xy(s.entry);
    if (s.mixedUse && (destination == "cafe" || destination == "store")) {
        // Approach each shop from the public sidewalk, never through the
        // residential lobby. Retail geometry inherits makeShop's local axes.
        const bool cafe = destination == "cafe";
        const auto retail = std::ranges::find_if(s.retail, [&](const auto &r) {
            return r.convenience != cafe;
        });
        if (retail == s.retail.end()) return false;
        const auto i = retail->portal;
        const auto *shop = &s.portals.at(i);
        const auto c = xy(shop->center), d = xy(shop->inward);
        const P side{d.y,-d.x};
        if (!move(c - 1.70 * d) || !use(i) || !move(c + 1.50*d)) return false;
        if (cafe)
            return move(c + 1.82*d) && move(c + 1.82*d - 3.43*side) &&
                   pose(at(c + 3.56*d + 1.50*side, 1.29));
        return move(c - 3.53*side + 1.50*d) && move(c - 3.53*side + .54*d) &&
               pose(at(c + 4.70*d + 1.00*side, 1.09));
    }
    if (!move(entry - 1.7 * xy(s.portals.front().inward))) return false;
    if (destination == "entry") return pose(at(entry, 1.39));
    if (s.shopFrontage>=0) {
        const auto in=xy(s.portals.front().inward);
        if (!use(0) || !move(entry+1.50*in)) return false;
        const auto lateral=P{in.y,-in.x};
        if(destination=="stock") {
            if(s.mode!=Mode::Office || s.portals.size()!=2) return false;
            const auto c=xy(s.portals[1].center);
            // Shop-local coordinates: front and rear cross aisles are both
            // part of the public layout, even when the shelves are projected.
            auto local=[&](double x,double y) {
                return entry+(x+.60)*lateral+(y+3.90)*in;
            };
            return move(local(-4.04,-2.40)) && move(local(-4.04,1.41)) &&
                   move(c-.65*in) && use(1) && move(c+.65*in) &&
                   pose(at(c+in,1.4));
        }
        if(s.mode==Mode::Apartment) {
            // From the end of the banquette aisle both the service line and
            // the opposite window-side tables fall in the player's view.
            if(destination=="coffee-pickup") {
                const auto bar=std::ranges::find(s.props,"cafe_bar",&Prop::asset);
                if(bar==s.props.end()) return false;
                const auto c=xy(bar->box.center);
                return move(entry+1.82*in) && move(entry+1.82*in-3.43*lateral) &&
                       move(entry+5.07*in-3.43*lateral) &&
                       move(c-(bar->box.half.y+.69)*in) && pose(at(c,1.32));
            }
            return move(entry+1.82*in) && move(entry+1.82*in-3.43*lateral) &&
                   pose(at(entry+3.56*in+1.50*lateral,1.29));
        }
        return move(entry-3.53*lateral+1.50*in) && move(entry-3.53*lateral+.54*in) &&
               pose(at(entry+4.70*in+1.00*lateral,1.09));
    }
    if (!use(0) || !move(entry + P{0., 1.65})) return false;
    if (destination == "lobby") {
        auto desk = std::ranges::find(s.props, "reception", &Prop::asset);
        const double side = desk != s.props.end() && desk->box.center.x < 0. ? -1. : 1.;
        return move({6.1 * side, -9.35}) && move({6.1 * side, -6.25}) &&
               move({9.35 * side, -6.25}) && pose({side, -4.29, 1.36});
    }
    if (destination == "frontage")
        return move({0., -4.}) && pose({0., -11., 1.48});
    if (!move({0., -.12})) return false;
    if (destination == "elevator" || destination == "inspection") {
        const auto p = s.cores[0].lifts[1];
        if (!move({p.x + .82, p.y - 1.1})) return false;
        lookAt({p.x + .82, p.y - .046, p.z + 1.15});
        if (lift() != 1) return false;
        Intent in;
        in.use = true;
        tick(in);
        if(floor()!=1) return false;
        if(destination=="elevator") return pose({p.x + .82, p.y - .046, altitude(s, 1) + 1.15});
        for(const auto& u:s.units) {
            if(u.level!=1||s.rooms.at(u.rooms.front()).role!=Meeting) continue;
            const auto& portal=s.portals.at(u.portal);
            const auto c=xy(portal.center),dir=xy(portal.inward);
            return move({c.x,-.12})&&move({c.x,0.})&&use(u.portal)&&
                   move(c+dir*.78)&&pose(at(xy(u.center),altitude(s,1)+1.4));
        }
        return false;
    }
    const bool all = destination == "all";
    const bool mixedApartment = s.mixedUse &&
        (destination == "apartment2" || destination == "apartment3");
    const int photoFloor = destination == "apartment2" && mixedApartment ? 1 : 2;
    unsigned visited = 0;
    for (int f = 1; f < s.floors; ++f) {
        if (!stairs(f - 1, true)) return false;
        if (destination == "stairs") return pose({.65, 2.7, altitude(s, 1) + 1.23});
        if (!all && f < photoFloor) continue;
        if (destination == "corridor") {
            auto first = std::ranges::find(s.units, f, &Unit::level);
            if (first == s.units.end()) return false;
            auto &p = s.portals.at(first->portal);
            double x = p.center.x;
            return move({x, -.12}) && use(first->portal) && move({x + 2.55, -.65}) &&
                   pose({x - 3.5, 1.24, altitude(s, f) + 1.43});
        }

        for (const auto &unit : s.units) {
            if (unit.level != f) continue;
            const auto &p = s.portals.at(unit.portal);
            if(destination=="coffee-delivery"&&s.mixedUse)
                return move({p.center.x,-.12})&&move(xy(p.center)-xy(p.inward)*.56)&&
                       pose({p.center.x,p.center.y,p.center.z+1.32});
            const auto &room = s.rooms.at(unit.rooms.front());
            const bool viewing = (p.kind == Kind::Apartment && (destination == "apartment" ||
                 (mixedApartment && p.inward.y < 0.))) ||
                (room.role == OfficeOpen && destination == "office") ||
                (room.role == Meeting && destination == "meeting") ||
                (room.role == Pantry && destination == "pantry");
            if (!all && !viewing) continue;

            const auto c = xy(p.center), dir = xy(p.inward);
            const auto approach = P{c.x, -.12};
            if (!move(approach) || !move({c.x, 0.}) || !use(unit.portal) ||
                !move(c + dir * .93)) return false;
            if (floor() != f || !standing() ||
                std::abs(feet().x - unit.center.x) >= unit.half.x ||
                std::abs(feet().y - unit.center.y) >= unit.half.y) return false;
            ++visited;
            if (viewing) {
                auto target = xy(unit.center);
                if (p.kind == Kind::Apartment) {
                    auto living = std::ranges::find_if(s.props, [&](const Prop &a) {
                        return a.level == f && a.asset == "sofa" &&
                               std::ranges::find(unit.rooms, a.room) != unit.rooms.end();
                    });
                    if (living != s.props.end())
                        target = .65 * xy(living->box.center) + .35 * target;
                    if (mixedApartment && destination == "apartment3") {
                        // Continue through the actual kitchen leaf for a view
                        // of a furnished room with a punched facade window.
                        for (const auto &door : s.portals) {
                            if (door.unit != unit.id || door.level != f || door.from != p.to ||
                                door.kind != Kind::Interior || door.inward.y >= 0 ||
                                s.rooms.at(door.to).role != home::KITCHEN) continue;
                            const auto d = xy(door.center), n = xy(door.inward);
                            const auto &livingRoom = s.rooms.at(door.from);
                            const double side = d.x >= livingRoom.center.x ? 1. : -1.;
                            const double lane = d.x + side * .55;
                            if (move(xy(feet()) + .55 * dir) && move({lane, feet().y}) &&
                                move({lane, d.y+.625}) &&
                                move(d - .625*n) && use(&door-s.portals.data()) &&
                                move(d+.87*n))
                                return pose({s.rooms.at(door.to).center.x,-10.80,
                                             altitude(s,f)+1.61});
                            // Other seeds can fill this photo lane with a chair.
                            // Keep this a valid player pose rather than warp.
                            break;
                        }
                    }
                    if (mixedApartment) {
                        target.y = s.rooms.at(p.to).center.y;
                        return pose(at(target, altitude(s, f) + 1.27));
                    }
                }
                return pose(at(target, altitude(s, f) + .93));
            }
            if (!move({c.x, 0.}) || !move(approach)) return false;
        }
        if (!move({0., -.12})) return false;
    }
    if (!all || visited != s.units.size()) return false;
    for (int f = s.floors - 2; f >= 0; --f)
        if (!stairs(f, false)) return false;
    return move(entry - P{0., 1.}) && pose(at(entry, 1.38));
}
} // namespace omg::highrise
