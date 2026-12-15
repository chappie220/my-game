#include "engine/planet/macro_field.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace omg::planet {
namespace {
using D=glm::dvec3;
struct Basis { D n,u,v; };
constexpr std::array<Basis,6> bases{{
    {{1,0,0},{0,0,-1},{0,1,0}},{{-1,0,0},{0,0,1},{0,1,0}},
    {{0,1,0},{1,0,0},{0,0,-1}},{{0,-1,0},{1,0,0},{0,0,1}},
    {{0,0,1},{1,0,0},{0,1,0}},{{0,0,-1},{-1,0,0},{0,1,0}}
}};
struct Budget {unsigned intervals,candidates;};
constexpr std::array budgets{Budget{},Budget{8,1},Budget{12,1},Budget{16,1},Budget{24,2},Budget{32,4}};
std::uint64_t mix(std::uint64_t h) noexcept {
    h=(h^(h>>30))*0xbf58476d1ce4e5b9ull;
    h=(h^(h>>27))*0x94d049bb133111ebull;
    return h^(h>>31);
}
float jitter(std::uint64_t h) noexcept {return float(mix(h)>>40)*0x1p-23f-1.f;}
unsigned face(D d) noexcept {
    const auto a=glm::abs(d);
    const unsigned axis=a.x>=a.y&&a.x>=a.z?0u:a.y>=a.z?1u:2u;
    return 2*axis+unsigned(d[axis]<0.);
}
unsigned index(unsigned f,unsigned x,unsigned y,unsigned n) noexcept {
    return (f*(n+1)+y)*(n+1)+x;
}
D knot(unsigned f,unsigned x,unsigned y,unsigned n) {
    // Form a common integer ratio before normalizing; adjacent faces
    // represent the same point even where their axes have opposite signs.
    const auto& b=bases[f];
    return glm::normalize(double(n)*b.n+(2.*x-n)*b.u+(2.*y-n)*b.v);
}
float unit(float x) noexcept {return std::clamp(x,0.f,1.f);}
constexpr auto maximum=6*(MacroField::cap+1)*(MacroField::cap+1);
struct PointSample {macro::Features input{};};
double rank(unsigned n,const std::array<PointSample,maximum>& queries,
            const std::array<MacroSample,maximum>& data) {
    double edgeVariation{}, edgeCoherence{}, ecology{}, coast{}, eligible{}, connectivity{}, preservation{};
    unsigned edges{};
    for(unsigned f=0;f<6;++f) for(unsigned y=0;y<=n;++y) for(unsigned x=0;x<=n;++x){
        const auto i=index(f,x,y,n);
        const auto& b=queries[i].input;
        const auto& q=data[i];
        const double before=4200.*b[0], after=before+q.meters;
        const bool stableDry=after>20. && b[4]<.42f && b[2]<.85f;
        const double suitability=stableDry?q.suitability:0.;
        const double shore=1.-std::min(1.,std::abs(after)/450.);
        coast+=shore*(1.-std::min(1.,std::abs(q.meters)/350.));
        preservation+=std::abs(q.meters)/(250.+std::abs(before));
        eligible+=suitability;
        for(auto [dx,dy]:std::array{std::pair{1u,0u},std::pair{0u,1u}}){
            if(x+dx>n||y+dy>n) continue;
            ++edges;
            const auto j=index(f,x+dx,y+dy,n);
            const auto& p=data[j];
            const auto& a=queries[j].input;
            const double neighbor=4200.*a[0]+p.meters;
            edgeVariation+=std::abs(q.meters-p.meters)/380.;
            ecology+=std::abs(q.moisture-p.moisture);
            if((after>=0)!=(neighbor>=0)) edgeCoherence+=std::min(1.,std::abs(after-neighbor)/600.);
            if(neighbor>20.&&a[4]<.42f&&a[2]<.85f)
                connectivity+=std::min(suitability,double(p.suitability));
        }
    }
    const double nodes=6.*(n+1)*(n+1);
    // Coastline and neighboring-site score is a coarse transport prior,
    // not a claim that those neighboring sites already have a roadway.
    return (1.5*coast+2.2*eligible-.26*preservation)/nodes+
           (1.2*connectivity-.42*edgeVariation-.21*edgeCoherence-.82*ecology)/edges;
}
}
MacroOptions macroOptions(unsigned tier) {
    if(tier>=budgets.size()) throw std::invalid_argument("unknown planet AI effort");
    if(!tier) return {};
    static const auto modelId=macro::Model::embedded().id();
    return {tier,1,modelId};
}
void validateMacro(MacroOptions cfg) {
    if(cfg!=macroOptions(cfg.tier)) throw std::invalid_argument("unsupported planet AI model or revision");
}
MacroSample MacroField::at(D d) const noexcept {
    if(!intervals) return {};
    const auto f=face(d);
    const auto& b=bases[f];
    const auto scale=glm::dot(d,b.n);
    if(!(scale>0.)) return {};
    const auto coord=[&](D axis){
        return std::clamp(.5*(glm::dot(d,axis)/scale+1.)*intervals,0.,double(intervals));
    };
    const auto u=coord(b.u), v=coord(b.v);
    const auto x=std::min(unsigned(u),intervals-1),y=std::min(unsigned(v),intervals-1);
    // Cubic smoothstep flattens the transverse derivative at shared edges.
    const auto smooth=[](double t){return float(t*t*(3.-2.*t));};
    const auto dx=smooth(u-x),dy=smooth(v-y);
    const auto& a=samples[index(f,x,y,intervals)];
    const auto& c=samples[index(f,x+1,y,intervals)];
    const auto& e=samples[index(f,x,y+1,intervals)];
    const auto& g=samples[index(f,x+1,y+1,intervals)];
    const auto blend=[&](auto field){return std::lerp(std::lerp(a.*field,c.*field,dx),
                                            std::lerp(e.*field,g.*field,dx),dy);};
    return {blend(&MacroSample::meters),blend(&MacroSample::moisture),blend(&MacroSample::suitability)};
}
void buildMacro(const Definition& world,MacroField& out) {
    validateMacro(world.macro);
    out=MacroField{};
    if(!world.macro.tier) return;
    const auto start=std::chrono::steady_clock::now();
    const auto step=budgets[world.macro.tier];
    const unsigned n=step.intervals, count=6*(n+1)*(n+1);
    const auto model=macro::Model::embedded();
    std::array<PointSample,maximum> queries;
    std::array<MacroSample,maximum> scratch;
    for(unsigned f=0;f<6;++f) for(unsigned y=0;y<=n;++y) for(unsigned x=0;x<=n;++x)
        queries[index(f,x,y,n)].input=macroInputs(world,knot(f,x,y,n));
    double best=-std::numeric_limits<double>::infinity();
    for(unsigned i=0;i<step.candidates;++i) {
        const auto key=mix(world.seed+std::uint64_t(i)*0x9e3779b97f4a7c15ull);
        // The baseline candidate is unmodified. Alternate plausible teachers
        // share the trained weights but change erosion/climate priors slightly.
        const float erosion=i?.13f*jitter(key):0.f;
        const float climate=i?.09f*jitter(key+8713):0.f;
        const float travel=i?.07f*jitter(key+5381):0.f;
        for(unsigned j=0;j<count;++j){
            auto f=queries[j].input;
            const float near=f[1];
            f[3]=unit(f[3]+climate*(.42f+.58f*near));
            f[5]=unit(f[5]+erosion*(1.f-near));
            f[6]=unit(f[6]-erosion*near);
            f[7]=unit(f[7]+travel);
            const auto q=model.infer(f);
            const float meters=std::clamp(q[0],-1.f,1.f)*(104.f+180.f*near);
            const float rankValue=unit(q[2]);
            scratch[j]={meters,std::clamp(q[1],-1.f,1.f)*.22f,rankValue};
        }
        const double scored=rank(n,queries,scratch);
        if(scored>best){
            best=scored;
            out.metrics.winner=i;
            std::copy_n(scratch.begin(),count,out.samples.begin());
        }
    }
    std::uint64_t digest=14695981039346656037ull;
    for(unsigned j=0;j<count;++j) {
        const auto& q=out.samples[j];
        for(float x:{q.meters,q.moisture,q.suitability})
            digest=(digest^std::bit_cast<std::uint32_t>(x))*1099511628211ull;
    }
    out.options=world.macro;
    out.seed=world.seed;
    out.intervals=n;
    out.metrics.nodes=count;
    out.metrics.score=best;
    out.metrics.candidates=step.candidates;
    out.metrics.digest=digest;
    out.metrics.milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
}
void prepareMacro(Definition& world) {
    validateMacro(world.macro);
    if(!world.macro.tier) {world.field.reset();return;}
    if(world.field&&world.field->options==world.macro&&world.field->seed==world.seed) return;
    auto field=std::make_shared<MacroField>();
    buildMacro(world,*field);
    world.field=std::move(field);
}
}
