#include "scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace omg::shop {
namespace {
constexpr double eps=1e-7, step=.10, radius=.26;
void require(bool pass,const char *error) { if(!pass) throw std::runtime_error(error); }

Point axis(double yaw) { return {std::cos(yaw),std::sin(yaw),0}; }
Point perpendicular(Point p) { return {-p.y,p.x,0}; }
double dot(Point a,Point b) { return a.x*b.x+a.y*b.y; }
double support(const Box &b,Point t) {
    const auto u=axis(b.yaw);
    return b.half.x*std::abs(dot(u,t))+b.half.y*std::abs(dot(perpendicular(u),t));
}
bool intersects(const Box &a,const Box &b) {
    if(std::abs(a.center.z-b.center.z)>=a.half.z+b.half.z-eps) return false;
    const Point d{a.center.x-b.center.x,a.center.y-b.center.y,0};
    const auto u=axis(a.yaw),v=axis(b.yaw);
    return std::ranges::all_of(std::array{u,perpendicular(u),v,perpendicular(v)},[&](Point t) {
        return std::abs(dot(d,t))<support(a,t)+support(b,t)-eps;
    });
}
Box region(Rect r,double height) {
    return {{(r.x0+r.x1)*.5,(r.y0+r.y1)*.5,height*.5},
            {(r.x1-r.x0)*.5,(r.y1-r.y0)*.5,height*.5},0,"reserve",false,false};
}
bool blocks(const Box &b,Point p) {
    const auto z0=b.center.z-b.half.z,z1=b.center.z+b.half.z;
    if(!b.solid || z1<=.018 || z0>=1.90) return false;
    const Point delta{p.x-b.center.x,p.y-b.center.y,0},u=axis(b.yaw);
    const double dx=std::max(0.,std::abs(dot(delta,u))-b.half.x);
    const double dy=std::max(0.,std::abs(dot(delta,perpendicular(u)))-b.half.y);
    return dx*dx+dy*dy<radius*radius-eps;
}
}

void validate(const Shop &shop) {
    const auto &s=shop.scene;
    require(s.floors==1 && s.cores.empty() && s.shopFrontage>=0 && s.shopFrontage<=3 &&
            s.shellLevel.size()==s.shell.size() && s.facade.size()==s.shell.size(),"invalid shop envelope");
    require(shop.upper.frontageSide==s.shopFrontage && shop.upper.pivot.z==deckTop &&
            shop.upper.width==2*halfWidth && shop.upper.depth==2*halfDepth,"invalid upper slab socket");
    require(s.callsCommercial==1 && !s.callsA && !s.callsB,"shop did not sample commercial model");
    require(!s.portals.empty() && s.portals.front().kind==highrise::Kind::Entrance,"missing shop entrance");
    require(s.walls.size()==1 && s.walls.front().kind==highrise::WallKind::GlassCurtain &&
            s.walls.front().no_tall_wall_furniture,"missing retail glazing setback");
    const bool cafe=s.mode==highrise::Mode::Apartment;
    require(s.portals.size()==(cafe?1:2) && s.rooms.size()==s.portals.size(),"missing service door");
    const auto keyCount=[&](const char *name) {
        return std::ranges::count(s.props,name,&Prop::asset);
    };
    require(cafe?(keyCount("cafe_bar")==1&&keyCount("cafe_round")>=2&&keyCount("cafe_pastry")==1&&
                 keyCount("cafe_booth")>=1):
        (keyCount("store_checkout")==1&&keyCount("store_cooler")>=1&&keyCount("store_hot")==1&&
                 keyCount("store_gondola")>=2&&keyCount("store_gondola")<=4),"missing shop functions");
    require(!shop.clear.empty() && !shop.reach.empty(),"retail plan missed circulation");
    const auto &wall=s.walls.front();
    const auto &entrance=s.portals.front();
    const double n=wall.axisX?entrance.inward.y:entrance.inward.x;
    const double pos=wall.plane+n*(wall.thickness+highrise::curtainClearance)*.5;
    const double width=highrise::curtainClearance*.5;
    const double mid=(wall.lo+wall.hi)*.5, span=(wall.hi-wall.lo)*.5;
    const auto setback=Box{{wall.axisX?mid:pos,wall.axisX?pos:mid,1.7},
                           {wall.axisX?span:width,wall.axisX?width:span,1.7},
                           0,"retail curtain setback",false,false};
    const auto into=entrance.inward, across=Point{into.y,-into.x,0};
    const auto &waiting=shop.clear.front();
    const auto widthOn=[](Rect q,Point a) {
        return std::abs(a.x)*(q.x1-q.x0)+std::abs(a.y)*(q.y1-q.y0);
    };
    require(widthOn(waiting,cafe?into:across)>=(cafe?1.40:1.50)-eps,"short shop queue");
    if(!cafe) {
        const auto nRack=keyCount("store_gondola");
        std::vector<const Box*> racks;
        for(const auto &p:s.props) if(p.asset=="store_gondola") racks.push_back(&p.box);
        std::ranges::sort(racks,{},[&](const Box *b){return dot(b->center,across);});
        for(std::size_t i=0;i<racks.size();++i) {
            const auto &b=*racks[i];
            require(std::abs(dot(into,axis(b.yaw)))>.9999 &&
                    std::abs(dot(b.center,into)-dot(racks[0]->center,into))<eps,
                    "gondolas are not aligned");
            if(i) {
                const auto &a=*racks[i-1];
                require(dot(b.center,across)-dot(a.center,across)-support(a,across)-support(b,across)
                        >=1.10-eps,"gondola aisle narrower than 1.1m");
            }
        }
        require(shop.clear.size()>=std::size_t(nRack)+5,"missing shop aisle reserves");
        require(widthOn(shop.clear[2],into)>=1.10-eps && widthOn(shop.clear[3],into)>=1.10-eps,
                "shelf cross aisle not wide enough");
    }
    const auto &r=s.rooms.front();
    for(std::size_t i=0;i<s.props.size();++i) {
        const auto &p=s.props[i]; const auto &b=p.box;
        if(b.half.z*2>=highrise::tallFurnitureHeight)
            require(!intersects(b,setback),"shop window blocked by tall furniture");
        if(p.asset=="store_cooler" || p.asset=="cafe_bar" || p.asset=="cafe_pastry") {
            const double gap=rearY-dot(b.center,into)-support(b,into);
            require(gap>=-eps && gap<=.065,"fixed service fixture not backed by rear wall");
        }
        require(std::abs(b.center.x-r.center.x)+support(b,{1,0,0})<=r.half.x+eps &&
                std::abs(b.center.y-r.center.y)+support(b,{0,1,0})<=r.half.y+eps &&
                b.center.z-b.half.z>=-eps && b.center.z+b.half.z<=3.40+eps,
                "furniture outside envelope");
        for(const auto &a:s.shell)
            if(b.solid && a.solid && intersects(a,b))
                throw std::runtime_error("fixture intersects shell: "+p.asset+" / "+a.material);
        for(std::size_t j=0;j<i;++j)
            if(b.solid && s.props[j].box.solid && intersects(b,s.props[j].box))
                throw std::runtime_error("fixture overlap: "+p.asset+" / "+s.props[j].asset);
        for(const auto &q:shop.clear)
            if(b.solid && intersects(region(q,1.9),b))
                throw std::runtime_error("queue or aisle overlap: "+p.asset);
    }

    // Static layout flood with real capsule-radius clearance. Portal apertures
    // are traversable in their open state, door motion is tested separately.
    const int nx=int(std::ceil(2*(r.half.x+1.)/step)),ny=int(std::ceil(2*(r.half.y+1.)/step));
    const double x0=r.center.x-.5*nx*step, y0=r.center.y-.5*ny*step;
    const auto point=[&](int i) {return Point{x0+(i%nx+.5)*step,y0+(i/nx+.5)*step,0};};
    std::vector<unsigned char> field(nx*ny,0);
    std::vector<int> queue;
    queue.reserve(field.size());
    for(int i=0;i<nx*ny;++i) {
        const auto p=point(i);
        field[i]=std::ranges::any_of(s.shell,[&](const Box &b){return blocks(b,p);}) ||
            std::ranges::any_of(s.props,[&](const Prop &b){return blocks(b.box,p);});
    }
    const auto nearest=[&](Point p) {
        const int x=std::clamp(int((p.x-x0)/step),0,nx-1),y=std::clamp(int((p.y-y0)/step),0,ny-1);
        int selected=-1; double best=.155*.155;
        for(int j=std::max(0,y-2);j<=std::min(ny-1,y+2);++j)
            for(int i=std::max(0,x-2);i<=std::min(nx-1,x+2);++i) {
                const int k=j*nx+i;
                const auto posn=point(k);
                const auto d=std::pow(posn.x-p.x,2)+std::pow(posn.y-p.y,2);
                if(field[k]!=1 && d<best) {best=d;selected=k;}
            }
        return selected;
    };
    int start=nearest({s.entry.x-.53*entrance.inward.x,s.entry.y-.53*entrance.inward.y,0});
    require(start>=0,"door approach blocked");
    field[start]=2; queue.push_back(start);
    for(std::size_t i=0;i<queue.size();++i) {
        int k=queue[i],x=k%nx,y=k/nx;
        for(auto [a,b]:std::array<std::array<int,2>,4>{{{x+1,y},{x-1,y},{x,y+1},{x,y-1}}}) {
            if(a<0||b<0||a>=nx||b>=ny)continue;
            int j=b*nx+a; if(!field[j]){field[j]=2;queue.push_back(j);}
        }
    }
    for(const auto &p:shop.reach) {
        const auto k=nearest(p);
        if(k<0 || field[k]!=2)
            throw std::runtime_error("shop route disconnected at "+std::to_string(p.x)+","+std::to_string(p.y));
    }
    for(const auto &d:s.portals) {
        const int k=nearest({d.center.x+.48*d.inward.x,d.center.y+.48*d.inward.y,0});
        require(k>=0 && field[k]==2,"shop portal not reached");
    }
}
} // namespace omg::shop
