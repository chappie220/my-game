#include "engine/planet/macro_model.hpp"
#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
namespace {
std::uint32_t word(std::istream& in) {
    std::uint32_t v{};
    for(unsigned i=0;i<32;i+=8) {
        const auto x=in.get();
        if(x<0) throw std::runtime_error("short golden data");
        v|=std::uint32_t(x)<<i;
    }
    return v;
}
}
int main(int argc,char** argv) {
    using namespace omg::planet::macro;
    if(argc!=2) return 1;
    const std::filesystem::path dir=argv[1];
    for(const std::string bits:{"32","16"}) {
        const auto model=Model::load(dir/("macro_fp"+bits+".bin"));
        if(bits=="32"&&model.id()!=Model::embedded().id()) return 2;
        std::ifstream in(dir/("macro_golden_fp"+bits+".bin"),std::ios::binary);
        for(char c:std::string("OMGGLD01")) if(in.get()!=c) return 3;
        const auto count=word(in);
        if(count!=64) return 4;
        float maxError=0;
        for(unsigned k=0;k<count;++k) {
            Features x{};
            for(float& v:x) v=std::bit_cast<float>(word(in));
            const auto result=model.infer(x);
            if(result!=model.infer(x)) return 5;
            for(float v:result) maxError=std::max(maxError,std::abs(v-std::bit_cast<float>(word(in))));
        }
        if(maxError>=1e-5f || in.peek()!=std::char_traits<char>::eof()) return 6;
        std::cout<<"FP"<<bits<<" golden="<<count<<" max_error="<<maxError<<" id="<<model.id()<<'\n';
    }
}
