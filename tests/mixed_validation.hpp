#pragma once

#include "tests/highrise_validation.hpp"

namespace omg::highrise {
inline void validateMixed(const Scene &s) {
    using validation::check;
    using validation::intersects;
    validate(s);
    check(s.mixedUse && s.floors==5 && s.mode==Mode::Apartment && s.retail.size()==2,
          "wrong mixed-use program");
    check(s.callsCommercial==2 && s.callsA==16,"unexpected or missing model invocations");
    check(s.retail[0].portal!=0 && s.retail[1].portal!=0 && s.retail[0].portal!=s.retail[1].portal,
          "shared residential and retail street entrance");
    check(s.retail[0].convenience!=s.retail[1].convenience,"expected two different retail types");
    for(int f=1;f<s.floors;++f) {
        std::array<int,2> facades{};
        for(std::size_t i=0;i<s.shell.size();++i) {
            if(s.shellLevel[i]!=f || !s.facade[i]) continue;
            const auto &b=s.shell[i];
            if((b.material=="shop_pane" || b.material=="balcony_pane") &&
               b.solid && b.center.y < -10.72) ++facades[0];
            if(b.material!="shop_sill" || b.half.y<.5 || std::abs(b.center.y)<10.95) continue;
            const double deck=b.center.z+b.half.z;
            check(std::abs(deck-altitude(s,f))<1e-6,"balcony step at floor");
            if(b.center.y<0 && b.solid) ++facades[1];
            int leaves=0,posts=0;
            for(const auto &q:s.shell) {
                if(q.center.y*b.center.y<0 || std::abs(q.center.x-b.center.x)>=b.half.x ||
                   std::abs(q.center.z-q.half.z-deck)>.03) continue;
                if(q.material=="balcony_pane" && q.half.z>1.) ++leaves;
                if(q.material=="balcony_metal" && q.half.z>.49 &&
                   std::abs(q.center.y)>std::abs(b.center.y)) ++posts;
            }
            check(leaves==2 && posts>=3,"missing full-height patio doors or anchored guard posts");
        }
        check(facades[0]>=6 && facades[1]>=2,"missing punched frontage windows or balconies");
    }
    for(const auto &r:s.retail) {
        const auto &unit=s.rooms.at(r.room);
        const double minY=s.portals.at(r.portal).center.y;
        check(r.reach.size()>=3 && r.reserve.size()>=3,"missing retail circulation policy");
        for(const auto &p:s.props) {
            if(p.level!=0 || !p.box.solid) continue;
            for(const auto &q:r.reserve) {
                if(q.material=="shop_curtain_setback" &&
                   p.box.half.z*2<tallFurnitureHeight) continue;
                check(!intersects(q,p.box),"obstructed shop glass, aisle or queue");
            }
        }
        for(const auto &p:r.reach)
            check(std::abs(p.x-unit.center.x)<=unit.half.x && p.y>=minY,
                  "retail functional target outside its own premises");
    }

    // Flood the assembled ground *inside* the street doors with all
    // internal gates treated as open. The sidewalk is excluded so street
    // access cannot disguise a shortcut between private and retail zones.
    constexpr double d=.10, radius=.26, x0=-15.6,y0=-10.70;
    constexpr int nx=312,ny=216;
    std::vector<unsigned char> cells(nx*ny);
    auto paint=[&](const Box &b) {
        if(!b.solid || b.center.z+b.half.z<=.023 || b.center.z-b.half.z>=1.90) return;
        const double c=std::cos(b.yaw),t=std::sin(b.yaw);
        const double rx=radius+std::abs(c)*b.half.x+std::abs(t)*b.half.y;
        const double ry=radius+std::abs(t)*b.half.x+std::abs(c)*b.half.y;
        const int loX=std::max(0,int(std::floor((b.center.x-rx-x0)/d)));
        const int loY=std::max(0,int(std::floor((b.center.y-ry-y0)/d)));
        const int hiX=std::min(nx-1,int(std::ceil((b.center.x+rx-x0)/d)));
        const int hiY=std::min(ny-1,int(std::ceil((b.center.y+ry-y0)/d)));
        for(int y=loY;y<=hiY;++y) for(int x=loX;x<=hiX;++x) {
            const double u=x0+(x+.5)*d-b.center.x,v=y0+(y+.5)*d-b.center.y;
            const double a=std::max(0.,std::abs(u*c+v*t)-b.half.x);
            const double q=std::max(0.,std::abs(-u*t+v*c)-b.half.y);
            if(a*a+q*q<radius*radius) cells[y*nx+x]=1;
        }
    };
    for(std::size_t i=0;i<s.shell.size();++i) if(s.shellLevel[i]==0) paint(s.shell[i]);
    for(auto &p:s.props) if(p.level==0) paint(p.box);
    auto nearest=[&](Point at) {
        const int x=int((at.x-x0)/d),y=int((at.y-y0)/d);
        double best=.16*.16; int pick=-1;
        for(int v=std::max(0,y-2);v<=std::min(ny-1,y+2);++v)
            for(int u=std::max(0,x-2);u<=std::min(nx-1,x+2);++u) {
                auto k=v*nx+u;
                if(cells[k]==1) continue;
                const double a=x0+(u+.5)*d-at.x,b=y0+(v+.5)*d-at.y;
                if(a*a+b*b<best) {best=a*a+b*b;pick=k;}
            }
        check(pick>=0,"unreachable ground target");
        return pick;
    };
    const auto doorCell=[&](std::size_t i) {
        const auto &p=s.portals.at(i);
        return nearest({p.center.x+.55*p.inward.x,p.center.y+.55*p.inward.y,0});
    };
    const int homes=doorCell(0),cafe=doorCell(s.retail[0].portal),store=doorCell(s.retail[1].portal);
    const auto fire=std::ranges::find_if(s.portals,[](const Portal &p){return p.level==0 && p.kind==Kind::Fire;});
    check(fire!=s.portals.end(),"missing ground fire door");
    const int fireCell=nearest({fire->center.x,fire->center.y-.55,0});
    const int liftCell=nearest({s.cores[0].lifts[1].x,s.cores[0].lifts[1].y-1.08,0});
    const auto flood=[&](int start,unsigned char mark) {
        check(cells[start]==0,"shops or residences share their inside corridor");
        std::vector<int> q;
        q.reserve(cells.size()); q.push_back(start); cells[start]=mark;
        for(std::size_t i=0;i<q.size();++i) {
            const int j=q[i],x=j%nx,y=j/nx;
            for(auto [u,v]:std::array<std::array<int,2>,4>{{{x-1,y},{x+1,y},{x,y-1},{x,y+1}}}) {
                if(u<0 || v<0 || u>=nx || v>=ny) continue;
                const int k=v*nx+u;
                if(cells[k]==0) {cells[k]=mark;q.push_back(k);}
            }
        }
    };
    flood(homes,2); flood(cafe,3); flood(store,4);
    check(cells[fireCell]==2 && cells[liftCell]==2,"residential core disconnected");
    for(std::size_t i=0;i<s.retail.size();++i)
        for(Point p:s.retail[i].reach)
            check(cells[nearest(p)]==3+i,"retail target unreachable inside its own shop");
}
} // namespace omg::highrise
