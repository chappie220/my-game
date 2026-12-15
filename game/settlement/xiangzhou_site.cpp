#include "game/settlement/xiangzhou_site.hpp"
#include "engine/settlement/scenarios.hpp"
#include "engine/settlement/stream.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <tuple>

namespace omg::settlement::walkable {
Point XiangzhouSite::surveyPoint(Point p) const noexcept {
    return {
        surveyOrigin.x+surveyEast.x*p.x-surveyEast.y*p.y,
        surveyOrigin.y+surveyEast.y*p.x+surveyEast.x*p.y,
        surveyOrigin.z+p.z
    };
}
namespace {
template<class T>
T sample(const std::array<T,XiangzhouSite::nx*XiangzhouSite::ny>& values,
         double x,double y) noexcept {
    using S=XiangzhouSite;
    constexpr auto nx=S::nx,ny=S::ny;
    constexpr auto minX=S::minX,minY=S::minY,step=S::step;
    auto u=std::clamp((x-minX)/step,0.,double(nx-1));
    auto v=std::clamp((y-minY)/step,0.,double(ny-1));
    auto i=std::min(int(u),nx-2),j=std::min(int(v),ny-2);
    return std::lerp(std::lerp(values[j*nx+i],values[j*nx+i+1],T(u-i)),
                     std::lerp(values[(j+1)*nx+i],values[(j+1)*nx+i+1],T(u-i)),T(v-j));
}
}
double XiangzhouSite::coastHeight(double x,double y) const noexcept {
    return sample(heights,x,y);
}
float XiangzhouSite::surveyedWater(double x,double y) const noexcept {
    return sample(water,x,y);
}
double XiangzhouSite::grade(double x,double y,double localHeight) noexcept {
    // Keep all existing footings, street props and accessible sidewalks on
    // their authored grade. Blend from the graded site out into the survey.
    constexpr double grade=-.09;
    const auto distance=std::max({0.,-66.-x,x-85.,std::abs(y)-47.});
    const auto t=std::clamp(distance/30.,0.,1.);
    return std::lerp(grade,localHeight,t*t*(3.-2.*t));
}
double XiangzhouSite::outsideHeight(double x,double y) const noexcept {
    return grade(x,y,coastHeight(x,y));
}

PlanetAnchor makeAnchor(const planet::Definition& world,const city::Snapshot& survey,const XiangzhouSite& site) {
    if(site.surveyLayout!=survey.site.layout.id) throw std::logic_error("district and survey differ");
    const auto up=survey.site.candidates.at(survey.site.chosen.value()).up;
    return {planet::Tangent::at(up*world.radius),site.surveyOrigin,site.surveyEast};
}

namespace {
enum class Frontage { Coastal, Connected };
std::optional<XiangzhouSite> chooseSite(const city::Snapshot& survey,std::uint64_t seed,Frontage preference) {
    if(!survey.grid) return std::nullopt;
    const auto& grid=*survey.grid;
    using S=XiangzhouSite;
    using V=city::Point;
    struct Candidate {
        std::tuple<double,double,int,double,double,std::uint64_t,std::size_t> score;
        V origin,east;
        double height;
        std::uint64_t road;
    };
    std::optional<Candidate> best;
    const auto district=plan(seed);
    const auto begin=district.roads.front().a.x,end=district.roads.back().b.x;
    // Keep the entire playable street on a single right of way when possible.
    // Leave clearance at both junctions and favor a straight onward connection.
    constexpr double buffer=4.,runout=16.;
    const auto needed=end-begin+buffer+runout;
    for(const auto& edge:survey.graph.edges) {
        if(edge.road!=city::Road::Arterial && edge.road!=city::Road::Collector &&
           edge.road!=city::Road::Local) continue;
        for(std::size_t i=1;i<edge.line.size();++i) {
            auto d=edge.line[i]-edge.line[i-1];
            const double len=glm::length(d);
            if(len<9.) continue;
            d/=len;
            auto o=(edge.line[i]+edge.line[i-1])*.5;
            double deficit=0.,alignment=0.;
            if(preference==Frontage::Connected) {
                const auto station=std::min(len*.5,buffer-begin);
                // A short frontage may span a junction. Accept a continuation
                // only at its actual endpoint, with space for the full vehicle
                // through the end cut and one car length beyond it.
                const double extra=end+buffer-(len-station);
                const auto onward=[&](V junction,V axis) {
                    std::optional<double> bestDot;
                    const auto consider=[&](V delta,double width) {
                        const double forward=glm::dot(delta,axis);
                        if(forward<=0. || forward<extra) return;
                        const double cosine=forward/glm::length(delta);
                        const double lateral=std::abs(delta.x*axis.y-delta.y*axis.x)/glm::length(delta);
                        const double lane=width*.5-std::min(width*.145,1.52);
                        if(extra>0. && extra*lateral+1.1>lane) return;
                        if(!bestDot||cosine>*bestDot) bestDot=cosine;
                    };
                    for(const auto& e:survey.graph.edges) {
                        if(e.road==city::Road::Path) continue;
                        for(size_t k=1;k<e.line.size();++k) {
                            if(e.line[k-1]==junction) consider(e.line[k]-junction,e.width);
                            if(e.line[k]==junction) consider(e.line[k-1]-junction,e.width);
                        }
                    }
                    return bestDot;
                };
                const auto forward=onward(edge.line[i],d),back=onward(edge.line[i-1],-d);
                if(!forward&&!back) continue;
                if(back>forward) d=-d;
                o-=d*(len*.5-station);
                deficit=std::max(0.,needed-len);
                alignment=std::max(forward,back).value();
            }
            const V left{-d.y,d.x};
            // The rotated survey apron must fit as well as the street itself.
            const auto center=o+d*(S::minX+(S::nx-1)*S::step*.5)+left*(S::minY+(S::ny-1)*S::step*.5);
            const auto reach=glm::abs(center)+(glm::abs(d)*double(S::nx-1)+glm::abs(left)*double(S::ny-1))*(S::step*.5);
            if(std::max(reach.x,reach.y)>grid.extent()) continue;
            const auto ground=[&](double x,double y){return grid(o+d*x+left*y);};
            const auto datum=ground(0,0).height;
            int wet=0,coast=0;
            double rough=0,southGrade=0;
            for(double x=-40.;x<=75.;x+=5.) {
                for(double y:{-26.,-14.,0.,14.,26.}) {
                    const auto g=ground(x,y);
                    wet+=g.water>.1;
                    rough+=std::abs(g.height-datum)*(y==0.?3.:1.);
                    if(y<0.) southGrade+=std::max(0.,g.height-datum);
                }
                coast+=ground(x,-55.).water>.1;
                coast+=ground(x,55.).water>.1;
            }
            if(wet) continue;
            Candidate c{{deficit,-alignment,-coast,rough-southGrade*.15,
                          glm::length(o)+(edge.road==city::Road::Local?30.:0.),
                          edge.id,i},o,d,datum,edge.id};
            if(!best||c.score<best->score) best=c;
        }
    }
    if(!best) return std::nullopt;
    XiangzhouSite site;
    site.district=district;
    site.surveyRoad=best->road;
    site.surveyLayout=survey.site.layout.id;
    site.surveyEast={best->east.x,best->east.y,0.};
    site.surveyOrigin={best->origin.x,best->origin.y,best->height};
    unsigned houses=0;
    for(auto& p:site.district.parcels) if(p.kind==Kind::HillsideHouse)
        p.style=(houses++==0?"coastal_villa":"urban_modern");
    for(int j=0;j<site.ny;++j) for(int i=0;i<site.nx;++i) {
        const auto p=site.surveyPoint({site.minX+site.step*i,site.minY+site.step*j,0.});
        const auto g=grid({p.x,p.y});
        site.heights[j*site.nx+i]=g.height-best->height;
        site.water[j*site.nx+i]=float(g.water);
    }
    return site;
}

}

std::optional<XiangzhouSite> trySelectPlayableSite(const city::Snapshot& survey,std::uint64_t seed) {
    return chooseSite(survey,seed,Frontage::Connected);
}

XiangzhouSite selectXiangzhouSite(const city::Snapshot& survey,std::uint64_t seed) {
    auto site=chooseSite(survey,seed,Frontage::Coastal);
    if(!site) throw std::runtime_error("no dry surveyed street fits the playable district");
    return std::move(*site);
}

XiangzhouSite xiangzhouSite(std::uint64_t seed) {
    const auto& study=city::study("xiangzhou");
    auto global=city::planSettlements(study.config());
    city::Request request{};
    request.config=city::localStudy(study,global);
    request.layers=city::Settlement|city::Districts|city::Streets;
    request.deferPavement=true;
    return selectXiangzhouSite(city::generate(request),seed);
}
}
