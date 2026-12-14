#include "builder.hpp"
#include "game/shop/scene.hpp"

#include <string_view>

namespace omg::highrise::build {
namespace {
constexpr double retailCeiling = 3.4;

Point translated(Point p, Point offset) {
    return {p.x+offset.x, p.y+offset.y, p.z+offset.z};
}

void importRetail(Scene &scene, shop::Shop source, Point offset, bool convenience) {
    // Keep the standalone shop's full golden policy and geometry audit. Only
    // the surrounding site and structural load plate belong to the host.
    shop::validate(source);
    const auto roomBase = static_cast<int>(scene.rooms.size());
    const auto portalBase = scene.portals.size();
    auto &unit = scene.retail.emplace_back();
    unit.convenience = convenience;
    unit.portal = portalBase;
    unit.room = roomBase;
    unit.offset = offset;
    auto &retail = source.scene;
    scene.callsCommercial += retail.callsCommercial;
    for (auto r : retail.rooms) {
        r.center = translated(r.center, offset);
        r.id += static_cast<std::uint32_t>(roomBase);
        scene.rooms.push_back(r);
    }
    for (auto p : retail.portals) {
        p.center = translated(p.center, offset);
        if (p.from >= 0) p.from += roomBase;
        if (p.to >= 0) p.to += roomBase;
        scene.portals.push_back(p);
    }
    for (auto w : retail.walls) {
        w.plane += w.axisX ? offset.y : offset.x;
        w.lo += w.axisX ? offset.x : offset.y;
        w.hi += w.axisX ? offset.x : offset.y;
        scene.walls.push_back(w);
    }
    for (auto p : retail.props) {
        p.box.center = translated(p.box.center, offset);
        p.room += static_cast<std::uint32_t>(roomBase);
        scene.props.push_back(std::move(p));
    }
    for (std::size_t i = 0; i < retail.shell.size(); ++i) {
        auto &b = retail.shell[i];
        const std::string_view material = b.material;
        if (material == "pavement" || material == "stone" ||
            material == "road" || material == "shop_marking" || material == "roof")
            continue;
        if (b.walkable) {
            // A non-colliding finish on top of the single host floor.
            b.center.z = .002;
            b.half.z = .001;
            b.walkable = b.solid = false;
        } else if (material == "shop_warm_ceiling" || material == "shop_white_ceiling") {
            b.center.z = retailCeiling-.002;
            b.half.z = .001;
            b.solid = false;
        }
        b.center = translated(b.center, offset);
        scene.shell.push_back(std::move(b));
        scene.shellLevel.push_back(0);
        scene.facade.push_back(retail.facade[i]);
    }
    for (auto p : retail.lights) scene.lights.push_back(translated(p, offset));
    for (auto p : source.reach) unit.reach.push_back(translated(p, offset));
    for (auto a : source.clear) {
        unit.reserve.push_back({
            translated({(a.x0+a.x1)*.5,(a.y0+a.y1)*.5,1.0},offset),
            {(a.x1-a.x0)*.5,(a.y1-a.y0)*.5,1.0},0,"shop_queue_aisle",false,false});
    }
    unit.reserve.push_back({
        translated({0,shop::frontY+curtainClearance*.5,retailCeiling*.5},offset),
        {shop::halfWidth,curtainClearance*.5,retailCeiling*.5},
        0,"shop_curtain_setback",false,false});
}

} // namespace

void Builder::mixedGround(const std::filesystem::path &assets,
                          const std::filesystem::path &weights) {
    if (level != 0 || z != 0 || s.portals.empty())
        throw std::logic_error("mixed-use ground imported before entrance");
    const double originalTop = top;
    top = retailCeiling;
    constexpr double h = retailCeiling;
    // Keep portal #0 as the independent access-controlled residence.
    const double front = s.portals.front().center.y;
    partition(true,front,-5.30,5.30,.20,0,true,true);

    // Full-height demising walls, unbroken from the street doors to the
    // core. Shop escape/service doors lead only to their own interiors.
    for (double sign : {-1.,1.}) {
        const double x = sign*5.15;
        partition(false,x,front+.10,1.40,.30,-1);
        add("stone",{std::min(sign*14.90,sign*15.60),-11.10,
                      std::max(sign*14.90,sign*15.60),-10.90},0,h,true);
        add("extwall",geo::bar(false,sign*15.50,-10.90,11.10,.20),0,h,true);
        // These returns seal the hallway at the flanks of the core while
        // leaving the actual stairs and both lift landings unobstructed.
        const double lo = sign > 0. ? 3.64 : -5.30;
        const double hi = sign > 0. ? 5.30 : -3.64;
        partition(true,1.50,lo,hi,.20,-1);
    }
    add("extwall",{-15.40,10.90,15.40,11.10},0,h,true);

    // Mail wall: powder-coated door bank, split into 20 compartments;
    // stamping/slots are non-colliding details on one solid cabinet.
    add("mixed_mail",{4.67,-7.83,5.00,-4.68},.61,1.69);
    add("frame",{4.64,-7.83,4.67,-4.68},.61,.65,false,false,false);
    for (int row=0;row<4;++row) {
        for (int col=0;col<5;++col) {
            const double y=-7.69+col*.61;
            const double shelf=.69+row*.245;
            add("mixed_mail",{4.644,y,4.67,y+.57},shelf,shelf+.21,
                false,false,false);
            add("trim",{4.638,y+.12,4.644,y+.44},shelf+.135,shelf+.158,
                false,false,false);
        }
    }
    for (double y : {-9.,-6.,-3.,0.}) lamp(0,y,1.05,.18);
    top = originalTop;

    importRetail(s,shop::generate(shop::Type::Cafe,derive(s.seed,0,6),assets,weights),
                 {-10.1,-7.10,0.},false);
    importRetail(s,shop::generate(shop::Type::Store,derive(s.seed,0,7),assets,weights),
                 {10.1,-7.10,0.},true);
}
} // namespace omg::highrise::build
