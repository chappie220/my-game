#include "game/settlement/walkable_props.hpp"
#include "game/settlement/walkable_facade.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace omg::settlement::walkable;

namespace {
void checkWindows(const Parcel &lot) {
    unsigned displays=0,upper=0,patios=0;
    for(const auto &part:exterior(lot)) {
        const auto f=part.finish;
        if(f!=Finish::Storefront && f!=Finish::Window && f!=Finish::Door && f!=Finish::Patio)
            continue;
        const auto c=part.center;
        const bool shop=lot.kind==Kind::Store || lot.kind==Kind::Cafe;
        const bool mixedShop=lot.kind==Kind::MixedUse && c.z<3.6 &&
                             (c.y>0 || std::abs(c.x)>5.30);
        if((f==Finish::Storefront)!=(shop || mixedShop))
            throw std::runtime_error("shop glass assigned to the wrong opening");
        displays+=f==Finish::Storefront;
        patios+=f==Finish::Patio;
        upper+=c.z>3.6;
    }
    if((lot.kind==Kind::Store || lot.kind==Kind::Cafe) && displays<3)
        throw std::runtime_error("missing shop door or display glass");
    if(lot.kind==Kind::MixedUse && (displays<6 || !upper || !patios))
        throw std::runtime_error("mixed facade lost retail or apartment panes");
    if(lot.kind==Kind::HighRise && (!upper || patios))
        throw std::runtime_error("office curtain wall glazing");
}
void checkLayout(std::uint64_t seed) {
    const auto district=plan(seed);
    for(const auto &lot:district.parcels) checkWindows(lot);
    const auto a=streetProps(district,seed),b=streetProps(district,seed);
    if(!streetPropValid(district,a) || a.size()!=b.size() || a.size()<9)
        throw std::runtime_error("invalid street scene");
    unsigned lamps=0,trees=0;
    for(std::size_t i=0;i<a.size();++i) {
        const auto &o=a[i];
        const auto &repeat=b[i];
        if(o.center.x!=repeat.center.x || o.center.y!=repeat.center.y || o.center.z!=repeat.center.z ||
           o.half.x!=repeat.half.x || o.half.y!=repeat.half.y || o.half.z!=repeat.half.z ||
           o.mesh!=repeat.mesh || o.variation!=repeat.variation)
            throw std::runtime_error("repeat changed street scene");
        const bool tree=o.mesh==PropMesh::Tree;
        const auto &road=o.center.x<district.roads.front().b.x ? district.roads.front() : district.roads.back();
        const double offset=std::abs(o.center.y)-road.halfWidth;
        const double width=tree?pitHalfWidth:o.half.y;
        if(offset-width<.18 || road.sidewalkWidth-offset-width<1.5)
            throw std::runtime_error("curb or pedestrian lane obstructed");
        double reach=.22;
        if(tree) {
            ++trees;
            const auto form=treeForm(o.variation);
            reach=std::max(form.radiusX,form.radiusY);
            if(form.height<5.5 || form.height>7.2 || 2.5*form.height/6.4<2.35 ||
               reach<1.8 || o.half.x>.23 || o.half.y>.23)
                throw std::runtime_error("tree clearance or crown envelope");
            for(const auto &lot:district.parcels) {
                const auto r=lot.footprint;
                if(o.center.x+reach>r.x0 && o.center.x-reach<r.x1 &&
                   o.center.y+reach>r.y0 && o.center.y-reach<r.y1)
                    throw std::runtime_error("tree enters a building reservation");
            }
        } else if(o.mesh==PropMesh::Lamp) {
            ++lamps;
            const auto height=o.center.z+o.half.z-sidewalkZ;
            if(height<6.4 || height>7.2 || armReach<1.2 || armReach>1.6 || armReach<=offset)
                throw std::runtime_error("luminaire height or reach");
        }
        if(o.center.x+reach>-7.50 && o.center.x-reach<0.)
            throw std::runtime_error("crosswalk obstructed");
        const auto base=streetFootprint(o);
        if(base.x1>-6.15 && base.x0<-1.35)
            throw std::runtime_error("fixture overlaps dropped curb");
        for(const auto &bay:parkingBays)
            if(bay.y*o.center.y>0 && std::abs(bay.x-o.center.x)<bayHalfLength+reach)
                throw std::runtime_error("parking clearance");
        for(std::size_t j=0;j<i;++j) {
            const auto &other=a[j];
            if(tree && other.mesh==PropMesh::Tree && o.variation==other.variation)
                throw std::runtime_error("duplicate tree form");
            if(o.center.y*a[j].center.y>0 && std::abs(o.center.x-a[j].center.x)<6.)
                throw std::runtime_error("curb spacing");
        }
    }
    if(!lamps || !trees || trees+lamps!=a.size())
        throw std::runtime_error("expected only trees and lamps");
    for(const auto &road:district.roads) for(double side:{-1.,1.}) {
        const StreetProp *previous=nullptr;
        unsigned fixtures=0;
        for(const auto &o:a) {
            if(o.center.y*side<0 || o.center.x<road.a.x || o.center.x>=road.b.x) continue;
            if(previous && (o.mesh==previous->mesh || o.center.x-previous->center.x<6.))
                throw std::runtime_error("curb spacing or alternation");
            previous=&o;
            ++fixtures;
        }
        if(&road==&district.roads.back() && side>0 && fixtures!=5)
            throw std::runtime_error("incomplete local curb");
    }
}
}

int main() try {
    for(std::uint64_t seed=0;seed<256;++seed) checkLayout(seed);
    checkLayout(74821);
    std::cout<<"PASS 257 deterministic streets, 1.5 m walking lane, 2.35 m crown clearance, parking and crossing clear\n";
} catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
