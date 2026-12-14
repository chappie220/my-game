#include "engine/hillside/model/resident_models.hpp"
#include "engine/highrise/commercial.hpp"

#include <cstring>
#include <iostream>
#include <stdexcept>

int main(int argc,char **argv) try {
    if (argc!=2) throw std::invalid_argument("pass the repository assets folder");
    using namespace omg::dit;
    namespace c=omg::highrise::commercial;
    const auto dir=std::filesystem::path(argv[1])/"highrise"/"commercial";
    const auto weights=dir/"commercial.bin";
    ResidentModels models;
    if (models.metrics().models!=0) throw std::runtime_error("not lazily initialized");
    std::array<float,c::slots*c::features> reference{}, candidate{};
    const auto condition=c::condition(c::Room::Cafe,9.1,7.8,0.,-1.,0.,1.);
    {
        NetworkLease unscoped(weights);
        unscoped.sample(condition,4,reference);
    }
    for(int i=0;i<20;++i) {
        ModelScope scope(models);
        NetworkLease a(weights);
        {
            ModelScope nested(models);
            NetworkLease b(dir/"."/"commercial.bin");
            if (&a.get()!=&b.get()) throw std::runtime_error("canonical path was not shared");
        }
        a.sample(condition,4,candidate);
        if (std::memcmp(reference.data(),candidate.data(),sizeof(reference)))
            throw std::runtime_error("post-unload inference changed");
    }
    const auto m=models.metrics();
    if (m.models!=1 || m.requests!=40 || m.scratchBytes==0)
        throw std::runtime_error("unexpected model-cache metrics");
    std::cout<<"20 scoped reloads, byte-exact; models="<<m.models
             <<" requests="<<m.requests<<" scratch_bytes="<<m.scratchBytes<<'\n';
    return 0;
} catch(const std::exception &e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
