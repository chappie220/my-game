#include "engine/planet/macro_model.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace omg::planet::macro {
namespace {
std::uint32_t word(std::istream& in,unsigned size) {
    std::uint32_t v{};
    for(unsigned i=0;i<size;++i) {
        const auto b=in.get();
        if(b<0) throw std::runtime_error("truncated macro model");
        v|=std::uint32_t(b)<<(8*i);
    }
    return v;
}
float half(std::uint32_t h) {
    const auto e=(h>>10)&31u, m=h&1023u;
    if(e==31) throw std::runtime_error("nonfinite half macro model coefficient");
    const float v=e?std::ldexp(float(m+1024),int(e)-25):std::ldexp(float(m),-24);
    return h&32768u?-v:v;
}
}
Model Model::embedded() noexcept {
    Model out;
    out.weights_={
#include "engine/planet/macro_weights.inc"
    };
    return out;
}
Model Model::load(const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary);
    for(char c:std::string_view("OMGMAC01"))
        if(in.get()!=c) throw std::runtime_error("invalid macro model magic");
    const auto bits=word(in,4);
    if((bits!=16&&bits!=32)||word(in,4)!=coefficientCount)
        throw std::runtime_error("unsupported macro model dimensions");
    Model out;
    for(auto& v:out.weights_) {
        const auto b=word(in,bits/8);
        v=bits==16?half(b):std::bit_cast<float>(b);
        if(!std::isfinite(v)||std::abs(v)>16.f)
            throw std::runtime_error("invalid macro model coefficient");
    }
    if(in.bad()||in.peek()!=std::char_traits<char>::eof())
        throw std::runtime_error("invalid macro model size");
    return out;
}
Prediction Model::infer(Features x) const noexcept {
    for(unsigned i=0;i<x.size();++i)
        x[i]=std::isfinite(x[i])?std::clamp(x[i],i==0?-1.f:0.f,1.f):0.f;
    std::array<float,16> hidden{};
    for(unsigned j=0;j<hidden.size();++j) {
        float z=weights_[128+j];
        for(unsigned i=0;i<x.size();++i) z+=x[i]*weights_[16*i+j];
        hidden[j]=z/(1.f+std::abs(z));
    }
    Prediction out{};
    for(unsigned j=0;j<out.size();++j) {
        float z=weights_[192+j];
        for(unsigned i=0;i<hidden.size();++i) z+=hidden[i]*weights_[144+3*i+j];
        z=std::clamp(z,-1.f,1.f);
        out[j]=j==2?(z+1.f)*.5f:z;
    }
    return out;
}
std::uint64_t Model::id() const noexcept {
    std::uint64_t h=14695981039346656037ULL;
    for(float v:weights_) {
        const auto u=std::bit_cast<std::uint32_t>(v);
        for(unsigned i=0;i<32;i+=8) h=(h^((u>>i)&255u))*1099511628211ULL;
    }
    return h;
}
}
