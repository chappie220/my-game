#include "game/hillside/style.hpp"
#include "game/runtime/home_hud_font.hpp"
#include "engine/settlement/furnishing_items.hpp"

namespace omg::shop {
namespace {
using namespace city::home::craft;
using city::home::Finish;
using city::home::Vec;

constexpr Paint forest{{.027f,.104f,.083f},Finish::Lacquer,.45f};
constexpr Paint saddle{{.38f,.119f,.042f},Finish::Leather,.59f};
constexpr Paint quartz{{.81f,.745f,.635f},Finish::Stone,.32f};
constexpr Paint bean{{.081f,.031f,.012f},Finish::Walnut,.48f};
constexpr Paint led{{.98f,.70f,.37f},Finish::Luminous,.34f};

// Local +Y faces the customer, so lettering advances along -X.
void sign(const Maker &m,Vec center,std::u32string_view line,double dot,Paint color) {
    const double origin=(6.*line.size()-1)*.5;
    for (std::size_t i=0;i<line.size();++i) {
        const auto g=city::home::hud::bitmap(line[i],7);
        for (int y=0;y<g.height;++y) {
            for (int x=0;x<g.width;) {
                if (!g.coverage[y*g.width+x]) { ++x; continue; }
                const int begin=x++;
                while (x<g.width && g.coverage[y*g.width+x]) ++x;
                const auto c=center+Vec{(origin-6.*i-.5*(begin+x))*dot,0.,(3.-y)*dot};
                m.panel(c,-X*((x-begin)*dot),Z*dot,color);
            }
        }
    }
}

void espresso(const Maker &m) {
    // Polished two-group machine with a recessed drip tray, portafilters,
    // insulated handles, steam wand and two demitasses at dispensing height.
    m.soft({0,0,.049},{.82,.50,.098},.031,ink);
    m.soft({0,-.12,.25},{.80,.24,.35},.045,forest);
    for (double x:{-.371,.371})
        m.soft({x,.068,.234},{.060,.282,.326},.022,steel);
    m.soft({0,0,.421},{.84,.493,.152},.037,forest);
    m.box({0,.244,.405},{.78,.012,.061},steel);
    m.box({0,.139,.104},{.668,.196,.012},steel);
    for (int i=-10;i<=10;++i)
        m.box({i*.03,.142,.112},{.010,.17,.004},ink);
    for (double x:{-.158,.158}) {
        m.turn({x,.143,.279},{{.051,0},{.062,.019},{.062,.068}},brass,16);
        m.rod({x,.143,.281},{x,.143,.235},.012,iron);
        m.rod({x,.164,.301},{x+.118,.291,.29},.014,bean,.025);
        tea(m.at({x,.142,.114}));
        for (int i=-1;i<=1;++i)
            m.soft({x+.045*i,.252,.405},{.028,.012,.025},.006,i==1?led:ink);
    }
    m.rod({-.304,.172,.36},{-.315,.289,.247},.009,steel);
    m.rod({-.315,.289,.247},{-.315,.289,.154},.009,steel);
    for(int i=-2;i<=2;++i)
        m.turn({.123*i,-.06,.498},{{.046,0},{.042,.052},{.026,.072}},china);
}

void bar(const Maker &m,double width) {
    m.box({0,0,.081},{width-.16,.64,.162},bean);
    m.soft({0,-.018,.56},{width-.045,.725,.90},.036,forest);
    const double pitch=(width-.14)/62.;
    for (int i=0;i<62;++i)
        m.soft({pitch*(i-30.5),.355,.542},{pitch*.74,.042,.791},.018,i%5?oak:maple);
    m.box({0,.371,.945},{width-.11,.024,.021},brass);
    m.soft({0,0,1.03},{width,.8,.071},.028,quartz);
    m.box({0,-.363,1.77},{width-.02,.049,1.416},forest);
    m.box({0,-.331,1.65},{width-.018,.031,.012},brass);
    // Three backlit menu boards, each separated by a timber reveal.
    for (int i=-1;i<=1;++i) {
        auto board=m.at({-i*1.417,-.308,2.06});
        board.soft({},{1.344,.061,.685},.024,walnut);
        board.panel({0,.031,0},-X*1.28,Z*.63,ink);
        board.box({0,.037,-.296},{1.274,.012,.010},led);
        board.panel({0,.033,.074},-X*.94,Z*.007,brass);
        sign(board,{0,.034,.18},i<0?U"COFFEE":i?U"BAKERY":U"TEA",.020,pulp);
        sign(board,{0,.034,-.029},i<0?U"ESPRESSO  12":i?U"TART      15":U"OOLONG    14",.012,china);
        sign(board,{0,.034,-.172},i<0?U"LATTE     18":i?U"CAKE      18":U"CHAI      17",.012,china);
    }
    espresso(m.at({.53,.01,1.0655}));
    // Hopper, dosing body and scale.
    auto mill=m.at({1.207,0,1.0655});
    mill.soft({0,0,.031},{.281,.386,.062},.020,ink);
    mill.turn({0,-.063,.062},{{.095,0},{.098,.25},{.104,.28}},steel,16);
    mill.turn({0,-.063,.342},{{.058,0},{.123,.145},{.123,.21}},bean,16);
    mill.turn({0,-.063,.552},{{.132,0},{.129,.023}},ink,16);
    mill.rod({0,.014,.273},{0,.092,.176},.022,iron);
    for(int i=0;i<3;++i) {
        const auto tower=m.at({1.612+i*.163,.06,1.0655});
        for(int j=0;j<6-i;++j)
            tower.turn({0,0,j*.025},{{.037,0},{.048,.104},{.049,.11}},j%2?pulp:china);
    }
    // Payment terminal, cup rack and ceramic planter on the pickup end.
    m.turn({-.645,.108,1.0655},{{.134,0},{.105,.016},{.026,.057},{.026,.167}},iron,12);
    const auto pos=m.tilted({-.645,.108,1.287},.283);
    pos.soft({},{.39,.041,.238},.013,ink);
    pos.panel({0,.021,0},-X*.351,Z*.199,forest);
    sign(pos,{0,.022,0},U"ORDER",.008,pulp);
    for(int i=0;i<6;++i)
        tea(m.at({-1.029-.185*(i%3),-.077+.186*(i/3),1.0655}));
    plant(m.at({-1.883,.020,1.0655}),.52,7);
}

void pastry(const Maker &m,double w,double h) {
    m.box({0,0,.08},{w-.123,.667,.16},bean);
    m.soft({0,0,.426},{w-.041,.75,.622},.032,forest);
    m.soft({0,0,.743},{w,.796,.044},.018,quartz);
    m.box({0,-.355,1.116},{w-.059,.044,.73},walnut);
    // Open serving case. Display rails support two tiers; shelves, pastries,
    // shelf labels and overhead lamp all stay within a single collision box.
    for (double s:{-1.,1.}) {
        const auto x=s*(w*.5-.047);
        m.rod({x,.344,.76},{x,.344,1.232},.014,brass);
        m.rod({x,.344,1.232},{x,.178,h-.025},.014,brass);
        m.rod({x,-.317,.76},{x,-.317,h-.025},.014,brass);
    }
    m.soft({0,-.076,h-.023},{w,.616,.046},.015,walnut);
    m.box({0,.161,h-.056},{w-.09,.041,.02},led);
    constexpr Paint sponge{{.56f,.235f,.055f},Finish::Linen,.78f};
    constexpr Paint berry{{.49f,.027f,.017f},Finish::Ceramic,.31f};
    for(int j=0;j<2;++j) {
        const auto z=.768+.328*j;
        m.soft({0,0,z},{w-.073,.676,.022},.011,steel);
        for (int i=-3;i<=3;++i) {
            const auto tray=m.at({i*.213,.087,z+.011});
            tray.turn({},{{.072,0},{.096,.009},{.093,.016}},china,16);
            if (j==0) {
                tray.turn({0,0,.016},{{.076,0},{.079,.061},{.072,.081}},sponge,16);
                tray.turn({0,0,.096},{{.073,0},{.078,.017},{.069,.023}},i%2?bean:cream,16);
                for(double u:{-.018,.018})
                    tray.turn({u,0,.119},{{.009,0},{.017,.015},{.005,.034}},berry,8);
            } else {
                for (int k=-2;k<=2;++k) {
                    const auto f=double(k*k);
                    tray.turn({k*.029,f*.009,.016},{{.018,0},{.033,.025},{.022,.057-.004*f},
                              {.009,.068-.004*f}},k%2?sponge:maple,10,true,.58);
                }
            }
        }
        for(double s:{-1.,1.}) {
            m.panel({s*.335,.34,z+.029},-X*.251,Z*.076,ink);
            sign(m,{s*.335,.341,z+.029},j?U"15":U"18",.007,pulp);
        }
    }
}

void roundTop(const Maker &m) {
    m.turn({},{{.244,0},{.246,.014},{.23,.031},{.076,.069},{.048,.121},
               {.048,.632},{.122,.69},{.15,.699}},iron,20);
    m.turn({0,0,.114},{{.051,0},{.051,.023}},brass,16);
    m.turn({0,0,.699},{{.367,0},{.387,.012},{.39,.036},{.384,.048},{.375,.051}},oak,24);
    m.turn({0,0,.72},{{.389,0},{.390,.007}},brass,24);
    m.turn({-.158,.101,.750},{{.067,0},{.081,.008},{.081,.012}},china,16);
    tea(m.at({-.158,.101,.762}));
    journal(m.at({.121,-.087,.750},{.935897,.352274,0}),forest);
}

void bentwood(const Maker &m) {
    legs(m,.377,.379,.404,walnut);
    m.turn({},{{.196,.386},{.224,.402},{.23,.430},{.224,.447}},walnut,20);
    m.turn({},{{.212,.447},{.216,.462},{.202,.484},{.152,.491}},teal,20);
    // Bent ash hoop, with its matching lower rail and woven vertical spindles.
    const auto edge=[](int i,double z) {
        const double a=i*.143;
        return Vec{.224*std::sin(a),-.211*std::cos(a)-.035*(z-.50),z};
    };
    for (int i=-8;i<8;++i) {
        m.rod(edge(i,.84),edge(i+1,.84),.023,oak);
        m.rod(edge(i,.592),edge(i+1,.592),.015,walnut);
    }
    for (int i=-8;i<=8;i+=2) {
        const bool post=std::abs(i)==8;
        m.rod(edge(i,post?.411:.59),edge(i,.841),post?.021:.009,post?walnut:maple);
    }
}

void banquette(const Maker &m,double width) {
    m.box({0,0,.20},{width-.090,.643,.4},walnut);
    m.soft({0,-.289,.679},{width,.136,.995},.052,walnut);
    m.box({0,.318,.239},{width-.095,.029,.024},brass);
    m.soft({0,.054,.438},{width-.029,.614,.14},.069,saddle);
    constexpr int ribs=16;
    const auto pitch=(width-.05)/ribs;
    for(int i=0;i<ribs;++i) {
        const auto pad=m.tilted({(i-7.5)*pitch,-.192,.807},.101);
        pad.soft({},{pitch-.002,.132,.639},.063,saddle);
    }
    m.rod({-.5*width,-.204,1.126},{.5*width,-.204,1.126},.009,brass);
}
} // namespace

Mesh cafeMesh(const hillside::Prop &p) {
    city::home::Fitout fit;
    const Maker maker{fit};
    const auto w=p.box.half.x*2, h=p.box.half.z*2;
    if (p.asset=="cafe_bar") bar(maker,w);
    else if (p.asset=="cafe_pastry") pastry(maker,w,h);
    else if (p.asset=="cafe_round") roundTop(maker);
    else if (p.asset=="cafe_chair") bentwood(maker);
    else if (p.asset=="cafe_booth") banquette(maker,w);
    else if (p.asset=="cafe_planter") plant(maker,.82,316);
    else throw std::invalid_argument("unregistered cafe fixture: "+p.asset);

    // Keep the ground contact exact, including the curved feet. Any tiny
    // profile overshoot is fitted to the declared oriented physical envelope.
    auto &mesh=fit.mesh;
    mesh.finalize();
    const auto mid=(mesh.bounds.maximum+mesh.bounds.minimum)*.5f;
    const auto span=mesh.bounds.maximum-mesh.bounds.minimum;
    const glm::vec3 size{w,p.box.half.y*2,h};
    const auto scale=glm::min(size/span,glm::vec3(1.f));
    for(auto &v:mesh.vertices) {
        v.position=(v.position-mid)*scale;
        v.position.z+=.5f*(span.z*scale.z-size.z);
        v.normal=glm::normalize(v.normal/scale);
        v.tangent=glm::vec4(glm::normalize(glm::vec3(v.tangent)*scale),v.tangent.w);
    }
    mesh.finalize();
    return std::move(mesh);
}
} // namespace omg::shop
