#include "game/settlement/planet_roam.hpp"
#include "game/settlement/street_crossing.hpp"
#include "game/runtime/street_furniture.hpp"
#include "game/runtime/street_views.hpp"
#include "game/settlement/walkable_walk.hpp"
#include "engine/settlement/global.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>

namespace {
using namespace omg;
using namespace settlement::walkable;

// Independent separating-axis check in survey metres, including rotated lots.
bool separated(const city::Polygon& a,const city::Polygon& b) {
    for(auto* polygon:{&a,&b}) {
        for(unsigned i=0;i<2;++i) {
            const auto edge=(*polygon)[i+1]-(*polygon)[i];
            const city::Point n{-edge.y,edge.x};
            auto project=[&](city::Point p){return glm::dot(p,n);};
            auto u=std::ranges::minmax(a,{},project),v=std::ranges::minmax(b,{},project);
            if(project(u.max)<=project(v.min)||project(v.max)<=project(u.min)) return true;
        }
    }
    return false;
}

// Independent point-in-triangle probe on indexed geometry. Old vertices may
// remain in the buffer after a cut, but must not be referenced across a pit.
bool slabAt(const Mesh &mesh,const PlanetRoam &roam,city::Point target,double expected=sidewalkZ) {
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        if(mesh.vertices[mesh.indices[i]].metalRough.y!=float(city::Paving::slab)) continue;
        auto corner=[&](unsigned j) {
            const auto v=mesh.vertices[mesh.indices[i+j]].position;
            const auto p=roam.local(city::Point(v),v.z);
            return glm::dvec3{p.x,p.y,p.z};
        };
        const auto a=corner(0),b=corner(1),c=corner(2);
        const glm::dmat2 axes(city::Point(b-a),city::Point(c-a));
        if(std::abs(glm::determinant(axes))<1.e-10) continue;
        const auto uv=glm::inverse(axes)*(target-city::Point(a));
        if(uv.x<0 || uv.y<0 || uv.x+uv.y>1) continue;
        const auto z=a.z+uv.x*(b.z-a.z)+uv.y*(c.z-a.z);
        if(std::abs(z-expected)<.00025) return true;
    }
    return false;
}

TEST(PlanetRoam, MidblockMarkings) {
    ASSERT_EQ(crossingPaint.size(),11u);
    for(unsigned i=0;i<9;++i) {
        const auto bar=crossingPaint[i];
        EXPECT_NEAR(bar.x0,-5.55,1.e-6);
        EXPECT_NEAR(bar.x1,-1.95,1.e-6);
        EXPECT_NEAR(bar.y1-bar.y0,.40,.02);
        EXPECT_NEAR(bar.y0,-crossingPaint[8-i].y1,1.e-6);
        if(i>0) {
            const double gap=bar.y0-crossingPaint[i-1].y1;
            EXPECT_NEAR(gap,.50,.05);
        }
    }
    EXPECT_NEAR(4.3+crossingPaint.front().y0,.40,.05);
    const auto west=crossingPaint[9],east=crossingPaint[10];
    EXPECT_NEAR(crossingPaint.front().x0-west.x1,1.6,1.e-6);
    EXPECT_NEAR(east.x0-crossingPaint.front().x1,1.6,1.e-6);
    EXPECT_NEAR(west.x1-west.x0,.35,1.e-6);
    EXPECT_NEAR(east.x1-east.x0,.35,1.e-6);
    EXPECT_DOUBLE_EQ(west.y0,-4.3*.927);
    EXPECT_DOUBLE_EQ(west.y1,.075);
    EXPECT_DOUBLE_EQ(east.y0,-.075);
    EXPECT_DOUBLE_EQ(east.y1,4.3*.927);
}

void checkFacadeFraming(const Plan &district,const StreetShot &shot) {
    const glm::dvec3 eye{shot.eye.x,shot.eye.y,shot.eye.z};
    const glm::dvec3 aim{shot.aim.x,shot.aim.y,shot.aim.z};
    const auto forward=glm::normalize(aim-eye);
    const auto right=glm::normalize(glm::cross(forward,glm::dvec3{0,0,1}));
    const auto up=glm::cross(right,forward);
    const auto visible=[&](glm::dvec3 p) {
        const auto ray=p-eye;
        const double halfHeight=glm::dot(ray,forward)*std::tan(.5*shot.fov);
        EXPECT_LT(std::abs(glm::dot(ray,up)),.97*halfHeight);
        EXPECT_LT(std::abs(glm::dot(ray,right)),.97*halfHeight*16./9.);
    };
    for(const auto &mark:crossingPaint)
        for(double x:{mark.x0,mark.x1}) for(double y:{mark.y0,mark.y1}) visible({x,y,-.054});
    for(const auto &lot:district.parcels) {
        if(lot.kind!=Kind::MixedUse || lot.origin.y<0) continue;
        for(double dx:{-15.6,15.6}) for(double z:{0.,16.})
            visible({lot.origin.x+dx,lot.origin.y-10.9,z});
    }
}

void checkFurniture(const XiangzhouSite &site,const PlanetRoam &roam,const city::Graph &graph,
                    const city::Pavement &surface,const std::vector<StreetProp> &props) {
    ASSERT_TRUE(streetPropValid(site.district,props));
    const auto &east=site.surveyEast;
    const glm::dmat3 axes{{east.x,east.y,0},{-east.y,east.x,0},{0,0,1}};
    const auto &origin=site.surveyOrigin;
    glm::mat4 local(glm::transpose(axes));
    local[3]=glm::vec4(-glm::transpose(axes)*glm::dvec3(origin.x,origin.y,origin.z),1.);
    auto cut=surface.sidewalks;
    cutTreePits(cut,props,local);
    cut.finalize();
    unsigned trees=0,lamps=0;
    for(const auto &o:props) {
        SCOPED_TRACE(testing::Message()<<"road="<<site.surveyRoad<<" x="<<o.center.x<<" y="<<o.center.y);
        const auto r=streetFootprint(o);
        const double side=std::copysign(1.,o.center.y);
        const double far=side>0 ? r.y1 : r.y0;
        EXPECT_NEAR(o.center.z-o.half.z,sidewalkZ,1.e-8);
        for(double x:{r.x0,o.center.x,r.x1}) {
            for(double y:{r.y0,o.center.y,r.y1,far+side*pedestrianLane}) {
                EXPECT_FALSE(roam.drive(float(x),float(y)));
                const auto h=roam.walk(x,y);
                ASSERT_TRUE(h);
                EXPECT_NEAR(*h,sidewalkZ,.00025);
                EXPECT_TRUE(slabAt(surface.sidewalks,roam,{x,y}));
                const auto survey=site.surveyPoint({x,y});
                for(const auto &junction:graph.intersections) {
                    const auto &zone=junction.exclusion;
                    auto a=zone.back();
                    bool outside=false;
                    for(auto b:zone) {
                        const auto d=b-a;
                        if(d.x*(survey.y-a.y)<d.y*(survey.x-a.x)) {
                            outside=true;
                            break;
                        }
                        a=b;
                    }
                    ASSERT_TRUE(outside);
                }
            }
        }
        if(o.mesh==PropMesh::Lamp) ++lamps;
        if(o.mesh!=PropMesh::Tree) continue;
        ++trees;
        for(double x:{r.x0+.002,o.center.x,r.x1-.002}) {
            for(double y:{r.y0+.002,o.center.y,r.y1-.002})
                EXPECT_FALSE(slabAt(cut,roam,{x,y}));
            EXPECT_TRUE(slabAt(cut,roam,{x,far+side*.01}));
        }
    }
    ASSERT_GT(trees,0u);
    ASSERT_GT(lamps,0u);
    checkFacadeFraming(site.district,facadeShot(site.district,roam));
    for(const auto &shot:{facadeShot(site.district,roam),fixtureShot(props,roam)}) {
        EXPECT_TRUE(roam.drive(float(shot.eye.x),float(shot.eye.y)));
        EXPECT_FALSE(roam.blocked(shot.eye));
        for(const auto &lot:site.district.parcels) {
            const auto r=lot.footprint;
            EXPECT_TRUE(shot.eye.x<r.x0 || shot.eye.x>r.x1 || shot.eye.y<r.y0 || shot.eye.y>r.y1);
        }
    }
}

TEST(PlanetRoam, SurveyedStreetToConnectedRoad) {
    const auto plan=city::planSettlements({});
    const auto place=std::ranges::max_element(plan.places,{},&city::Place::residents);
    ASSERT_NE(place,plan.places.end());
    city::Request request{};
    request.config=plan.local(place->id);
    request.deferPavement=true;
    auto survey=city::generate(request);
    const auto selected=trySelectPlayableSite(survey,plan.config.world.seed);
    if(!selected) {
        const auto &layout=survey.site.layout;
        testing::Message details;
        details<<"no playable street in "<<layout.id<<" spacing "<<layout.spacing
                     <<" aspect "<<layout.aspect<<" grid "<<survey.grid->extent();
        for(const auto &e:survey.graph.edges) if(e.width==city::frontageWidth)
            details<<"\nfrontage "<<e.a<<" -> "<<e.b<<" class "<<int(e.road)
                         <<" length "<<glm::distance(e.line.front(),e.line.back());
        FAIL()<<details.GetString();
    }
    const auto &site=*selected;
    PlanetRoam roam(site,survey);
    // Sample both former cuts and the parcel boundary. Each ray
    // inside the lane must hit one sheet with the same XY texture chart.
    auto graded=*survey.grid;
    graded.grade([&](city::Point q,double z){
        const auto p=roam.local(q,z);
        return site.surveyOrigin.z+roam.terrain(p.x,p.y,p.z);
    });
    auto graph=survey.graph;
    const auto surface=roam.pavement(graph,std::cref(graded));
    // Parcel 401 shares the main street section, including its forecourt.
    for(const auto &road:site.district.roads) {
        EXPECT_DOUBLE_EQ(road.halfWidth,4.3);
        EXPECT_DOUBLE_EQ(road.sidewalkWidth,2.65);
    }
    const auto shop=std::ranges::find(site.district.parcels,401u,&Parcel::id);
    ASSERT_NE(shop,site.district.parcels.end());
    for(double dx:{-14.,-9.,-4.,0.,5.,10.,14.}) {
        const double x=shop->origin.x+dx;
        for(double y:{-5.1,-5.84,-5.86,-7.8}) {
            const auto z=roam.walk(x,y);
            ASSERT_TRUE(z) << x << "," << y;
            EXPECT_TRUE(slabAt(surface.sidewalks,roam,{x,y},*z)) << x << "," << y;
        }
    }
    // The core pass owns both stop lines and the zebra between them.
    // No surveyed centre dash may cross either end of that interval.
    const auto &mesh=surface.streets;
    unsigned unpainted=0;
    std::array<double,2> yellow{};
    for(const auto &v:mesh.vertices) {
        if(v.metalRough.y!=float(city::Paving::asphalt) || std::abs(v.uv.y)>4.31f ||
           v.uv.x<=stopWest+.0001 || v.uv.x>=stopEast-.0001) continue;
        EXPECT_NEAR(v.albedo.g,0.,.0001);
        ++unpainted;
    }
    EXPECT_GT(unpainted,0u);
    for(size_t i=0;i<mesh.indices.size();i+=3) {
        const auto &v=mesh.vertices[mesh.indices[i]];
        if(v.metalRough.y!=float(city::Paving::stripe)) continue;
        const auto a=v.uv,b=mesh.vertices[mesh.indices[i+1]].uv,c=mesh.vertices[mesh.indices[i+2]].uv;
        if(std::min({a.y,b.y,c.y})>.1f || std::max({a.y,b.y,c.y})<-.1f) continue;
        const auto [lo,hi]=std::minmax({a.x,b.x,c.x});
        EXPECT_TRUE(hi<=stopWest+.0001 || lo>=stopEast-.0001);
        if(lo < stopWest-12.-.0001 || hi > stopEast+12.+.0001) continue;
        EXPECT_EQ(v.albedo,city::yellowPaint);
        yellow[lo>stopWest]+=.5*std::abs((b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x));
    }
    for(double area:yellow) EXPECT_NEAR(area,.15*12.,.001);
    constexpr double landings[][2]={{-6.15,-.011},{-5.85,-.034},{-5.55,-.057},{-3.75,-.057},
                                    {-1.95,-.057},{-1.65,-.034},{-1.35,-.011}};
    for(double side:{-1.,1.}) {
        for(const auto &[x,z]:landings) {
            const auto standalone=frontageSection(x,4.3,2.65);
            for(double y:{side*4.60,side*6.40}) {
                EXPECT_NEAR(standalone.footwayHeight(std::abs(y))-.09,z,1.e-6);
                ASSERT_TRUE(slabAt(surface.sidewalks,roam,{x,y},z)) << x << "," << y;
                const auto walk=roam.walk(x,y);
                ASSERT_TRUE(walk);
                EXPECT_NEAR(*walk,z,.00025);
            }
        }
    }
    const auto props=surveyedStreetProps(site.district,plan.config.world.seed,roam,graph,surface);
    checkFurniture(site,roam,graph,surface,props);
    for(double x:{-43.031,-42.969,39.967,40.033,73.987,74.013,82.47,90.237}) {
        const city::Point target{x,.614};
        unsigned hits=0;
        for(const auto *m:{&surface.streets,&surface.junctions}) {
            for(size_t k=0;k<m->indices.size();k+=3) {
                auto coord=[&](size_t j) {
                    return m->vertices[m->indices[k+j]];
                };
                const auto a=coord(0),b=coord(1),c=coord(2);
                const auto q=city::Point(a.uv);
                const glm::dmat2 axes(city::Point(b.uv)-q,city::Point(c.uv)-q);
                const auto uv=glm::inverse(axes)*(target-q);
                if(uv.x<0 || uv.y<0 || uv.x+uv.y>1) continue;
                ++hits;
                auto toLocal=[&](const Vertex& v) {
                    const auto p=roam.local(city::Point(v.position),v.position.z);
                    EXPECT_NEAR(p.x,v.uv.x,.0001);
                    EXPECT_NEAR(p.y,v.uv.y,.0001);
                    return p.z;
                };
                const auto height=(1-uv.x-uv.y)*toLocal(a)+uv.x*toLocal(b)+uv.y*toLocal(c);
                EXPECT_NEAR(height,roam.drive(x,target.y).value(),.019) << x;
            }
        }
        EXPECT_EQ(hits,1u) << x;
    }
    // Crosswalks are stationed from the clipped ends of the surveyed road.
    // Its length, direction and junction radii depend on the selected site.
    const auto street=std::ranges::find(graph.edges,site.surveyRoad,&city::Edge::id);
    ASSERT_NE(street,graph.edges.end());
    EXPECT_DOUBLE_EQ(street->width,13.9);
    const auto streetAxis=street->line[site.surveySegment]-street->line[site.surveySegment-1];
    const auto sign=std::copysign(1.,streetAxis.x*site.surveyEast.x+streetAxis.y*site.surveyEast.y);
    for(const auto &v:surface.streets.vertices) {
        if(v.uv.x< -34. || v.uv.x>35. || std::abs(v.uv.y)>4.4) continue;
        EXPECT_NEAR(v.uv.y,sign*4.3*v.metalRough.x,.0001);
    }
    const auto &line=street->line;
    for (bool reverse : {false,true}) {
        const auto node=reverse ? street->b : street->a;
        const auto origin=reverse ? line.back() : line.front();
        const auto axis=glm::normalize((reverse ? line[line.size()-2] : line[1])-origin);
        const auto cut=city::approachCut(graph,node,street->width*.5);
        ASSERT_GT(cut,0.) << node;
        std::array<unsigned,2> lowered{};
        for (const auto &v : surface.sidewalks.vertices) {
            if (v.metalRough.y!=float(city::Paving::slab)) continue;
            const auto delta=city::Point(v.position)-origin;
            const double station=glm::dot(delta,axis)-cut;
            const double across=axis.x*delta.y-axis.y*delta.x;
            // Sample the flat interior of the 0.6–4.2 m crossing on both sidewalks.
            if (station<.9 || station>4.1 || std::abs(across)>street->width*.5+.01) continue;
            const auto p=roam.local(city::Point(v.position),v.position.z);
            EXPECT_LE(std::abs(p.z-roam.terrain(p.x,p.y)),.091) << node << " at " << station;
            const auto walk=roam.walk(p.x,p.y);
            ASSERT_TRUE(walk.has_value()) << p.x << "," << p.y;
            EXPECT_NEAR(*walk,p.z,.003) << p.x << "," << p.y;
            ++lowered[across>0];
        }
        EXPECT_GT(lowered[0],0u) << node;
        EXPECT_GT(lowered[1],0u) << node;
    }
    std::vector<city::Polygon> core;
    for(const auto& lot:site.district.parcels) {
        const auto r=lot.footprint;
        auto& polygon=core.emplace_back();
        for(const auto corner:{Point{r.x0,r.y0},Point{r.x1,r.y0},Point{r.x1,r.y1},Point{r.x0,r.y1}}) {
            auto q=site.surveyPoint(corner);
            polygon.emplace_back(q.x,q.y);
        }
    }
    unsigned replaced=0;
    for(const auto& b:survey.buildings) {
        const bool overlap=std::ranges::any_of(core,[&](const auto& p){return !separated(p,b.footprint);});
        EXPECT_EQ(roam.replaced(b.id),overlap) << b.id;
        replaced+=overlap;
        auto center=roam.local((b.footprint[0]+b.footprint[2])*.5,b.base);
        EXPECT_EQ(roam.blocked(center),!overlap) << b.id;
    }
    EXPECT_GT(replaced,0u);
    EXPECT_LT(replaced,survey.buildings.size());
    const auto far=roam.local({survey.grid->extent()+1.,0.},site.surveyOrigin.z);
    EXPECT_FALSE(roam.walk(far.x,far.y));

    vehicles::Vehicle car{vehicles::Model::electric,-31.f,-2.95f};
    const auto ground=[&](float x,float y){return roam.drive(x,y);};
    ASSERT_TRUE(vehicles::support(car,ground));
    const auto parked=vehicles::bounds({vehicles::Model::trail,12.f,3.02f,-.057f});
    const auto blocked=[&](const vehicles::Obb& b){
        return roam.occupied(b) || vehicles::overlaps(b,parked) ||
            std::ranges::any_of(props,[&](const StreetProp &o) {
                return vehicles::overlaps(b,{float(o.center.x),float(o.center.y),float(o.center.z),0,
                                             float(o.half.x),float(o.half.y),float(o.half.z)});
            });
    };
    for(int i=0;i<1800&&car.x<115.f;++i) {
        ASSERT_TRUE(vehicles::tick(car,roam.cruise(car),1.f/60,ground,blocked)) << i<<" "<<car.x<<","<<car.y;
    }
    ASSERT_GE(car.x,115.f);
    ASSERT_GT(car.x,site.district.roads.back().b.x);
    const auto q=site.surveyPoint({car.x,car.y,car.z});
    auto closest=[&](const city::Edge& e) {
        double d=std::numeric_limits<double>::infinity();
        for(std::size_t i=1;i<e.line.size();++i) {
            auto a=e.line[i-1],v=e.line[i]-a,w=city::Point(q.x,q.y)-a;
            d=std::min(d,glm::length(w-v*std::clamp(glm::dot(w,v)/glm::dot(v,v),0.,1.)));
        }
        return d;
    };
    auto edge=std::ranges::min_element(survey.graph.edges,{},closest);
    EXPECT_NE(edge->id,site.surveyRoad);
    EXPECT_NE(edge->road,city::Road::Path);
    EXPECT_LT(closest(*edge),.5);
    EXPECT_NEAR(q.z,(*survey.grid)({q.x,q.y}).height+.14,.03);
    auto off=car;
    off.y+=float(edge->width);
    EXPECT_TRUE(roam.occupied(vehicles::bounds(off)));

    Walker walker(site.district,[](city::Id){return Controllers{};},props);
    walker.outdoorGeometry([&](double x,double y){return roam.walk(x,y);},[&](Point p){return roam.blocked(p);});
    ASSERT_TRUE(walker.moveTo({-24.,0.}));
    ASSERT_TRUE(walker.moveTo({90.,0.}));
    ASSERT_TRUE(walker.moveTo({car.x,car.y}));
    EXPECT_NEAR(walker.feet().z,car.z,.03);
    ASSERT_TRUE(walker.moveTo({off.x,off.y}));
    EXPECT_FALSE(roam.drive(off.x,off.y));


    // A straight continuation is insufficient if a junction would
    // cut through a parking bay on a short local street.
    auto shortened=survey;
    auto &g=shortened.graph;
    g={};
    for(int i=-1;i<=1;++i) {
        const auto n=site.surveyPoint({60.*i,0,0});
        g.nodes.push_back({city::Id(i+2),{n.x,n.y}});
    }
    for(unsigned i=0;i<2;++i)
        g.edges.push_back({i+5,i,i+1,city::Road::Local,city::frontageWidth,.09,{g.nodes[i].p,g.nodes[i+1].p}});
    city::pave(g,std::cref(*survey.grid),[](city::Point){return false;});
    EXPECT_FALSE(trySelectPlayableSite(shortened,plan.config.world.seed));
    // A single isolated frontage has no onward connection, even on dry land.
    survey.graph.edges={*street};
    EXPECT_FALSE(trySelectPlayableSite(survey,plan.config.world.seed));
}

TEST(PlanetRoam, InvalidVehicleInputsAreNotCollisions) {
    vehicles::Vehicle car;
    auto ground=[](float,float){return std::optional{0.f};};
    auto occupied=[](const vehicles::Obb&){return false;};
    EXPECT_THROW(vehicles::tick(car,{},NAN,ground,occupied),std::invalid_argument);
    EXPECT_THROW(vehicles::tick(car,(vehicles::Input{NAN,0}),.02f,ground,occupied),std::invalid_argument);
    EXPECT_THROW(vehicles::support(car,[](float,float){return std::optional{NAN};}),std::logic_error);
}
}
