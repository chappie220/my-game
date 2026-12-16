#include "game/settlement/walkable_terrain.hpp"
#include "engine/hillside/building.hpp"
#include "engine/settlement/paving_surface.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace omg::settlement::walkable {
namespace {
constexpr double grade=-.09;
double smooth(double v) {
    v=std::clamp(v,0.,1.);
    return v*v*(3.-2.*v);
}
struct Site {
    Parcel p;
    sdf::Field field;
    static sdf::Field make(const Parcel &p) {
        const auto s=p.seed;
        const double w=(11.+.05*double(s%10))*.5,d=(9.25+.05*double((s*17)%6))*.5;
        const double e=(s%2?1.:-1.)*(s%7==0?3.45:.9+.08*double((s*7)%10));
        return home::geo::site({-w,-d,w,d},{0,1},{e,-d});
    }
};
struct District {
    Rect limits;
    std::vector<Site> sites;
    explicit District(const Plan &p):limits(districtTerrainBounds(p)) {
        for (auto lot:p.parcels) if(lot.kind==Kind::HillsideHouse)
            sites.push_back({lot,Site::make(lot)});
    }
    double alpha(double x,double y) const {
        return smooth(std::min({(x-limits.x0)/4.,(limits.x1-x)/4.,
                        (y-limits.y0)/5.,(limits.y1-y)/1.15}));
    }
    double z(double x,double y) const {
        const double fade=alpha(x,y);
        if(fade==0.) return grade;
        double sum{},weightSum{},dry=1.,nearest=1e9;
        for(const auto &site:sites) nearest=std::min(nearest,std::abs(site.p.origin.x-x));
        for (const auto &s:sites) {
            const double u=s.p.origin.x-x,v=s.p.origin.y-y;
            // The inner ramp is owned by its exact analytic R2 field; the
            // broad outer shoulders overlap, so there is no gap at the median.
            const double a=std::abs(u);
            const double reach=14.5 - 2.5*smooth((v-13.)/9.);
            const double peer=a==nearest?1.:smooth((nearest-6.)/2.);
            const double w=peer*(1.-smooth((a-6.)/(reach-6.)));
            if(w==0.) continue;
            double lo=-6.,hi=8.;
            for(int i=0;i<17;++i) {
                double mid=(lo+hi)*.5;
                if(s.field.sample({u,v,mid}).distance<0.) lo=mid;
                else hi=mid;
            }
            const double target=s.p.origin.z+(hi+lo)*.5;
            sum+=w*target; weightSum+=w; dry*=1.-w;
        }
        return weightSum==0.?grade:std::lerp(grade,sum/weightSum,fade*(1.-dry));
    }
};
}
Rect districtTerrainBounds(const Plan &p) {
    double x0=1e9,x1=-1e9,y0=1e9;
    for(const auto &lot:p.parcels) if(lot.kind==Kind::HillsideHouse) {
        x0=std::min(x0,lot.origin.x-14.5);
        x1=std::max(x1,lot.origin.x+14.5);
        y0=std::min(y0,lot.origin.y-25.);
    }
    if(x0>=x1 || p.roads.empty()) throw std::invalid_argument("district has no hillside band");
    const auto &street=p.roads.front();
    return {x0,y0,x1,street.a.y-street.halfWidth-street.sidewalkWidth};
}
double districtTerrainHeight(const Plan &p,double x,double y) {
    return District(p).z(x,y);
}
std::function<double(double,double)> makeDistrictSupport(const Plan& p) {
    return [field=District(p)](double x,double y){return field.z(x,y);};
}
std::shared_ptr<const Mesh> districtTerrain(const Plan &p) {
    const District field(p);
    const auto [x0,y0,x1,y1]=field.limits;
    constexpr int nx=157,ny=129;
    auto m=std::make_shared<Mesh>();
    m->vertices.reserve(nx*ny);
    for(int j=0;j<ny;++j) for(int i=0;i<nx;++i) {
        const auto x=std::lerp(x0,x1,double(i)/(nx-1)),y=std::lerp(y0,y1,double(j)/(ny-1));
        const auto z=field.z(x,y);
        const glm::vec3 u{.16,0,field.z(x+.08,y)-field.z(x-.08,y)};
        const glm::vec3 v{0,.16,field.z(x,y+.08)-field.z(x,y-.08)};
        const auto n=glm::normalize(glm::cross(u,v));
        const float fade=static_cast<float>(field.alpha(x,y));
        const float tint=.022f*std::sin(.52*x+.33*y)+.025f*std::cos(y*.73-x*.28);
        const auto meadow=glm::vec3(.79f+tint,.93f+tint,.68f+tint*.4f);
        const auto color=glm::mix(glm::vec3(1.f),meadow,
                                  fade*float(smooth(std::abs(z-grade)/.48)));
        m->vertices.push_back({{x,y,z},n,color,{y1-y,float(city::Paving::meadow)},{x,y},{glm::normalize(u),1}});
        if(i+1<nx && j+1<ny) {
            const auto a=static_cast<std::uint32_t>(j*nx+i);
            m->indices.insert(m->indices.end(),{a,a+1,a+nx+1,a,a+nx+1,a+nx});
        }
    }
    m->finalize();
    return m;
}
}
