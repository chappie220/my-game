#pragma once
#include "scene.hpp"
#include "engine/hillside/building.hpp"
#include "engine/hillside/model/dit.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>

namespace omg::highrise::build {
namespace geo = omg::home::geo;
using geo::Rect;
inline constexpr double bay = 9.9, depth = 6.15;
inline constexpr double eps = 1e-7;
inline std::uint64_t derive(std::uint64_t seed, int floor, int unit) {
    auto z = seed + 0x9e3779b97f4a7c15ULL * (1 + 16ULL * floor + unit);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
struct Network {
    dit::Model model;
    dit::Arena arena;
    explicit Network(const std::filesystem::path &p) : model(dit::Model::load(p)), arena(model) {}
    template<std::size_t N>
    void sample(dit::Condition condition, std::uint64_t seed, std::array<float, N> &out) {
        model.sample(arena, condition, seed, out);
    }
};
struct Builder {
    Scene s;
    Network commercial;
    std::unique_ptr<Network> a, b;
    int level{}, hall{};
    double z{}, top{};
    explicit Builder(const std::filesystem::path &assets, Mode mode, const std::filesystem::path &weights);
    void add(const char *tag, Rect r, double lo, double hi, bool outside=false, bool walk=false,
             bool solid=true, double pitch=0.) {
        if (!(r.width() > eps && r.depth() > eps && hi > lo + eps))
            throw std::logic_error("non-positive highrise component");
        const auto p = r.center();
        s.shell.push_back({{p.x,p.y,(lo+hi)*.5}, {r.width()*.5,r.depth()*.5,(hi-lo)*.5},
                           0,tag,solid,walk,pitch});
        s.shellLevel.push_back(level);
        s.facade.push_back(outside);
    }
    int room(int role, double x, double y, double w, double d) {
        auto i = static_cast<std::uint32_t>(s.rooms.size());
        s.rooms.push_back({{x,y,(z+top)*.5}, {w*.5,d*.5,(top-z)*.5},role,level,i});
        return static_cast<int>(i);
    }
    void lamp(double x, double y, double w=.6, double d=.6);
    void partition(bool axisX, double plane, double lo, double hi, double thickness,
                   int portal, bool glass=false, bool outside=false);
    void street();
    void shell();
    void mixedGround(const std::filesystem::path &assets, const std::filesystem::path &weights);
    void mixedUpperShell();
    void core();
    void storey(const std::filesystem::path &assets, const std::filesystem::path &weights);
    void apartment(Unit &);
    void office(Unit &);
    void lobby();
};
} // namespace omg::highrise::build
