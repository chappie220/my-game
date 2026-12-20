#include "game/runtime/surface_maps.hpp"
#include "game/runtime/city_maps.hpp"
#include <span>
#include "game/runtime/nature_maps.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace omg::env {
namespace {
using Color = glm::vec3;
using P = glm::vec2;
constexpr int side = 1024;
constexpr float tau = 2.f * std::numbers::pi_v<float>;

struct Stream {
    uint32_t state;
    float next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return float(state >> 8) * 0x1p-24f;
    }
    float signedNoise() { return next() - .5f; }
    P randomPoint() {
        const float x = next();
        return float(side) * P(x, next());
    }
};

P direction(float angle) { return {std::cos(angle), std::sin(angle)}; }
float unit(float value) { return std::clamp(value, 0.f, 1.f); }
float smooth(float x) { return x*x*(3.f - 2.f*x); }

// Height is in texels. The field is a torus for every operation including
// strokes, aggregate and normal differentiation at the edge of a tile.
struct Texel {
    Color srgb;
    float height, ao, rough;
    void layer(const Texel &top, float opacity) {
        srgb += (top.srgb - srgb) * opacity;
        height += (top.height - height) * opacity;
        ao += (top.ao - ao) * opacity;
        rough += (top.rough - rough) * opacity;
    }
};

struct Field {
    std::vector<Texel> texels;
    std::vector<float> grid;
    explicit Field(Stream &rng) : texels(side*side), grid(side*side) {
        for (auto &n : grid)
            n = rng.signedNoise();
    }
    Texel &at(int x, int y) { return texels[(y & (side - 1))*side + (x & (side - 1))]; }

    // Periodic value noise. The texel wavelength is a power of two.
    float noise(int x, int y, int wave) const {
        const int u = x / wave, v = y / wave;
        const float a = smooth(float(x % wave) / wave);
        const float b = smooth(float(y % wave) / wave);
        const int mask = side / wave - 1;
        auto row = [&](int j) {
            auto i = (j & mask)*side;
            return glm::mix(grid[i + u], grid[i + ((u+1) & mask)], a);
        };
        return glm::mix(row(v), row(v+1), b);
    }

    // Rasterize a narrow feature in its own axial frame. Walking along
    // the major axis bounds the work by the stroke area even at 45 degrees.
    template<class Paint>
    void stroke(P root, P dir, float length, float width, Paint paint) {
        const bool swap = std::abs(dir.y) > std::abs(dir.x);
        if (swap) {
            std::swap(root.x,root.y);
            std::swap(dir.x,dir.y);
        }
        const float end = root.x + dir.x*length;
        for (int i = int(std::floor(std::min(root.x,end)-width)); i <= std::max(root.x,end)+width; ++i) {
            const float dx = i-root.x, center = root.y + dx*(dir.y/dir.x);
            const float half = width/std::abs(dir.x);
            for (int j = int(std::ceil(center-half)); j <= center+half; ++j) {
                const float dy = j-root.y;
                const float along = (dx*dir.x+dy*dir.y)/length;
                if (along < 0.f || along > 1.f)
                    continue;
                paint(swap ? at(j,i) : at(i,j), along, dy*dir.x-dx*dir.y);
            }
        }
    }

    Material publish() {
        auto image = [](bool srgb) {
            return std::make_shared<TextureImage>(side, side, srgb, false,
                                                   std::vector<uint8_t>(side*side*4, 255));
        };
        auto color = image(true), normal = image(false), orm = image(false);
        auto byte = [](float x) { return uint8_t(std::clamp(x+.5f,0.f,255.f)); };
        for (int y=0; y<side; ++y)
            for (int x=0; x<side; ++x) {
                const auto &p = at(x,y);
                const Color slope(at(x-1,y).height - at(x+1,y).height,
                                  at(x,y-1).height - at(x,y+1).height, 2.f);
                const Color n = (glm::normalize(slope) + 1.f)*127.5f;
                const int k = (y*side+x)*4;
                for (int i=0; i<3; ++i) {
                    color->rgba[k+i] = byte(p.srgb[i]);
                    normal->rgba[k+i] = byte(n[i]);
                }
                orm->rgba[k] = byte(255.f*p.ao);
                orm->rgba[k+1] = byte(255.f*p.rough);
                orm->rgba[k+2] = 0;
            }
        Material m;
        m.albedoMap = color;
        m.normalMap = normal;
        m.ormMap = orm;
        m.roughness = m.normalScale = m.albedoWeight = 1;
        return m;
    }
};

// A meandering split in the binder. Secondary hairlines narrow towards the tip.
void fissure(Field &f, Stream &rng, P p, float angle, int steps, float radius, bool branch) {
    const float course = angle;
    for (int i=0; i<steps; ++i) {
        angle = glm::mix(angle, course, .26f) + .98f*rng.signedNoise();
        const P d = direction(angle);
        const float len = 2.f+5.f*rng.next();
        const float size = radius * (.78f + .44f*rng.next()) * (1.f - .74f*i/steps);
        f.stroke(p-.6f*d, d, len+1.2f, size+1.9f, [size](Texel &t,float,float x) {
            const float gap = unit(size+.47f-std::abs(x));
            const float edge = unit((size+1.9f-std::abs(x))*.49f);
            t.srgb *= 1.f-.21f*edge;
            t.layer({Color(24,23,22),-.89f,.39f,.88f},gap);
        });
        if (branch && rng.next()<.076f) {
            const float fork = angle + (rng.next() < .5f ? 1.14f : -1.14f);
            fissure(f,rng,p,fork,6+int(rng.next()*11),size*.67f,false);
        }
        p += d*len;
    }
}

// Angular exposed gravel of mixed size, polished on the face and darker in
// the pores between chips. Concrete has tiny voids instead of bitumen gaps.
Material pavement(bool concrete) {
    Stream rng{concrete ? 0xc5bc924bu : 0x136ab70fu};
    Field f(rng);
    for (int y=0; y<side; ++y) {
        for (int x=0; x<side; ++x) {
            const float grain = rng.signedNoise();
            const float age = f.noise(x,y,128) + .66f*f.noise(y,x,64) + .42f*f.noise(x,y,16);
            const float sand = .65f*f.noise(y,x,4) + .47f*f.noise(x,y,2) + grain;
            const float erosion = unit(.55f + .74f*age - .36f*sand);
            if (concrete) {
                const float stain = unit(3.f*(f.noise(y,x,32)+.31f*age+.31f*sand-.35f));
                const auto c = Color(158,154,143)*(1.f+.17f*age+.18f*sand-.12f*stain);
                f.at(x,y) = {c,.21f*sand+.33f*age-.21f*stain,.97f-.09f*erosion,.74f+.14f*erosion};
            } else {
                const auto c = Color(62,61,60)*(1.f+.27f*age+.49f*sand);
                f.at(x,y) = {c,.36f*sand+.42f*age,.95f-.17f*erosion,.74f+.14f*erosion};
            }
        }
    }
    const int chips = concrete ? 87000 : 230000;
    for (int k=0; k<chips; ++k) {
        const auto center = rng.randomPoint();
        const auto d = direction(tau*rng.next());
        const float a = rng.next();
        const float r = .48f + a*a*(concrete ? 1.8f : 2.5f);
        const float width = r*(.52f+.44f*rng.next());
        const float hue = rng.signedNoise(), value = rng.next();
        const bool pit = concrete && value < .21f;
        const float level = concrete ? (pit ? 88.f : 94.f + value*98.f) : 42.f + value*69.f;
        const auto tint = Color(level) + Color(18,7,-9)*hue;
        f.stroke(center-r*d,d,r*2,width+.5f,[&](Texel &p,float t,float x) {
            float q = 2*t-1.f;
            float s = x/width;
            const float dist = std::max({std::abs(s),std::abs(q),std::abs(s+.85f*q)*.76f,
                                         std::abs(s-.91f*q)*.73f});
            const float cover = unit(.46f+width*(1.f-dist));
            const float h = (.12f+.33f*unit(1.f-dist))*std::min(r,1.4f);
            const float rough = concrete ? .85f-.11f*value : .79f-.21f*value;
            p.layer({tint + p.srgb*.12f, p.height*.42f + (pit ? -h : h),
                     pit ? .52f : .98f-.17f*dist, rough}, cover);
        });
    }
    for (int k=0; k<(concrete ? 4 : 19); ++k) {
        const auto start = rng.randomPoint();
        const float angle = rng.next()*tau;
        fissure(f,rng,start,angle,15+int(rng.next()*38),concrete ? .41f : .93f,!concrete);
    }
    return f.publish();
}

// Overlapping curved grass blades and dry litter. A shallow crease runs the
// length of the blade. Increase AO loss at the foot of each clump.
void grass(Field &f, Stream &rng, P root, float angle, Color tint, bool dry) {
    const float len = 4.f+19.f*rng.next(), half = .38f+1.07f*rng.next();
    const float bend = 2.65f*rng.signedNoise();
    f.stroke(root,direction(angle),len,half+std::abs(bend)+1.f,[&](Texel &p,float t,float x) {
        x -= 4.f*bend*t*(1.f-t);
        const float profile = half*(1.f-t*t);
        const float q = std::abs(x);
        const auto c = tint * (.72f+.34f*t+.14f*x/half);
        const float h = .22f + .42f*t + .28f*unit(1.f-q);
        p.layer({c,h,.66f+.29f*t,dry ? .84f : .68f+.08f*t},unit(.5f+profile-q));
    });
}

void clover(Field &f, Stream &rng, P root, float size) {
    const float theta = tau*rng.next();
    const Color tint = glm::mix(Color(43,72,32), Color(106,134,52),rng.next());
    for (int i=0; i<3; ++i) {
        const P d = direction(theta + i*tau/3.f + .23f*rng.signedNoise());
        const float length = size*(.85f+.29f*rng.next()), width = .455f*length;
        f.stroke(root,d,length,width+.5f,[&](Texel &p,float t,float x) {
            const float q = std::abs(x)/width;
            const float lobe = 1.f - unit(q*6.f);
            const float profile = 1.f - 3.55f*(t-.64f)*(t-.64f) - q*q - .73f*lobe*t*t;
            const float crescent = unit(1.f-std::abs((t-.56f+.18f*q)*14.f));
            const float ridge = unit(1.f-std::abs(x));
            auto c = tint*(.91f+.19f*t-.08f*x/width+.16f*crescent+.08f*ridge);
            p.layer({c,.48f+.85f*t-.25f*q+.13f*ridge,.68f+.29f*t,.72f},unit(.5f+width*profile));
        });
    }
}

Material turf() {
    Stream rng{0x290a80d7u};
    Field f(rng);
    for (int y=0; y<side; ++y) {
        for (int x=0; x<side; ++x) {
            const float grain = rng.signedNoise();
            const float soil = f.noise(x,y,16)+.65f*f.noise(y,x,4)+.39f*f.noise(x,y,2);
            const float patch = f.noise(x,y,128) + .62f*f.noise(y,x,32) + .26f*soil;
            const float moss = smooth(unit(.58f+1.4f*patch+.4f*grain));
            const Color base = glm::mix(Color(88,64,42),Color(76,91,33),moss);
            const auto c = base*(.91f+.36f*soil+.51f*grain+.19f*patch);
            f.at(x,y) = {c,.54f*grain+.73f*soil+1.1f*patch,.77f+.19f*soil,.89f+.085f*grain};
        }
    }
    for (int i=0; i<14000; ++i) {
        const P root = rng.randomPoint();
        const int x = int(root.x), y = int(root.y);
        const float vigor = unit(.62f+f.noise(x,y,128)+.62f*f.noise(y,x,32)+.25f*f.noise(x,y,8));
        if (rng.next() > .17f+.83f*vigor)
            continue;
        const float flow = tau*f.noise(y,x,64)+2.6f*rng.signedNoise();
        const bool dry = rng.next() < .27f-.21f*vigor;
        const Color base = dry ? Color(164,133,71) :
            glm::mix(Color(93,94,37),Color(58,96,37),vigor);
        const float age = rng.signedNoise();
        for (int j=0; j<9; ++j) {
            float angle = flow + 3.8f*rng.signedNoise();
            auto tint = base*(1.f+.45f*age+.56f*rng.signedNoise()) + Color(27,12,0)*age;
            grass(f,rng,root,angle,tint,dry);
        }
    }
    for (int i=0; i<390; ++i) {
        const P root = rng.randomPoint();
        for (int k=0; k<8; ++k) {
            P d = direction(tau*rng.next());
            const P center = root + d*(29.f*rng.next());
            clover(f,rng,center,3.4f+4.3f*rng.next());
        }
    }
    return f.publish();
}
// Mineral render shared by the plaster, masonry and plinth courses. The
// height field includes entrained air voids, lime fines and runoff stains.
// Long joints follow the building in metric space in the facade shader.
Material claddingMap() {
    Stream rng{0x978f4cc9u};
    Field f(rng);
    for (int y=0;y<side;++y) for (int x=0;x<side;++x) {
        const float grain=rng.signedNoise();
        const float sand=f.noise(x,y,2)+.53f*f.noise(y,x,4)+grain;
        const float stone=f.noise(x,y,16)+.46f*f.noise(y,x,8);
        const float lime=f.noise(x,y,128)+.63f*f.noise(y,x,32);
        const float run=f.noise((x*16)%side,y,128)+.48f*f.noise((x*4)%side,y,16);
        const float stain=unit((run-.11f)*2.4f)*unit(.64f+lime);
        const Color color=Color(196,191,182)*(1.f+.13f*lime+.09f*stone+.20f*sand)
                         -Color(32,29,24)*stain;
        f.at(x,y)={color,.19f*sand+.17f*stone+.2f*lime,
                   .96f-.12f*stain,.72f+.2f*unit(.55f+stone*.42f-grain*.32f+stain*.26f)};
    }
    for(int i=0;i<18500;++i) {
        const auto p=rng.randomPoint();
        const float a=rng.next();
        const float r=.44f+2.2f*a*a*a*a;
        const int extent=int(std::ceil(r));
        for(int j=-extent;j<=extent;++j) for(int k=-extent;k<=extent;++k) {
            const float contact=unit((r+.3f-std::hypot(float(k),float(j)))*1.45f);
            f.at(int(p.x)+k,int(p.y)+j).layer({Color(93,84,71),-.62f,.53f,.92f},contact*.78f);
        }
    }
    return f.publish();
}
template<unsigned resolution=side,unsigned border=0>
Material atlas(std::span<const char *const> names, unsigned cols) {
    constexpr unsigned side=resolution+2*border;
    const unsigned width=cols*side, height=unsigned(names.size())/cols*side;
    auto sheet = [&](bool color) {
        return std::make_shared<TextureImage>(width,height,color,false,std::vector<uint8_t>(4*width*height));
    };
    auto base=sheet(true), normal=sheet(false), orm=sheet(false);
    for (unsigned slot=0; slot<names.size(); ++slot) {
        auto material=planetMaterial(names[slot],resolution);
        auto copy = [&](TextureImage &dest,const TextureImage &src) {
            for (unsigned y=0; y<side; ++y) {
                auto row=(slot/cols*side+y)*width + slot%cols*side;
                const auto sy=(y+resolution-border)%resolution;
                const auto *from=src.rgba.data()+4*sy*resolution;
                auto *to=dest.rgba.data()+4*row;
                std::copy_n(from,4*resolution,to+4*border);
                if constexpr (border) {
                    std::copy_n(from+4*(resolution-border),4*border,to);
                    std::copy_n(from,4*border,to+4*(resolution+border));
                }
            }
        };
        copy(*base,*material.albedoMap);
        copy(*normal,*material.normalMap);
        copy(*orm,*material.ormMap);
    }
    Material m;
    m.roughness=m.albedoWeight=m.normalScale=1.f;
    m.albedoMap=base;
    m.normalMap=normal;
    m.ormMap=orm;
    m.validate();
    return m;
}
} // namespace

const Material &planetGround() {
    constexpr const char *names[]{"meadow","forest","shore","scree","loam","cliff","snow","wetSand"};
    static const auto value=atlas(names,2);
    return value;
}

const Material &cityAtlas() {
    static const auto value=[] {
        constexpr const char *names[]{"asphalt","paver","curb","redBrick","greyBrick","cement",
                                      "limestone","stucco","timber","steel","roofGravel","roofTile"};
        static_assert(std::size(names)==unsigned(CityMap::roofTile)+1);
        return atlas(names,4);
    }();
    return value;
}

const Material &interiorAtlas() {
    static const auto value=[] {
        constexpr const char *names[]{"interior_parquet","interior_oak","interior_walnut",
            "interior_plaster","interior_linen","interior_rug",
            "interior_leather","interior_stone","interior_tile"};
        auto m=atlas<512,8>(names,3);
        m.model=Material::Model::Interior;
        return m;
    }();
    return value;
}

const Material &cladding() {
    static const auto value=claddingMap();
    return value;
}
const Material &asphalt() {
    static const auto value = pavement(false);
    return value;
}
const Material &concrete() {
    static const auto value = pavement(true);
    return value;
}
const Material &meadow() {
    static const auto value = turf();
    return value;
}
} // namespace omg::env
