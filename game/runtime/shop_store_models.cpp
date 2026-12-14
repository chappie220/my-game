#include "game/runtime/shop_models.hpp"
#include "game/runtime/home_hud_font.hpp"
#include "engine/settlement/furnishing_items.hpp"

#include <array>
#include <stdexcept>
#include <utility>

namespace omg::shop {
namespace {
using namespace city::home::craft;
using city::home::Finish;
using city::home::Vec;
constexpr Paint enamel{{.77,.81,.76},Finish::Lacquer,.34f},
    pine{{.017,.145,.125},Finish::Lacquer,.33f},
    jade{{.032,.43,.31},Finish::Lacquer,.38f},
    citrus{{.94,.43,.037},Finish::Lacquer,.35f},
    warm{{1.,.55,.19},Finish::Luminous,.48f},
    cold{{.63,.88,.97},Finish::Luminous,.35f},
    navy{{.026,.056,.086},Finish::Lacquer,.23f};
constexpr std::array<Color,9> labels{{
    {.74,.052,.018},{.013,.29,.20},{.035,.20,.51},{.93,.49,.027},
    {.41,.082,.15},{.12,.44,.023},{.74,.21,.03},{.054,.36,.54},{.68,.53,.31}
}};
Paint pack(int i) { return {labels[std::size_t(i)%labels.size()],Finish::Paper,.56f}; }

// Metric relief printed on a face with local normal +Y. This uses the same
// built-in glyph source as the HUD, not an external font or a decal texture.
void print(const Maker &m, Vec at, std::u32string_view words, double size, Paint color) {
    const double step=size/7.;
    double offset=(3.*double(words.size())-1.)*step;
    for (const char32_t ch:words) {
        auto glyph=city::home::hud::bitmap(ch,7);
        for (int row=0; row<7; ++row)
            for (int x=0; x<5;) {
                if (!glyph.coverage[row*5+x]) { ++x; continue; }
                const int start=x++;
                while (x<5 && glyph.coverage[row*5+x]) ++x;
                m.panel(at+X*(offset-(x+start-1)*step*.5)+Z*((3-row)*step),
                        -X*((x-start)*step),Z*step,color);
            }
        offset-=6.*step;
    }
}

void priceRail(const Maker &m,double w,int n,Paint face) {
    m.box({0,0,0},{w,.018,.041},face);
    for (int i=0;i<n;++i) {
        const double x=((i+.5)/n-.5)*w;
        m.panel({x,.010,0},-X*.109,Z*.032,i%3?pulp:citrus);
        for(int j=0;j<3;++j)
            m.panel({x+.011+.012*j,.011,0},-X*.007,Z*(.009+.003*j),ink);
        m.panel({x-.024,.011,0},-X*.026,Z*.005,ink);
    }
}

// Closed, shouldered PET bottle and aluminium tin profiles share the
// placement grid. Caps, labels and rolled rims are separate material bands.
void drink(const Maker &m,int code,bool bottle) {
    const auto hue=pack(code);
    const auto tint=code%3==0?pine:code%3==1?navy:citrus;
    if (bottle) {
        m.turn({},{{.033,0},{.042,.009},{.042,.047},{.040,.052}},tint,10);
        m.turn({0,0,.052},{{.041,0},{.041,.096}},hue,10);
        m.turn({0,0,.148},{{.040,0},{.042,.007},{.041,.033},{.034,.048},
                           {.019,.066},{.018,.080}},tint,10);
        m.turn({0,0,.228},{{.021,0},{.021,.017},{.019,.019}},enamel,10);
    } else {
        m.turn({},{{.033,0},{.033,.005},{.040,.014},{.040,.179},
                   {.034,.188},{.034,.192}},hue,10);
        m.turn({0,0,.192},{{.035,0},{.035,.004}},steel,10);
    }
    m.panel({0,.0414,.113},-X*.042,Z*.014,enamel);
    m.panel({.003,.0415,.094},-X*.029,Z*.007,pulp);
}

void carton(const Maker &m,int code) {
    auto hue=pack(code);
    m.box({0,0,.091},{.111,.12,.182},hue);
    for (int sign:{-1,1}) {
        const auto side=m.at({},X*double(sign));
        side.quad({.0555,.06,.182},{-.0555,.06,.182},
                  {-.0555,.002,.224},{.0555,.002,.224},enamel);
        const Vec p{.0555,-.06,.182};
        const auto i=side.start();
        side.vertex(p,X,Y,{0,0},hue);
        side.vertex({.0555,.06,.182},X,Y,{.12,0},hue);
        side.vertex({.0555,0,.224},X,Y,{.06,.042},hue);
        side.triangle(i,i+1,i+2);
    }
    m.box({0,0,.231},{.111,.004,.014},hue);
    m.panel({0,.0605,.126},-X*.11,Z*.047,enamel);
    m.panel({0,.061,.125},-X*.066,Z*.012,navy);
    m.panel({0,.0605,.026},-X*.11,Z*.018,pulp);
}

void packet(const Maker &m,int code) {
    // Gusseted pouch with a raised, heat-sealed lip.
    const auto hue=pack(code);
    m.soft({0,0,.093},{.128,.093,.186},.031,hue);
    m.box({0,0,.187},{.131,.010,.022},hue);
    m.panel({0,.047,.102},-X*.078,Z*.046,pulp);
    m.panel({0,.0475,.101},-X*.057,Z*.016,pine);
    m.panel({0,.0056,.192},-X*.11,Z*.003,enamel);
}

void gondola(const Maker &m) {
    m.soft({0,0,.060},{1.78,.706,.12},.024,iron);
    m.box({0,0,.73},{1.32,.035,1.22},enamel);
    for (double x:{-.66,0.,.66})
        m.box({x,0,.762},{.028,.047,1.284},steel);
    m.soft({0,0,1.395},{1.34,.069,.069},.012,pine);
    for (int s:{-1,1}) {
        // Four height-adjustable shelves on each long side, each carrying
        // several product families in front-facing runs, with packing depth.
        const auto side=m.at({},X*double(s));
        for(int j=0;j<4;++j) {
            const double z=.164+.292*j;
            side.box({0,.178,z-.012},{1.30,.319,.024},enamel);
            priceRail(side.at({0,.347,z-.005}),1.30,5,j%2?pine:jade);
            for(int i=0;i<10;++i) {
                const int colour=(i/3)+j*2+(s<0?3:0);
                const double x=(i-4.5)*.128;
                if(j==0 || j==3) {
                    carton(side.at({x,.245,z}),colour);
                    if(i%4) carton(side.at({x,.111,z}),colour);
                } else {
                    drink(side.at({x,.265,z}),colour,j==1);
                    drink(side.at({x,.144,z}),colour,j==1);
                }
            }
        }
        // Endcaps face the transverse aisles. Keep both sides stocked.
        const auto end=m.at({s*.680,0,0},Y*double(-s));
        end.box({0,0,.766},{.702,.034,1.292},maple);
        end.soft({0,.092,1.336},{.723,.174,.18},.018,pine);
        print(end,{0,.180,1.335},U"SNACKS",.070,enamel);
        for(int j=0;j<4;++j) {
            const auto z=.163+j*.280;
            end.box({0,.107,z-.012},{.696,.18,.024},enamel);
            priceRail(end.at({0,.205,z-.008}),.70,3,iron);
            for(int i=0;i<5;++i)
                packet(end.at({(i-2.)*.137,.127,z}),j+(s<0?4:1)+i/3);
        }
    }
}

void cooler(const Maker &m) {
    // Gangable six-door refrigerated case with depth behind the frame,
    // ventilated plinth, door seals, pulls and inset shelf lighting.
    constexpr double pitch=.762;
    m.soft({0,-.313,1.115},{4.65,.105,2.23},.021,navy);
    m.box({0,-.028,.133},{4.622,.650,.266},iron);
    for (int i=0;i<6;++i) {
        const auto bay=m.at({(i-2.5)*pitch,0,0});
        for(int j=0;j<5;++j)
            bay.box({0,.299,.072+.029*j},{.677,.015,.012},steel);
        for(int j=0;j<5;++j) {
            const double z=.287+j*.335;
            bay.box({0,-.03,z-.01},{.710,.448,.020},enamel);
            priceRail(bay.at({0,.205,z-.005}),.71,3,iron);
            for(int k=0;k<6;++k)
                drink(bay.at({(k-2.5)*.112,.09,z}),i+j/2+k/3,j!=1 && j!=3);
        }
        const double x=(i%2?-.317:.317);
        for(double z:{.78,1.32})
            bay.rod({x,.282,z},{x,.354,z},.012,steel);
        bay.rod({x,.354,.756},{x,.354,1.344},.016,steel);
        for(double side:{-1.,1.})
            bay.box({side*.35,.258,1.109},{.018,.057,1.677},iron);
        bay.box({-.329,.221,1.109},{.008,.015,1.622},cold);
    }
    for(int i=0;i<=6;++i)
        m.box({(i-3)*pitch,.005,1.113},{.041,.56,1.69},navy);
    m.soft({0,-.02,2.076},{4.65,.631,.248},.025,pine);
    m.box({0,.296,1.973},{4.56,.005,.016},cold);
    for(int i=0;i<3;++i) {
        auto section=m.at({(i-1.)*pitch*2,.298,2.09});
        print(section,{},std::array{U"WATER",U"JUICE",U"SODA"}[i],.096,enamel);
    }
}

void baseCabinet(const Maker &m,double w) {
    m.box({0,0,.063},{w-.086,.608,.126},iron);
    m.soft({0,0,.521},{w-.045,.672,.790},.021,pine);
    const int count=int(w/.084);
    for (int i=0;i<count;++i)
        m.box({((i+.5)/count-.5)*(w-.086),.343,.461},{.055,.014,.639},maple);
    m.soft({0,0,.944},{w,.76,.056},.024,porcelain);
    m.box({0,.341,.885},{w-.094,.014,.012},warm);
    for (int j=0;j<3;++j) {
        const double x=(j-1.)*(w-.095)/3.;
        m.box({x,-.344,.50},{(w-.115)/3.,.015,.70},oak);
        m.rod({x-.089,-.36,.79},{x+.089,-.36,.79},.012,steel);
    }
}

void checkout(const Maker &m) {
    baseCabinet(m,1.70);
    m.soft({0,.357,.552},{1.185,.026,.207},.012,pine);
    print(m,{0,.371,.553},U"CHECKOUT",.091,enamel);
    // Raised customer-facing pole display and cashier's opposite display.
    auto till=m.at({.235,-.095,.972});
    till.soft({0,0,.028},{.414,.25,.056},.012,iron);
    till.turn({0,0,.056},{{.048,0},{.036,.045},{.036,.236}},steel);
    for(double side:{-1.,1.}) {
        auto display=till.at({0,side*.059,.30},X*side);
        display.soft({},{.424,.046,.258},.021,ink);
        display.panel({0,.024,0},-X*.385,Z*.215,navy);
        display.panel({0,.025,.065},-X*.36,Z*.040,jade);
        print(display,{0,.026,-.01},U"18.50",.041,cold);
        display.panel({.052,.025,-.069},-X*.246,Z*.01,enamel);
    }
    // Scanner glass, receipt roll, contactless terminal and physical keys.
    m.soft({-.218,.077,.985},{.295,.255,.026},.011,steel);
    m.panel({-.218,.077,.999},X*.23,Y*.192,ink);
    m.panel({-.218,.077,1.},X*.184,Y*.009,citrus);
    m.soft({.645,-.16,1.039},{.199,.197,.134},.022,ink);
    m.panel({.645,-.168,1.107},X*.124,Y*.018,steel);
    m.panel({.645,-.15,1.130},X*.11,Y*.035+Z*.047,pulp);
    m.rod({.451,.249,.972},{.451,.249,1.085},.022,iron);
    const auto reader=m.tilted({.451,.249,1.108},-.48);
    reader.soft({},{.137,.201,.048},.014,ink);
    reader.panel({0,-.047,.0245},X*.106,Y*.063,cold);
    for (int i=0;i<3;++i) for (int j=0;j<3;++j)
        reader.box({(i-1.)*.033,.012+j*.023,.026},{.027,.017,.004},
                   j==2 && i==0 ? jade:steel);
    // Small impulse shelf at the outgoing end of the counter.
    m.soft({-.635,.093,1.010},{.367,.289,.076},.014,maple);
    for(int i=0;i<3;++i)
        carton(m.at({-.635+(i-1.)*.116,.143,1.048}),i+1);
}

void hot(const Maker &m) {
    baseCabinet(m,1.48);
    m.soft({0,0,1.005},{1.406,.639,.066},.019,steel);
    for (double x : {-.675,.675})
        for (double y : {-.276,.276})
            m.rod({x,y,1.038},{x,y,1.484},.016,iron);
    m.soft({0,0,1.542},{1.45,.659,.144},.020,pine);
    m.box({0,.146,1.464},{1.275,.107,.012},warm);
    print(m,{0,.331,1.54},U"HOT FOOD",.074,enamel);
    for(int i=0;i<3;++i) {
        auto tray=m.at({(i-1.)*.439,0,1.038});
        tray.soft({0,0,.025},{.422,.521,.050},.023,iron);
        tray.soft({0,0,.051},{.386,.484,.008},.004,pulp);
        for(int j=0;j<3;++j) for(int k=0;k<2;++k) {
            const auto roll=tray.at({(k-.5)*.179,(j-1.)*.15,.055});
            roll.turn({},{{.047,0},{.066,.022},{.067,.048},{.054,.067},{.033,.075}},
                      i==0?citrus:i==1?pulp:clay,10,true,1.22);
            for(int t=-1;t<=1;++t)
                roll.rod({t*.021-.007,-.015,.075},{t*.021+.007,.015,.075},.003,cream);
        }
        auto ticket=tray.tilted({0,.301,.048},.24);
        ticket.box({},{.18,.009,.073},ink);
        print(ticket,{0,.005,0},std::array{U"4.50",U"5.00",U"3.80"}[i],.027,enamel);
    }
}
} // namespace

Mesh storeMesh(const hillside::Prop &p) {
    city::home::Fitout fit;
    const Maker m{fit};
    if (p.asset=="store_checkout") checkout(m);
    else if (p.asset=="store_gondola") gondola(m);
    else if (p.asset=="store_hot") hot(m);
    else if (p.asset=="store_cooler") cooler(m);
    else if (p.asset=="store_plant") plant(m,1.,29);
    else throw std::invalid_argument("unknown convenience fixture: "+p.asset);

    // Everything is authored in local metres, bottom-centred. Fit the
    // complete detailed prototype, including trim and labels, to its one
    // authoritative solid envelope before instancing around box.center.
    auto &mesh=fit.mesh;
    mesh.finalize();
    const auto &h=p.box.half;
    const auto half=glm::vec3{h.x,h.y,h.z};
    const auto extent=glm::max(glm::abs(mesh.bounds.minimum),glm::abs(mesh.bounds.maximum));
    auto factor=glm::min(glm::vec3{1.f},half/extent);
    factor.z=std::min(1.f,2.f*half.z/(mesh.bounds.maximum.z-mesh.bounds.minimum.z));
    for (auto &v:mesh.vertices) {
        v.position.z-=mesh.bounds.minimum.z;
        v.position*=factor;
        v.position.z-=half.z;
        v.normal=glm::normalize(v.normal/factor);
        v.tangent={glm::normalize(glm::vec3(v.tangent)*factor),v.tangent.w};
    }
    mesh.finalize();
    return std::move(mesh);
}
} // namespace omg::shop
