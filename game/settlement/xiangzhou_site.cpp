#include "game/settlement/xiangzhou_site.hpp"
#include "engine/settlement/scenarios.hpp"
#include "engine/settlement/paving_surface.hpp"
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
        if(preference==Frontage::Connected && edge.width!=city::frontageWidth) continue;
        for(std::size_t i=1;i<edge.line.size();++i) {
            const auto delta=edge.line[i]-edge.line[i-1];
            const double len=glm::length(delta);
            if(len<9.) continue;
            // Each orientation has different parcel and junction clearances.
            const auto evaluate=[&](bool reverse) {
                const auto d=delta*(reverse?-1./len:1./len);
                auto o=(edge.line[i]+edge.line[i-1])*.5;
                double deficit=0.,alignment=0.;
                if(preference==Frontage::Connected) {
                    const auto cutA=i==1 ? city::approachCut(survey.graph,edge.a,edge.width*.5) : 0.;
                    const auto cutB=i+1==edge.line.size() ? city::approachCut(survey.graph,edge.b,edge.width*.5) : 0.;
                    const auto entrance=reverse?cutB:cutA,exit=reverse?cutA:cutB;
                    const double clearance=city::Crossings::stopEnd+bayHalfLength;
                    const double station=std::max(buffer-begin,entrance+clearance-parkingBays.front().x);
                    const double junctionX=len-station;
                    if(junctionX-exit<clearance+parkingBays.back().x) return;
                    const auto junction=reverse?edge.line[i-1]:edge.line[i];
                    for(const auto &hub:survey.graph.intersections)
                        if(hub.kind==city::Junction::Roundabout && survey.graph.nodes[hub.node].p==junction)
                            return;
                    // A short block can serve the last shop only on the closed
                    // side of a T. The open arm must clear the entire forecourt.
                    const auto &last=district.parcels.back().footprint;
                    const V left{-d.y,d.x};
                    for(const auto& e:survey.graph.edges) {
                        if(e.id==edge.id) continue;
                        if(e.line.front()!=junction && e.line.back()!=junction) continue;
                        const auto arm=(e.line.front()==junction?e.line[1]:e.line[e.line.size()-2])-junction;
                        const double forward=glm::dot(arm,d),across=glm::dot(arm,left);
                        if(across< -1.e-6 && junctionX+std::min(0.,forward)-.5*e.width<last.x1)
                            return;
                        if(e.road==city::Road::Path || junctionX+forward<replayEnd+cruiseAhead) continue;
                        const auto cosine=forward/glm::length(arm);
                        if(cosine<.7) continue;
                        const auto extra=end+buffer-junctionX;
                        const auto lane=city::RoadSection::surveyed(e.width*.5).lane;
                        if(extra>0. && extra*std::abs(across)/forward+1.1>lane) continue;
                        alignment=std::max(alignment,std::abs(across)<1.e-6?1.:cosine);
                    }
                    if(alignment==0.) return;
                    o-=d*(len*.5-station);
                    deficit=std::max(0.,needed-len);
                }
                const V left{-d.y,d.x};
                // The rotated survey apron must fit as well as the street itself.
                const auto center=o+d*(S::minX+(S::nx-1)*S::step*.5)+left*(S::minY+(S::ny-1)*S::step*.5);
                const auto reach=glm::abs(center)+(glm::abs(d)*double(S::nx-1)+glm::abs(left)*double(S::ny-1))*(S::step*.5);
                if(std::max(reach.x,reach.y)>grid.extent()) return;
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
                if(wet) return;
                Candidate c{{-alignment,deficit,-coast,rough-southGrade*.15,
                              glm::length(o)+(edge.road==city::Road::Local?30.:0.),
                              edge.id,i},o,d,datum,edge.id};
                if(!best||c.score<best->score) best=c;
            };
            evaluate(false);
            if(preference==Frontage::Connected) evaluate(true);
        }
    }
    if(!best) return std::nullopt;
    XiangzhouSite site;
    site.district=district;
    site.surveyRoad=best->road;
    site.surveySegment=std::get<6>(best->score);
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
