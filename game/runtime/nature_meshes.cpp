#include "game/runtime/nature_assets.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>
#include <span>

namespace omg::env {
namespace {
using V = glm::vec3;
constexpr V up{0, 1, 0};
constexpr float tau = 2 * std::numbers::pi_v<float>, phyllotaxis = 2.39996323f;
V radial(float a) { return {std::cos(a), 0, std::sin(a)}; }

// Keep wood and foliage in one local coordinate system. Only the index stream
// is grouped by material, so branches can emit their own daughter shoots.
struct Model {
    Mesh &mesh;
    std::array<std::vector<uint32_t>, unsigned(Surface::count)> indices{};
    uint32_t next() const { return uint32_t(mesh.vertices.size()); }
    void quad(Surface s, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        auto &out = indices[unsigned(s)];
        out.insert(out.end(), {a, b, c, b, d, c});
    }
    void publish() {
        for (unsigned slot = 0; slot < indices.size(); ++slot) {
            const auto &part = indices[slot];
            if (part.empty())
                continue;
            mesh.subsets.push_back({uint32_t(mesh.indices.size()), uint32_t(part.size()), slot});
            mesh.indices.insert(mesh.indices.end(), part.begin(), part.end());
        }
        mesh.finalize();
    }
};

struct Section {
    V center;
    float radius;
};

V moss(V p, float exposure) {
    float pockets = .21f * std::sin(14 * p.x + 17 * p.z) + .11f * std::cos(38 * p.y - 6 * p.x);
    return glm::mix(V(1), V(.46f,.69f,.22f), glm::smoothstep(.28f, 1.f, exposure + pockets));
}

// Parallel transport prevents the bark seam from spinning around a bending
// stem. Split the UV seam only, sharing identical positions and normals.
void wood(Model &m, Surface bark, unsigned sides, std::initializer_list<Section> path) {
    const bool broken = bark == Surface::decay;
    const auto *first = path.begin(), *last = path.end() - 1;
    V ref = glm::normalize(last->center - first->center);
    V u = glm::normalize(glm::cross(ref, std::abs(ref.y) > .8f ? V(0,0,1) : up));
    float distance = 0;
    uint32_t previousRow = m.next();
    for (auto node = first; node <= last; ++node) {
        auto prev = node == first ? node : node - 1;
        auto next = node == last ? node : node + 1;
        V span = next->center - prev->center;
        V axis = glm::normalize(span);
        float taper = (prev->radius - next->radius) / glm::length(span);
        u = glm::normalize(u - axis * glm::dot(u, axis));
        V v = glm::cross(axis, u);
        distance += glm::length(node->center - prev->center);
        uint32_t row = m.next();
        bool fracture = broken && (node == first || node == last);
        for (unsigned i = 0; i <= sides; ++i) {
            float a = tau * float(i % sides) / sides;
            float ca = std::cos(a), sa = std::sin(a);
            V dir = ca * u + sa * v;
            float rib = .052f * std::sin(5*a + distance) + .036f * std::cos(9*a - 2*distance);
            float splinter = fracture ? .13f * std::sin(7*a + 13*distance) + .064f * std::sin(13*a) : 0;
            V p = node->center + node->radius * ((1 + rib) * dir + splinter * axis);
            V n = glm::normalize(dir + taper * axis);
            V color = broken ? moss(p, n.y) : V(.79f + .21f * glm::smoothstep(0.f,.46f,p.y));
            glm::vec2 uv{float(i)/sides, (distance + splinter * node->radius) / (.51f + 3*first->radius)};
            // Living wood shares the card deformation in both vertex passes.
            m.mesh.vertices.push_back({p,n,color,{0,broken ? .5f : .8125f},uv,{ca*v - sa*u,1}});
            if (node != first && i) {
                auto b = row + i - 1, a0 = previousRow + i - 1;
                m.quad(bark,a0,a0+1,b,b+1);
            }
        }
        previousRow = row;
        if (fracture) {
            // Duplicate the irregular rim for the hard end-grain normal and radial chart.
            float sign = node == first ? -1.f : 1.f;
            uint32_t center = m.next();
            m.mesh.vertices.push_back({node->center,sign*axis,V(.78f),{0,.5f},{.5f,.5f},{u,sign}});
            for (unsigned i = 0; i < sides; ++i) {
                V p = m.mesh.vertices[row+i].position;
                V d = (p - node->center) / node->radius;
                auto uv = glm::vec2(.5f) + .455f * glm::vec2(glm::dot(d,u),glm::dot(d,v));
                m.mesh.vertices.push_back({p,sign*axis,V(.73f),{0,.5f},uv,{u,sign}});
                auto a = center + 1 + i, b = center + 1 + (i+1)%sides;
                if (node == first)
                    std::swap(a,b);
                auto &end = m.indices[unsigned(Surface::rings)];
                end.insert(end.end(), {center,a,b});
            }
        }
    }
}

// A quadratic midrib with rolled cross sections. Transfer a portion of each
// crown's radial normal and preserve the front/back orientation of the UV chart.
void spray(Model &m, Surface leaf, unsigned steps, V root, V extent, float width, float arch,
           float roll, float twist, V outward, V color) {
    V chord = glm::normalize(extent);
    arch *= 1 - .77f * std::abs(chord.y);
    V across = glm::normalize(glm::cross(extent, up));
    bool pinnate = leaf == Surface::frond && steps > 1;
    const bool broadleaf = leaf == Surface::broadleaf;
    unsigned cols = pinnate || broadleaf ? 3 : 2;
    // A clear gutter surrounds the painted twig. Extend the root into
    // the supporting stem so the petiole emerges from the bark.
    if (broadleaf || leaf == Surface::pine) {
        const float startV = broadleaf ? .04f : .044f;
        const float rise = 4.f * arch * (1.f - 1.f / steps);
        root -= startV * (extent + rise * up);
    }
    float transfer = pinnate || leaf == Surface::grass ? .19f : .74f;
    for (unsigned j = 0; j <= steps; ++j) {
        float t = float(j) / steps;
        V p = root + t * extent + 4*t*(1-t)*arch * up;
        V along = glm::normalize(extent + (4-8*t)*arch * up);
        float angle = roll + (t - .5f) * twist;
        V side = across * std::cos(angle) + glm::cross(chord, across) * std::sin(angle);
        V face = glm::normalize(glm::cross(side, along));
        V tint = color * (.56f + .54f * std::sqrt(t));
        for (unsigned i = 0; i < cols; ++i) {
            float s = float(i)/(cols-1);
            float fold = pinnate ? (s - .5f) * .46f : 0;
            // A widening, cupped cross-section bends the outer ranks of
            // leaves away from the central twig. Transfer the ellipsoidal
            // crown normal continuously across the width of each shoot.
            V radialNormal = outward;
            if (broadleaf) {
                fold = (s - .5f) * (.41f + .34f*t);
                radialNormal = glm::normalize(outward + .34f*(s-.5f)*side + .14f*t*chord);
            }
            V shade = glm::dot(face,radialNormal) * radialNormal;
            V normal = glm::normalize(glm::mix(face + side * fold, shade, transfer));
            V tangent = glm::normalize(side - normal * glm::dot(normal,side));
            V pos = p + width * ((s - .5f) * side - .41f*std::abs(fold)*face);
            auto d = m.next();
            // Negative encodes a grass blade, pinned across the entire basal row.
            const float flex = leaf == Surface::grass ? -.25f-.75f*t : 0.f;
            m.mesh.vertices.push_back({pos,normal,tint,{flex,.875f},{s,t},{tangent,1}});
            if (i && j)
                m.quad(leaf,d-cols-1,d-cols,d-1,d);
        }
    }
}

// Stature, start of the live crown, basal span, terminal span, branch pitch,
// lean of the leader, number of whorls. Distinct growth habits survive both LODs.
struct Conifer {
    float height, skirt, basal, terminal, pitch, rake;
    unsigned whorls;
};

constexpr Conifer conifers[] = {
    {6.76f, 1.50f, 1.57f, .38f, -.18f,  .06f, 10}, // spruce
    {8.60f, 1.54f, 1.22f, .24f, -.39f, -.23f, 13}, // spire fir
    {6.31f, 2.35f, 1.94f, .81f,  .31f,  .48f,  8}, // open pine
    {3.60f, 1.18f, 1.12f, .53f,  .14f,  .89f,  7}, // snow bent
    {5.52f, 3.32f, 2.37f, .96f,  .48f, -.51f,  6}, // umbrella
};

void spruce(Model &m, bool fine, unsigned variant) {
    const auto [height, skirt, basal, terminal, pitch, rake, whorls] = conifers[variant];
    const auto bole = [=](float t) {
        return V(rake*t*t, height*t, .087f*std::sin(5*t)*t);
    };
    auto bark = Surface::coniferBark;
    if (fine) {
        wood(m,bark,15,{{{0,-.23f,0},.259f},{{0,.045f,0},.217f},{bole(.07f),.153f},
                        {bole(.21f),.135f},{bole(.42f),.108f},{bole(.71f),.07f},{bole(1),.017f}});
        for (unsigned i=0; i<6; ++i) {
            V r = radial(1.047f*i);
            wood(m,bark,6,{{.3f*r-.062f*up,.054f},{.155f*r+.062f*up,.082f},{.35f*up,.057f}});
        }
    } else
        wood(m,bark,5,{{{0,-.18f,0},.18f},{bole(.47f),.111f},{bole(1),.018f}});

    // Anchor twigs to the polygonal leader, including the open, wind-bent trees.
    const auto anchor = [&](float t) {
        if (!fine)
            return t < .47f ? glm::mix(bole(0),bole(.47f),t/.47f)
                            : glm::mix(bole(.47f),bole(1),(t-.47f)/.53f);
        if (t < .21f)
            return glm::mix(bole(.07f),bole(.21f),(t-.07f)/.14f);
        if (t < .42f)
            return glm::mix(bole(.21f),bole(.42f),(t-.21f)/.21f);
        return t < .71f ? glm::mix(bole(.42f),bole(.71f),(t-.42f)/.29f)
                        : glm::mix(bole(.71f),bole(1),(t-.71f)/.29f);
    };
    unsigned layers = fine ? whorls : whorls*2/3;
    for (unsigned i=0; i<layers; ++i) {
        float t = float(i)/(layers-1);
        unsigned count = fine ? 7 - i%3 : 4;
        for (unsigned j=0; j<count; ++j) {
            float angle = phyllotaxis*(i+variant) + tau*j/count + .15f*std::sin(21.f*i+2.f*j);
            float drift = std::sin(23*angle + 4*i);
            V r = radial(angle), side = glm::cross(up,r);
            float level = (glm::mix(skirt,height-.26f,t) + .14f*drift)/height;
            V base = anchor(level);
            const float taper = variant == 4 ? t*t : t;
            const float windward = variant == 3 ? .74f+.52f*r.x : 1.f;
            const float length = glm::mix(basal,terminal,taper)*windward*(.98f+.18f*std::sin(13*angle));
            V span = r*length;
            V end = base + span + (glm::mix(pitch,.24f,t) + .1f*drift)*up;
            V joint = glm::mix(base,end,.48f) + .088f*length*up;
            V tint = glm::mix(V(.63f,.79f,.68f),V(1.11f,1,.83f),t) * (1.f+.16f*drift);
            if (fine) {
                wood(m,bark,5,{{base,.042f-.022f*t},{joint,.025f-.014f*t},{end,.006f}});
                for (unsigned k=0; k<6; ++k) {
                    float s = k/6.f, hand = k%2 ? 1.f : -1.f;
                    V origin = s <= .5f ? glm::mix(base,joint,2*s) : glm::mix(joint,end,2*s-1);
                    V sweep = (.41f*span + hand*(.55f-.32f*s)*side - (.53f-.2f*s)*up) * (1-.47f*t);
                    if (k < 2)
                        wood(m,bark,4,{{origin,.018f},{origin+.71f*sweep+.085f*up,.005f}});
                    spray(m,Surface::pine,3,origin,sweep,.72f-.36f*t,.103f,
                          hand*(.72f+.39f*std::sin(angle+k)),.61f*drift,r,tint*(.82f+.34f*s));
                }
                spray(m,Surface::pine,3,joint,end-joint+.19f*r+.18f*up,.73f-.35f*t,-.105f,
                      .43f*drift,-.65f,r,tint*1.17f);
            } else {
                V tip = end - (.55f-.36f*t)*up + .24f*r;
                V start = anchor(level + .42f*(1-t)/height);
                spray(m,Surface::pine,2,start,tip-start,2.32f-1.34f*t,.12f,
                      .53f*drift,.55f,r,tint);
            }
        }
    }
    for (unsigned k=0; k<4; ++k) {
        V r = radial(phyllotaxis*k);
        spray(m,Surface::pine,fine?3:1,anchor(.94f),.29f*r+(.06f*height+.58f-.12f*k)*up,
              .54f,.04f,.72f,.5f,r,V(1.09f,1,.77f));
    }
}

// Three axillary twigs and a terminal twig. Paired shoots are attached at
// different distances and pitches so the leaves share no common hinge.
void broadleafSprays(Model &m, V turn, V bud, V spread, float angle, float t, unsigned limb, unsigned node) {
    for (unsigned j=0; j<4; ++j) {
        const float f = j/3.f;
        const float yaw = angle + j*phyllotaxis;
        const float curl = std::sin(17*yaw + 9*limb);
        const V shoot = glm::normalize(radial(yaw) + .47f*spread +
                                       (.14f + .52f*std::cos(9*yaw+limb))*up);
        const auto start = glm::mix(turn,bud,.12f+.88f*f);
        const auto axis = glm::normalize(glm::cross(shoot, up));
        const auto joint = start + (.19f+.072f*curl)*shoot;
        wood(m,Surface::deciduousBark,4,{{start,.009f},{joint,.0037f}});
        for (unsigned leaf=0; leaf<2; ++leaf) {
            const float phase = yaw + 3.8f*leaf;
            const float sway = std::sin(phase*5 + node);
            const float hand = leaf ? 1.f : -1.f;
            const auto stem = glm::mix(start,joint,leaf ? 1.f : .46f);
            const auto growth = glm::normalize(shoot + hand*(.53f+.28f*sway)*axis +
                                               .4f*sway*up);
            const V center = V(0,3.17f,0);
            const auto crown = glm::normalize((stem + .3f*growth - center)*V(1,.84f,1));
            const float exposure = .40f + .52f*t + .24f*glm::dot(crown,growth);
            const V tint = glm::mix(V(.57f,.69f,.58f),V(1.03f,1.11f,.94f),exposure)
                           * V(1+.19f*curl,1+.11f*sway,1-.08f*curl);
            const float size = .55f + .094f * std::cos(phase*8.f);
            spray(m,Surface::broadleaf,3,stem,size*growth,size*.99f,size*(.092f+.054f*curl),
                  hand*(.43f+.45f*curl),.92f*sway,crown,tint);
        }
    }
}

struct Coppice {
    unsigned limbs;
    float azimuth, width, height, lean, fork;
};
constexpr Coppice deciduousTrees[] = {
    {5, 0.f, 1.f, 1.f, 0.f, 1.34f},
    {7, .8f, .52f, 1.73f, .12f, 1.92f},
    {6, 1.4f, 1.61f, 1.06f, -.32f, 1.56f},
    {4, .4f, 1.16f, .64f, .93f, .88f},
    {8, 1.7f, 1.39f, 1.33f, .27f, 2.1f},
};
constexpr Coppice shrubs[] = {
    {8, 0.f, 1.f, 1.f, 0.f, -.067f},
    {6, .3f, .59f, 1.5f, .04f, -.06f},
    {10, .6f, 1.41f, .7f, -.11f, -.058f},
    {5, 1.2f, .82f, .67f, .23f, -.06f},
    {12, 1.f, 1.22f, 1.35f, .15f, -.07f},
    {4, 2.f, .74f, .92f, -.17f, -.057f},
};

void deciduous(Model &m, bool fine, bool bush, unsigned variant) {
    const auto [limbs, azimuth, width, height, lean, collar] =
        bush ? shrubs[variant] : deciduousTrees[variant];
    auto bark = Surface::deciduousBark;
    auto surface = bush ? Surface::sprig : Surface::broadleaf;
    const V fork = bush ? collar*up : V(-.047f,collar,.09f);
    const V neck{.008f,.64f*collar,.13f};
    for (unsigned i=0; i<limbs; ++i) {
        float t = float(i)/(limbs-1), a = phyllotaxis*i+azimuth;
        V r = radial(a), side = glm::cross(up,r);
        const float breadth = variant == 2 || variant == 4 ? 1.f - .6f*t*t : 1.f - .69f*t;
        const float arch = variant == 2 || variant == 4 ? .75f + .25f*t : .44f+.56f*t;
        V reach = width*breadth*(bush?.57f:1.13f)*r + (bush?.74f:2.59f)*height*arch*up;
        reach.x += lean*(.72f+.28f*t);
        V knuckle = fork + .32f*reach + (bush?.052f:.21f)*side;
        V elbow = fork + .64f*reach + (bush?.08f:.24f)*r;
        V tip = fork + reach;
        float radius = bush ? .022f : .084f;
        if (!bush && i == limbs-1) {
            if (fine)
                wood(m,bark,14,{{{0,-.22f,0},.251f},{{0,.035f,0},.215f},{{.03f,.42f,.01f},.158f},
                                {neck,.139f},{fork,.126f},{glm::mix(fork,knuckle,.45f),.087f},
                                {knuckle,.066f},{elbow,.046f},{tip,.012f}});
            else
                wood(m,bark,6,{{{0,-.2f,0},.185f},{fork,.129f},{tip,.018f}});
        } else {
            const auto origin = bush ? fork : fine ? glm::mix(neck,fork,.42f+.67f*t)
                                                   : glm::mix(V(0,-.2f,0),fork,.82f+.17f*t);
            if (fine)
                wood(m,bark,bush?5:9,{{origin,radius},{glm::mix(origin,knuckle,.65f),.83f*radius},
                          {glm::mix(knuckle,elbow,.21f),.73f*radius},{glm::mix(knuckle,elbow,.81f),.59f*radius},
                          {elbow,.54f*radius},{tip,.14f*radius}});
            else
                wood(m,bark,4,{{origin,radius},{tip,.22f*radius}});
        }
        unsigned shoots = bush ? 3 : (fine ? 7 : 5);
        for (unsigned k=0; k<shoots; ++k) {
            float s = float(k)/(shoots-1);
            V origin = glm::mix(elbow,tip,s);
            float angle = a + phyllotaxis*k + azimuth;
            V branch = radial(angle);
            V spread = branch + (.23f+.52f*s)*up + .37f*r;
            V bud = origin + (bush?.136f:.565f)*spread*V(std::sqrt(width),1,std::sqrt(width));
            if (fine) {
                V turn = glm::mix(origin,bud,.45f) + (bush?.037f:.09f)*up + (bush?.023f:.065f)*side;
                wood(m,bark,5,{{origin,.32f*radius},{turn,.19f*radius},{bud,.065f*radius}});
                if (!bush) {
                    broadleafSprays(m,turn,bud,spread,angle,t,i,k);
                    continue;
                }
            }
            unsigned pairs = fine ? 2 : 1;
            for (unsigned j=0; j<pairs; ++j) {
                float yaw = angle + j*phyllotaxis;
                float curl = std::sin(17*yaw + 9*i);
                V shoot = radial(yaw)*(.57f+.25f*curl) + (.23f+.64f*std::cos(yaw*9+i))*up + .34f*spread;
                V crown = glm::normalize(bud + .36f*shoot - (bush?.33f:2.88f)*up);
                V tint = glm::mix(V(.53f,.68f,.58f),V(1.03f,1.11f,.94f),.71f*t+.29f*s)
                         * V(1+.24f*curl,1+.13f*curl,1-.08f*curl);
                float size = (bush?(variant==5?.218f:.344f):.835f) * (1+.18f*curl);
                if (fine) {
                    V growth = size*glm::normalize(shoot);
                    for (float sign : {-1.f,1.f})
                        spray(m,surface,3,bud,growth + sign*.16f*size*side,size*.91f,.183f*size,
                              sign*.79f + .64f*curl,.91f*curl,crown,tint);
                } else {
                    // Keep the lower rank on the crown collar. At distance the
                    // thin basal stems alone project to less than a pixel.
                    const V base = bush && k == 0 ? fork : glm::mix(fork,tip,.68f);
                    spray(m,surface,1,base,bud-base+size*glm::normalize(shoot),
                          size*2.39f,0,.98f*curl,0,crown,tint);
                }
            }
        }
    }
}

void understory(Model &m, bool fine, unsigned variant) {
    const auto &habit = shrubs[variant];
    const unsigned count = fine ? habit.limbs+4 : habit.limbs/2+2;
    for (unsigned i=0; i<count; ++i) {
        float t = float(i)/(count-1);
        V r = radial(phyllotaxis*i + habit.azimuth);
        float drift = std::sin(37.f*i+habit.azimuth);
        V tip = (.62f-.47f*t+.069f*drift)*r*habit.width + (.16f+.57f*t+.06f*drift)*up*habit.height;
        tip.x += habit.lean*t;
        spray(m,Surface::frond,fine?7:2,-.046f*up,tip,fine?.26f:.38f,(.274f-.184f*t)*habit.height,
              .34f*drift,.89f*drift,glm::normalize(up+r),V(.93f+.22f*drift,1,.85f));
    }
    for (unsigned i=0; i<(fine?count:count/2); ++i) {
        V r = radial(phyllotaxis*i + .92f);
        float swing = std::sin(11.f*i);
        V base = (.28f+.16f*swing)*r*habit.width - .062f*up;
        V tip = (.34f+.16f*std::cos(73.f*i))*up + (.17f+.12f*swing)*r;
        spray(m,Surface::grass,fine?4:1,base,tip*habit.height,.38f,.082f,.88f*swing,.62f,r,V(1.1f,1,.78f));
    }
}

// Snags retain the abrupt fractures, bark ribs and exposed end grain of deadfall.
// The broken crown forks lower in a deciduous stand than in a conifer stand.
void snag(Model &m, bool fine, bool conifer) {
    const float h = conifer ? 4.75f : 3.27f;
    const float bend = conifer ? .21f : -.53f;
    const auto spine = [=](float t) { return V(bend*t*t,h*t,.12f*t); };
    wood(m,Surface::decay,fine?15:6,{{-.22f*up,.234f},{spine(.12f),.156f},
         {spine(.44f),.129f},{spine(.77f),.103f},{spine(1),.076f}});
    const unsigned limbs = conifer ? 11 : 5;
    for (unsigned i=0; i<limbs; ++i) {
        const float t = .37f + .55f*i/limbs;
        const V a = spine(t), r = radial(i*phyllotaxis);
        const V b = a + r*(.31f+.13f*std::sin(12.f*i)) + (conifer?.05f:.33f)*up;
        const V tip = b + r*(conifer?.17f:.38f) + (conifer?.14f:.64f)*up;
        wood(m,Surface::decay,fine?7:4,{{a,.054f},{b,.038f},{tip,.021f}});
        if (fine && i%2==0)
            wood(m,Surface::decay,5,{{b,.024f},{b+.24f*glm::cross(up,r)+.23f*up,.009f}});
    }
}

struct Fallen {
    float butt, end, bow, rise;
    unsigned knots;
};
constexpr Fallen fallen[] = {
    {.205f,.149f, .087f,.022f,2},
    {.153f,.112f,-.161f,.008f,4},
    {.267f,.197f,-.048f,.061f,1},
    {.136f,.084f, .151f,.089f,3},
    {.245f,.121f,-.117f,.067f,5},
    {.174f,.135f, .057f,.030f,0},
};

void log(Model &m, bool fine, unsigned variant) {
    const auto [butt,end,bow,rise,knots] = fallen[variant];
    const auto section = [=](float t) {
        const float r = glm::mix(butt,end,t), curve = 4*t*(1-t);
        return Section{V(-1.1f+2.2f*t,r*.92f+rise*curve,bow*curve),r};
    };
    constexpr auto bark = Surface::decay;
    if (fine)
        wood(m,bark,21,{section(0),section(.08f),section(.26f),section(.46f),
                        section(.59f),section(.77f),section(.92f),section(1)});
    else
        wood(m,bark,8,{section(0),section(.51f),section(1)});
    for (unsigned i=0; i<knots; ++i) {
        const float t = .22f + .61f*i/knots;
        const auto [center,r] = section(t);
        const float sign = i%2 ? 1.f : -1.f;
        const V fork = center + r*V(.25f,1.f,sign*.76f);
        const V tip = fork + V(.083f,.12f+.078f*std::cos(variant+1.f*i),sign*.105f);
        wood(m,bark,fine?9:4,{{center,.42f*r},{fork,.29f*r},{tip,.19f*r}});
    }
}

// Intersect a ray with the bisector planes of a local 3D Voronoi cell.
// A rounded maximum bevels each cleavage edge. An oblique erosion band
// breaks up the silhouette. Use one polar UV chart, closing below grade.
void stone(Model &m, Surface surface, V base, V scale, float phase, float rounding,
           float tilt, unsigned sides, unsigned rings) {
    auto &out = m.indices[unsigned(surface)];
    const auto firstIndex = out.size();
    std::array<V,12> planes;
    for (unsigned i = 0; i < planes.size(); ++i) {
        float y = 1 - (2*i+1.f)/planes.size();
        V normal = y*up + std::sqrt(1-y*y)*radial(i*phyllotaxis + phase);
        planes[i] = normal * (1.18f + .29f*std::sin(7.2f*i+phase));
    }
    auto position = [&](glm::vec2 uv) {
        float theta = glm::length(uv);
        V dir = std::cos(theta)*up;
        if (theta > 0)
            dir += (std::sin(theta)/theta)*V(uv.x,0,-uv.y);
        float inv = 0;
        for (auto plane : planes) {
            float h = glm::dot(dir,plane);
            float edge = std::max(0.f,rounding-std::abs(inv-h));
            inv = std::max(inv,h) + edge*edge/(4*rounding);
        }
        const float stratum = dir.y + .31f*dir.x - .19f*dir.z;
        // Two intersecting joints cut into the exposed strata. A shallow
        // asymmetric cap breaks the continuous dome even in the coarse LOD.
        inv = std::max(inv, 1.48f*dir.y + .38f*dir.x - .19f*dir.z);
        const float seam = dir.x - .55f*dir.z - .33f*dir.y + .17f*std::cos(phase);
        const float sediment = .105f*std::exp(-56*stratum*stratum) +
                               .085f*std::exp(-40*seam*seam) +
                               .024f*std::sin(9*dir.x+11*dir.z+phase);
        V p = scale*dir*(1/inv-(1.f-rounding)*sediment);
        p.x += tilt*p.y;
        return base+p;
    };
    auto push = [&](glm::vec2 uv) {
        constexpr glm::vec2 du{.065f,0};
        V p = position(uv);
        V tangent = glm::normalize(position(uv+du)-position(uv-du));
        V n(0);
        V tone = surface == Surface::coastal ? V(1,.97f,.91f) : V(1.f);
        tone *= .66f+.34f*glm::smoothstep(-.11f,.22f,p.y);
        m.mesh.vertices.push_back({p,n,tone,{0,.5f},.36f*uv + glm::vec2(.5f),{tangent,1}});
    };
    auto top = m.next();
    push({0,0});
    for (unsigned j=0; j<rings; ++j) {
        float theta = (j+1) * 2.63f / rings;
        auto row = m.next();
        for (unsigned i=0; i<sides; ++i) {
            float a = tau * i/sides;
            push(theta*glm::vec2(std::cos(a),std::sin(a)));
            auto a0 = row+i, a1 = row+(i+1)%sides;
            if (j)
                m.quad(surface,a0-sides,a0,a1-sides,a1);
            else
                m.indices[unsigned(surface)].insert(m.indices[unsigned(surface)].end(), {top,a0,a1});
        }
    }
    auto bottom = m.next();
    m.mesh.vertices.push_back({base-scale.y*V(tilt,1,0),-up,V(.46f),{0,.5f},{.5f,.5f},{1,0,0,1}});
    // Use the actual LOD facets, not derivatives of sub-triangle fissures.
    auto &vertices = m.mesh.vertices;
    for (size_t i = firstIndex; i < out.size(); i += 3) {
        auto &a = vertices[out[i]], &b = vertices[out[i+1]], &c = vertices[out[i+2]];
        const auto n = glm::normalize(glm::cross(b.position-a.position, c.position-a.position));
        a.normal += n;
        b.normal += n;
        c.normal += n;
    }
    for (auto i = top; i < bottom; ++i) {
        auto &v = vertices[i];
        v.normal = glm::normalize(v.normal);
        const V tangent(v.tangent);
        v.tangent = {glm::normalize(tangent - v.normal*glm::dot(tangent,v.normal)),1};
    }
    for (unsigned i=0; i<sides; ++i)
        out.insert(out.end(), {bottom,bottom-sides+(i+1)%sides,bottom-sides+i});
}

struct Strata {
    V axes;
    float phase, rounding, shear;
    unsigned flakes;
};

#include "assets/nature/rock_07.inc"

void scannedBoulder(Model &m, bool fine) {
    using Rows = std::span<const int16_t[11]>;
    const auto vertices = fine ? Rows(rockFine) : Rows(rockFar);
    const auto start = m.next();
    for (const auto &packed : vertices) {
        const auto triplet = [&](unsigned i) { return V(packed[i], packed[i+1], packed[i+2])/30000.f; };
        const auto p = triplet(0), n = glm::normalize(triplet(3)), t = triplet(6);
        const auto uv = glm::vec2(.5f) + glm::vec2(packed[9], packed[10])/30000.f;
        const V color(.66f+.34f*glm::smoothstep(-.01f,.39f,p.y));
        m.mesh.vertices.push_back({p,n,color,{0,.5f},uv,{glm::normalize(t-glm::dot(t,n)*n),1}});
    }
    const auto indices = fine ? std::span<const uint16_t>(rockFineIndices)
                              : std::span<const uint16_t>(rockFarIndices);
    auto &part = m.indices[unsigned(Surface::granite)];
    for (auto i : indices)
        part.push_back(start+i);
}

// Granite, jointed crag, mossy block, water-worn cobble, mossy shelf, reef fins.
constexpr Strata strata[] = {
    {{.68f,.55f,.57f}, .91f,.045f,-.24f,1},
    {{.48f,.76f,.54f}, 1.6f,.08f, .36f,2},
    {{.57f,.44f,.67f}, 3.1f,.035f, .28f,1},
    {{.76f,.42f,.62f}, 1.3f,.12f, .15f,0},
    {{.72f,.41f,.46f}, 4.9f,.055f,-.31f,2},
    {{.34f,.54f,.65f}, 2.4f,.11f, .43f,2},
};

void outcrop(Model &m, bool large, bool fine, unsigned variant) {
    if (large && variant == 1) {
        scannedBoulder(m,fine);
        return;
    }
    const auto [axes, phase, rounding, shear, flakes] = strata[variant];
    const bool coast = variant == 3 || variant == 5 || (variant == 0 && !large);
    const auto surface = coast ? Surface::coastal : Surface::granite;
    const float seed = phase + (large ? 0.f : 2.18f);
    const unsigned sides = 22-3*flakes;
    const V scale = large ? axes : axes*V(.85f,.89f,1.17f);
    stone(m,surface,V(0),scale,seed,rounding,shear,fine?sides:9,fine?12:5);
    for (unsigned i=0; i<flakes; ++i) {
        const V axis = radial(variant == 5 ? i*tau*.5f : .55f+i*2.68f);
        const V center = .47f*axis - .16f*up;
        const V fragment = variant == 5 ? V(.24f,.42f,.55f) : V(.29f,.25f,.33f);
        stone(m,surface,center,fragment,seed+i+1,rounding,shear,fine?9:7,fine?5:4);
    }
    // Keep the actual outcrop inside the radius used for cross-cell arbitration.
    // UV tangent vectors follow the same fit; normals use the inverse transpose.
    float radius = 0, low = 0, high = 0;
    for (const auto &v : m.mesh.vertices) {
        radius = std::max(radius,std::hypot(v.position.x,v.position.z));
        low = std::min(low,v.position.y);
        high = std::max(high,v.position.y);
    }
    const float width = (variant == 1 ? .58f : variant == 2 ? .69f : .79f)/radius;
    const V fit(width,.90f/(high-low),width);
    for (auto &v : m.mesh.vertices) {
        v.position = (v.position-low*up)*fit-.01f*up;
        v.normal = glm::normalize(v.normal/fit);
        v.tangent = glm::vec4(glm::normalize(V(v.tangent)*fit),v.tangent.w);
    }
}
} // namespace

std::shared_ptr<const Mesh> streetTreeMesh() {
    auto mesh = std::make_shared<Mesh>();
    Model m{*mesh};
    constexpr auto bark = Surface::deciduousBark;
    // Staggered scaffold limbs, with upright leaders above the spreading skirt.
    for (unsigned i=0; i<10; ++i) {
        const float t = float(i)/9.f, a = phyllotaxis*i;
        const V r = radial(a), lateral = glm::cross(up,r);
        const V collar = (2.61f+1.38f*t)*up;
        const V reach = (1.53f-1.14f*t+.12f*std::cos(4*a))*r;
        const V bend = collar+.31f*reach+.22f*lateral+.57f*up;
        const V elbow = collar+.75f*reach+(1.10f+.29f*t)*up;
        const V tip = collar+reach+(1.62f+.53f*t)*up;
        wood(m,bark,8,{{collar,.091f-.045f*t},{bend,.063f},{elbow,.042f},{tip,.012f}});
        for (unsigned j=0; j<7; ++j) {
            const float angle = a+j*phyllotaxis;
            const V origin = glm::mix(elbow,tip,float(j)/6.f);
            const V spread = radial(angle)+.28f*r+(.33f+.06f*j)*up;
            const V joint = origin+.26f*spread+.13f*up+.07f*lateral;
            const V bud = origin+.59f*spread;
            wood(m,bark,5,{{origin,.027f},{joint,.016f},{bud,.005f}});
            broadleafSprays(m,joint,bud,spread,angle,t,i,j);
        }
    }
    // Fit the entire crown, including leaf tips, to the placement envelope.
    float radius=0, high=0, low=2.61f;
    for (const auto &v:mesh->vertices) {
        radius=std::max(radius,std::hypot(v.position.x,v.position.z));
        high=std::max(high,v.position.y);
        low=std::min(low,v.position.y);
    }
    const V scale{2.4f/radius,3.9f/(high-low),2.4f/radius};
    for (auto &v:mesh->vertices) {
        v.position=(v.position-low*up)*scale+2.5f*up;
        v.normal=glm::normalize(v.normal/scale);
        v.tangent=glm::vec4(glm::normalize(V(v.tangent)*scale),v.tangent.w);
    }
    wood(m,bark,18,{{{0,-.08f,0},.215f},{{0,.05f,0},.187f},{{.014f,.48f,0},.153f},
                    {{-.023f,1.6f,.025f},.131f},{{0,2.5f,0},.121f},
                    {{0,3.36f,0},.095f},{{0,4.21f,0},.053f},{{0,4.59f,0},.012f}});
    m.publish();
    return mesh;
}

std::shared_ptr<const Mesh> sedgeMesh(unsigned variant, bool fine) {
    assert(variant < std::size(shrubs));
    auto mesh = std::make_shared<Mesh>();
    Model m{*mesh};
    const auto &habit = shrubs[variant];
    // Fine tufts have real tapered blades radiating out of the crown.
    // Sample streaks of the dense basal region of the scanned grass chart.
    const unsigned blades = fine ? 18 : 5;
    for (unsigned i = 0; i < blades; ++i) {
        const float a = i*phyllotaxis + habit.azimuth;
        const float reach = std::sqrt((i+.5f)/blades);
        const V dir = radial(a);
        const V side = glm::cross(up,dir);
        const V origin = reach*.17f*habit.width*dir-.018f*up;
        const V rise = up*(.31f+.095f*std::sin(a*8)-.12f*reach)*habit.height;
        const V bow = dir*(.09f+.15f*reach)*habit.width;
        const V mid = origin+.68f*rise+.25f*bow;
        const V tip = origin+rise+bow;
        const float u = .28f+.4f*std::abs(std::cos(a*6));
        const V n = glm::normalize(glm::cross(side,tip-origin));
        const auto start = m.next();
        auto point = [&](V p,float s,float v) {
            const V tint=glm::mix(V(.66f,.75f,.4f),V(2.2f,2.75f,1.8f),v);
            m.mesh.vertices.push_back({p,n,tint,{-.25f-.75f*v,.875f},
                                       {u+.008f*s,.04f+.23f*v},{side,1}});
        };
        point(origin-.011f*side,-1,0);
        point(origin+.011f*side,1,0);
        point(mid-.007f*side,-1,.65f);
        point(mid+.007f*side,1,.65f);
        point(tip,0,1);
        m.quad(Surface::grass,start,start+1,start+2,start+3);
        auto &out=m.indices[unsigned(Surface::grass)];
        out.insert(out.end(),{start+2,start+3,start+4});
    }
    const V r = radial(habit.azimuth);
    const V swing = .13f*habit.width*r + V(.42f*habit.lean,0,0);
    const V tip = swing + .31f*habit.height*up;
    const V tint = variant==5 ? V(2.1f,1.4f,.83f) : V(1.4f,1.78f,1.29f);
    spray(m,Surface::grass,fine?2:1,-.039f*up+.026f*r,tip,.54f*habit.width,
          .022f,0,.14f,glm::normalize(r+up),tint);
    m.publish();
    return mesh;
}

std::shared_ptr<const Mesh> natureMesh(Element kind, bool fine, unsigned variant) {
    assert(variant < 6);
    auto mesh = std::make_shared<Mesh>();
    Model m{*mesh};
    switch (kind) {
    case Element::canopy:
    case Element::secondary:
        if (variant == 5)
            snag(m,fine,kind==Element::canopy);
        else if (kind == Element::canopy)
            spruce(m,fine,variant);
        else
            deciduous(m,fine,false,variant);
        break;
    case Element::shrub: deciduous(m,fine,true,variant); break;
    case Element::fern: understory(m,fine,variant); break;
    case Element::log: log(m,fine,variant); break;
    case Element::boulder:
    case Element::rock: outcrop(m,kind==Element::boulder,fine,variant); break;
    }
    m.publish();
    return mesh;
}
} // namespace omg::env
