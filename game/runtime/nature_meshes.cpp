#include "game/runtime/nature_assets.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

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

void spruce(Model &m, bool fine) {
    auto bark = Surface::coniferBark;
    if (fine) {
        wood(m,bark,15,{{{0,-.23f,0},.259f},{{0,.045f,0},.217f},{{-.024f,.43f,0},.153f},
                        {{-.036f,1.41f,.028f},.135f},{{.017f,2.84f,.05f},.108f},
                        {{.061f,4.8f,.02f},.07f},{{0,6.76f,0},.017f}});
        for (unsigned i=0; i<6; ++i) {
            V r = radial(1.047f*i);
            wood(m,bark,6,{{.3f*r-.062f*up,.054f},{.155f*r+.062f*up,.082f},{.35f*up,.057f}});
        }
    } else
        wood(m,bark,5,{{{0,-.18f,0},.18f},{{0,6.76f,0},.018f}});

    unsigned layers = fine ? 10 : 7;
    for (unsigned i=0; i<layers; ++i) {
        float t = float(i)/(layers-1);
        unsigned count = fine ? 7 - i%3 : 4;
        for (unsigned j=0; j<count; ++j) {
            float angle = phyllotaxis*i + tau*j/count + .15f*std::sin(21.f*i+2.f*j);
            float drift = std::sin(23*angle + 4*i);
            V r = radial(angle), side = glm::cross(up,r);
            V base = (1.52f + 4.98f*t + .17f*drift)*up;
            float length = (1.57f - 1.19f*t)*(.98f + .18f*std::sin(13*angle));
            V span = r*length;
            V joint = base + .48f*span + (.06f + .15f*t)*up;
            V end = base + span + (-.18f + .42f*t + .1f*drift)*up;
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
                spray(m,Surface::pine,2,base+.42f*up,tip-base-.42f*up,2.32f-1.34f*t,.12f,
                      .53f*drift,.55f,r,tint);
            }
        }
    }
    for (unsigned k=0; k<4; ++k) {
        V r = radial(phyllotaxis*k);
        spray(m,Surface::pine,fine?3:1,6.35f*up,.29f*r+(.98f-.12f*k)*up,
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

void deciduous(Model &m, bool fine, bool bush) {
    auto bark = Surface::deciduousBark;
    auto surface = bush ? Surface::sprig : Surface::broadleaf;
    V fork = bush ? V(0,-.067f,0) : V(-.047f,1.34f,.09f);
    // The leader continues inside the bole. Stagger the other collars
    // along its curved axis so no exposed rim cuts across the fork.
    const V neck{.008f,.86f,.13f};
    unsigned limbs = bush ? 8 : 5;
    for (unsigned i=0; i<limbs; ++i) {
        float t = float(i)/(limbs-1), a = phyllotaxis*i;
        V r = radial(a), side = glm::cross(up,r);
        V reach = bush ? (.57f-.39f*t)*r + (.38f+.36f*t)*up
                       : (1.13f-.78f*t)*r + (1.14f+1.45f*t)*up;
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
            float angle = a + phyllotaxis*k;
            V branch = radial(angle);
            V spread = branch + (.23f+.52f*s)*up + .37f*r;
            V bud = origin + (bush?.136f:.565f)*spread;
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
                float size = (bush?.344f:.835f) * (1+.18f*curl);
                if (fine) {
                    V growth = size*glm::normalize(shoot);
                    for (float sign : {-1.f,1.f})
                        spray(m,surface,3,bud,growth + sign*.16f*size*side,size*.91f,.183f*size,
                              sign*.79f + .64f*curl,.91f*curl,crown,tint);
                } else {
                    spray(m,surface,1,glm::mix(fork,tip,.68f),bud-.68f*tip-.32f*fork+size*glm::normalize(shoot),
                          size*2.39f,0,.98f*curl,0,crown,tint);
                }
            }
        }
    }
}

void understory(Model &m, bool fine) {
    unsigned count = fine ? 12 : 6;
    for (unsigned i=0; i<count; ++i) {
        float t = float(i)/(count-1);
        V r = radial(phyllotaxis*i);
        float drift = std::sin(37.f*i);
        V tip = (.62f-.47f*t+.069f*drift)*r + (.16f+.57f*t+.06f*drift)*up;
        spray(m,Surface::frond,fine?7:2,-.046f*up,tip,fine?.26f:.38f,.274f-.184f*t,
              .34f*drift,.89f*drift,glm::normalize(up+r),V(.93f+.22f*drift,1,.85f));
    }
    for (unsigned i=0; i<(fine?13u:6u); ++i) {
        V r = radial(phyllotaxis*i + .92f);
        float swing = std::sin(11.f*i);
        V base = (.28f+.16f*swing)*r - .062f*up;
        V tip = (.34f+.16f*std::cos(73.f*i))*up + (.17f+.12f*swing)*r;
        spray(m,Surface::grass,fine?4:1,base,tip,.38f,.082f,.88f*swing,.62f,r,V(1.1f,1,.78f));
    }
}

void log(Model &m, bool fine) {
    auto bark = Surface::decay;
    if (fine) {
        wood(m,bark,23,{{{-1.09f,.165f,0},.21f},{{-.96f,.17f,.019f},.195f},
                        {{-.66f,.183f,.022f},.203f},{{-.43f,.175f,.014f},.192f},
                        {{-.29f,.16f,.021f},.17f},{{.21f,.172f,.094f},.166f},
                        {{.58f,.154f,.083f},.17f},{{.85f,.14f,.061f},.151f},{{1.1f,.142f,.038f},.141f}});
        wood(m,bark,11,{{{-.51f,.24f,-.061f},.089f},{{-.465f,.34f,-.153f},.06f},{{-.36f,.487f,-.186f},.046f}});
        wood(m,bark,9,{{{.57f,.207f,.151f},.063f},{{.651f,.28f,.253f},.047f},{{.73f,.32f,.321f},.033f}});
    } else
        wood(m,bark,8,{{{-1.09f,.165f,0},.21f},{{.21f,.172f,.094f},.166f},{{1.1f,.142f,.038f},.141f}});
}

// Intersect a ray with the bisector planes of a local 3D Voronoi cell.
// A rounded maximum bevels each cleavage edge. An oblique erosion band
// breaks up the silhouette. Use one polar UV chart, closing below grade.
void stone(Model &m, bool mossy, V base, V scale, float phase, unsigned sides, unsigned rings) {
    std::array<V,17> planes;
    for (unsigned i = 0; i < planes.size(); ++i) {
        float y = 1 - (2*i+1.f)/planes.size();
        V normal = y*up + std::sqrt(1-y*y)*radial(i*phyllotaxis + phase);
        planes[i] = normal * (1.13f + .22f*std::sin(7.2f*i+phase));
    }
    auto surface = mossy ? Surface::granite : Surface::coastal;
    auto position = [&](glm::vec2 uv) {
        float theta = glm::length(uv);
        V dir = std::cos(theta)*up;
        if (theta > 0)
            dir += (std::sin(theta)/theta)*V(uv.x,0,-uv.y);
        float inv = 0;
        for (auto plane : planes) {
            float h = glm::dot(dir,plane);
            float edge = std::max(0.f,.17f-std::abs(inv-h));
            inv = std::max(inv,h) + edge*edge/.68f;
        }
        float stratum = dir.y + .31f*dir.x - .19f*dir.z;
        float erosion = .094f*std::exp(-88*stratum*stratum) + .027f*std::sin(12*dir.x+17*dir.z+phase);
        return base + scale*dir*(1/inv-erosion);
    };
    auto push = [&](glm::vec2 uv) {
        constexpr glm::vec2 du{.065f,0}, dv{0,.065f};
        V p = position(uv);
        V tangent = glm::normalize(position(uv+du)-position(uv-du));
        V n = glm::normalize(glm::cross(tangent,position(uv+dv)-position(uv-dv)));
        V tone = mossy ? moss(p,n.y) : V(1,.97f,.91f);
        tone *= .46f+.54f*glm::smoothstep(-.11f,.22f,p.y);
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
    m.mesh.vertices.push_back({base-scale.y*up,-up,V(.46f),{0,.5f},{.5f,.5f},{1,0,0,1}});
    auto &out = m.indices[unsigned(surface)];
    for (unsigned i=0; i<sides; ++i)
        out.insert(out.end(), {bottom,bottom-sides+(i+1)%sides,bottom-sides+i});
}

void outcrop(Model &m, bool mossy, bool fine) {
    V scale = mossy ? V(.645f,.453f,.57f) : V(.59f,.55f,.421f);
    stone(m,mossy,.183f*up,scale,mossy?.91f:4.8f,fine?19:9,fine?12:4);
    stone(m,mossy,{.446f,.04f,.29f},V(.273f,.19f,.216f),2.37f,fine?10:6,fine?5:3);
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

std::shared_ptr<const Mesh> sedgeMesh() {
    auto mesh = std::make_shared<Mesh>();
    Model m{*mesh};
    for (unsigned i=0; i<3; ++i) {
        const V r = radial(i*2.094395f);
        spray(m, Surface::grass, 2, -.032f*up+.043f*r, .126f*r+(.32f+.052f*i)*up,
              .48f, .055f, .17f*i, .72f, glm::normalize(r+up), V(.88f,.83f,.68f));
    }
    m.publish();
    return mesh;
}

std::shared_ptr<const Mesh> natureMesh(Element kind, bool fine) {
    auto mesh = std::make_shared<Mesh>();
    Model m{*mesh};
    switch (kind) {
    case Element::canopy: spruce(m,fine); break;
    case Element::secondary: deciduous(m,fine,false); break;
    case Element::shrub: deciduous(m,fine,true); break;
    case Element::fern: understory(m,fine); break;
    case Element::log: log(m,fine); break;
    case Element::boulder:
    case Element::rock: outcrop(m,kind==Element::boulder,fine); break;
    }
    m.publish();
    return mesh;
}
} // namespace omg::env
