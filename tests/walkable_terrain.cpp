#include "game/settlement/walkable_terrain.hpp"
#include "engine/renderer/mesh.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace omg::settlement::walkable;
void check(bool ok,const char *explanation) {if(!ok) throw std::runtime_error(explanation);}
int main() try {
    double minimumBridge=100.;
    for(unsigned seed=0;seed<256;++seed) {
        const auto p=plan(seed);
        const auto r=districtTerrainBounds(p);
        for(const auto &road:p.roads) if(r.x1>road.a.x&&r.x0<road.b.x)
            check(r.y1<=road.a.y-road.halfWidth-road.sidewalkWidth+1e-9,"terrain overlaps walk or carriageway");
        for(double x=r.x0;x<=r.x1;x+=.5) {
            check(districtTerrainHeight(p,x,r.y1)==-.09,"front boundary not at public grade");
            check(districtTerrainHeight(p,x,r.y0)==-.09,"rear boundary not at public grade");
        }
        for(double x=13.;x<=20.;x+=.2) {
            const double h=districtTerrainHeight(p,x,-29.);
            minimumBridge=std::min(minimumBridge,h);
            check(h>.7,"divider not bridged");
            check(std::abs(h-districtTerrainHeight(p,x+.001,-29.))<.01,"mid-join is discontinuous");
        }
        for(const auto &lot:p.parcels) if(lot.kind==Kind::HillsideHouse) {
            const auto s=lot.seed;
            const double e=(s%2?1.:-1.)*(s%7==0?3.45:.9+.08*double((s*7)%10));
            const double front=lot.origin.y+(9.25+.05*double((s*17)%6))*.5;
            const double door=lot.origin.x-e;
            check(districtTerrainHeight(p,door,front)<lot.origin.z-.22,"terrain obstructs door threshold");
        }
    }
    const auto mesh=districtTerrain(plan(4));
    check(mesh->vertices.size()==157*129 && !mesh->indices.empty(),"shared launch mesh missing");
    for(auto v:mesh->vertices) check(v.position.y<=-6.94999f,"triangle can spill into sidewalk");
    std::cout<<"PASS district terrain 256 seeds; unified skirt without sidewalk overlap, min bridged grade "<<minimumBridge<<" m\n";
} catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
