#include "engine/terrain/diffusion_terrain.hpp"
#include "engine/terrain/hydrograph.hpp"
#include "engine/terrain/road_sample.hpp"
#include <cassert>
#include "engine/planet/macro_field.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>

namespace omg::planet {
namespace {
using Clock = std::chrono::steady_clock;
using D = glm::dvec3;

// Stateless, independently seeded 3-D lattice. Represent negative cells modulo 2^64.
double field(D p, uint64_t seed) {
    auto x = static_cast<int64_t>(std::floor(p.x));
    auto y = static_cast<int64_t>(std::floor(p.y));
    auto z = static_cast<int64_t>(std::floor(p.z));
    auto curve = [](double a) { return a * a * (3. - 2. * a); };
    double u = curve(p.x - x), v = curve(p.y - y), w = curve(p.z - z);
    constexpr uint64_t dx = 0x9e3779b97f4a7c15ull, dy = 0xd1b54a32d192ed03ull, dz = 0xca5a826395121157ull;
    const uint64_t base = seed + dx * x + dy * y + dz * z;
    auto hash = [](uint64_t h) {
        h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ull;
        h = (h ^ (h >> 27)) * 0x94d049bb133111ebull;
        return static_cast<double>((h ^ (h >> 31)) >> 11) * 0x1p-52 - 1.;
    };
    auto pair = [&](uint64_t h) { return (1. - u) * hash(h) + u * hash(h + dx); };
    auto plane = [&](uint64_t h) { return (1. - v) * pair(h) + v * pair(h + dy); };
    return (1. - w) * plane(base) + w * plane(base + dz);
}
double ramp(double a, double b, double x) {
    double t = std::clamp((x - a) / (b - a), 0., 1.);
    return t * t * (3. - 2. * t);
}
struct Land {
    double bed, uplift, incision, plateau, grain;
};

Landform regime(Land land) {
    if (land.bed < 90.)
        return Landform::Coast;
    if (land.incision > .35)
        return land.plateau + land.uplift > .35 ? Landform::Canyon : Landform::Fan;
    if (land.uplift > .16)
        return Landform::Ridge;
    return land.plateau > .35 ? Landform::Plateau : Landform::Fan;
}

// Kinematic plate snapshot. Centres start on the vertices of an icosahedron.
// Speeds are dimensionless, normalized to one reference angular velocity.
struct Plates {
    struct Plate {
        D axis, spin;
        double buoyancy;
    };
    std::array<Plate, 12> data;
    explicit Plates(uint64_t seed) {
        auto draw = [&] {
            auto h = (seed += 0x9e3779b97f4a7c15ull);
            h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ull;
            h = (h ^ (h >> 27)) * 0x94d049bb133111ebull;
            return static_cast<double>((h ^ (h >> 31)) >> 11) * 0x1p-52 - 1.;
        };
        for (unsigned i = 0; i < data.size(); ++i) {
            D p{};
            p[i % 3] = i & 1 ? 1. : -1.;
            p[(i + 1) % 3] = i & 2 ? 1.61803398875 : -1.61803398875;
            data[i] = {glm::normalize(p + .27 * D{draw(), draw(), draw()}), D{draw(), draw(), draw()},
                       draw()};
        }
    }
    struct Stress {
        double crust, convergence;
    };
    Stress at(D d) const {
        double best = -2, second = -2, third = -2;
        unsigned a = 0, b = 0;
        double sum = 0, weight = 0;
        for (unsigned i = 0; i < data.size(); ++i) {
            const double score = glm::dot(data[i].axis, d);
            if (score > best) {
                third = second;
                second = best;
                best = score;
                b = a;
                a = i;
            } else if (score > second) {
                third = second;
                second = score;
                b = i;
            } else
                third = std::max(third, score);
            const double k = std::max(0., score - .35);
            const double w = k * k * k * k;
            sum += w * data[i].buoyancy;
            weight += w;
        }
        const D relative = glm::cross(data[a].spin - data[b].spin, d);
        const D boundary = glm::normalize(data[b].axis - data[a].axis);
        // Fade out degenerate triple junctions, so switching the second neighbour is continuous.
        const double belt = (1. - ramp(.0, .13, best - second)) * ramp(.0, .055, second - third);
        return {sum / std::max(1.e-12, weight), belt * std::clamp(glm::dot(relative, boundary), -1., 1.)};
    }
};

Land reliefBase(const Definition &world, D d, const Plates &plates) {
    auto n = [&](double scale, uint64_t layer) {
        return field(scale * d, world.seed + layer * 0x632be59bd9b4e019ull);
    };
    // Continental shelf and cratonic basins. A continuous folded contact controls uplift.
    auto stress = plates.at(d);
    double crust = .29 * stress.crust + .38 * std::min(0., stress.convergence) + n(2.7, 1) +
                   .45 * n(6., 2) + .15 * n(17., 3) + .06 * n(46., 4);
    double shelf = ramp(-.19, .14, crust);
    double plain = 500. * crust + 230. * shelf - 3400. * (1. - shelf) * (1. - shelf);
    if (plain < -500.)
        return {plain, 0, 0, 0, 0};
    double continental = ramp(-500., 160., plain);
    double contact = std::abs(n(4.8, 5) + .31 * n(13., 6) + .061 * n(56., 7));
    double compression = std::max(0., stress.convergence);
    double uplift =
        continental * (compression + (1. - compression) * .77 * (1. - ramp(.005, .18, contact)));
    double table = continental * ramp(.09, .35, n(8., 8) + .08 * n(78., 9));
    double rock = n(94., 10);
    double peak = 1. - std::abs(n(360., 11) + .31 * n(810., 12));
    double mountain = uplift * (2100. + 1200. * rock + 1800. * peak);
    // Meandering valley network, with narrow two-stage walls incised in uplifted terrain.
    double channel = std::abs(n(83., 13) + .039 * n(1250., 14) + .006 * n(7000., 15));
    double incision = (.45 * (1. - ramp(.001, .013, channel)) + .55 * (1. - ramp(.009, .053, channel)));
    double residual = 1. - incision;
    double mesa = table * (1380. + 150. * rock);
    double bed = plain + mesa + mountain - incision * (.77 * mesa + .32 * mountain);
    double grain = n(257000., 20);
    double amplitude = .12 + .88 * uplift * residual + .25 * table;
    bed += amplitude * (120. * n(3200., 16) + 31. * n(12800., 17) + 7. * n(49000., 18) + 1.5 * grain +
                        .27 * n(1280000., 19));
    return {bed, uplift, incision, table, grain};
}

D east(D n) { return glm::normalize(glm::cross(std::abs(n.y) < .99 ? D{0, 1, 0} : D{1, 0, 0}, n)); }

Land relief(const Definition &world, D d, const Plates& plates) {
    auto land=reliefBase(world,d,plates);
    if(world.macro.tier && world.field) land.bed+=world.field->at(d).meters;
    return land;
}
void requirePrepared(const Definition& world) {
    if(world.macro.tier && (!world.field||world.field->options!=world.macro||world.field->seed!=world.seed))
        throw std::invalid_argument("prepare the selected planet AI field before sampling");
}
RoadSample survey(Land land) {
    return {std::max(0., land.bed), float(1. - ramp(-15., 8., land.bed)), float(land.incision)};
}
Surface evaluate(const Definition &world, D d, const Plates &plates, Land land) {
    Surface s;
    const auto ground = survey(land);
    s.height = ground.height;
    s.incision = ground.incision;
    s.normal = d;
    if (land.bed > 0) {
        // A fixed metric stencil samples the same continuous field across tile and face boundaries.
        const D u = east(d), v = glm::cross(d, u);
        const double delta = 1. / world.radius;
        auto diff = [&](D tangent) {
            auto h = [&](double sign) {
                return std::max(0., relief(world, glm::normalize(d + sign * delta * tangent), plates).bed);
            };
            return .5 * (h(1.) - h(-1.));
        };
        s.normal = glm::normalize(d * (1. + s.height / world.radius) - diff(u) * u - diff(v) * v);
    }
    double slope = 1. - glm::dot(s.normal, d);
    double polar = std::abs(d.y);
    double cold = ramp(2550., 3700., s.height + 3900. * std::pow(polar, 5) + land.grain * 70.);
    // Continuous weights for mutually exclusive substrates; vegetation is separate coverage.
    s.water = ground.water;
    double left = 1. - s.water;
    auto take = [&](double factor) {
        auto weight = left * factor;
        left -= weight;
        return float(weight);
    };
    s.rock = take(ramp(.035, .22, slope));
    s.ice = take(cold * ramp(.76, .99, polar));
    s.snow = take(cold);
    s.sand = take(1. - ramp(12., 88., s.height));
    s.gravel = take(.43 * land.incision + .54 * ramp(.003, .05, slope));
    s.soil = float(left);
    s.vegetation = s.soil * float((1. - ramp(650., 2800., s.height)) * (1. - land.plateau * .92));
    if(world.macro.tier && world.field) {
        const auto macro=world.field->at(d);
        s.moistureResidual=macro.moisture;
        s.macroSuitability=s.water>=.5f?0.f:macro.suitability;
        // Bias substrate ecology; the cold, sand and solid-rock budgets are
        // still set by the same height/water/slope/latitude as the mesh.
        s.vegetation=std::clamp(s.vegetation+s.soil*macro.moisture,0.f,s.soil);
    }
    D water = glm::mix(D{.012, .25, .29}, D{.008, .055, .14}, ramp(0., 800., -land.bed));
    D stone = glm::mix(D{.26, .235, .22}, D{.44, .18, .082}, land.plateau);
    D tint = stone * double(s.rock) + D{.23, .205, .16} * double(s.gravel) +
             D{.67, .48, .24} * double(s.sand) + D{.42, .25, .125} * double(s.soil - s.vegetation) +
             D{.096, .215, .087} * double(s.vegetation) + D{.85, .9, .98} * double(s.snow) +
             D{.40, .68, .83} * double(s.ice);
    s.color = glm::vec3(water * double(s.water) + tint * (.91 + .09 * land.grain));
    return s;
}
} // namespace

macro::Features macroInputs(const Definition& world,D d) {
    const Plates plate(world.seed);
    const auto base=reliefBase(world,d,plate);
    const auto u=east(d),v=glm::cross(d,u);
    constexpr double angular=.009;
    const auto h=[&](D e){return reliefBase(world,glm::normalize(d+angular*e),plate).bed;};
    const auto a=h(u), b=h(-u), c=h(v), e=h(-v);
    const auto unit=[](double x){return float(std::clamp(x,0.,1.));};
    const double polar=std::abs(d.y);
    const double relief=std::hypot(a-b,c-e);
    const auto slope=unit(relief/920.);
    const auto shore=unit(1.-std::abs(base.bed)/610.);
    const auto moisture=unit(.54+.24*field(4.6*d,world.seed^0x6d6f697374757265ull)-.25*polar);
    const auto ridge=unit(.65*base.uplift+.22*base.plateau+.14*relief/1800.);
    const auto basin=unit(.52*base.incision+.36*(1.-ramp(270.,2450.,base.bed))+
                          .14*ramp(25.,480.,.25*(a+b+c+e)-base.bed));
    const auto access=unit(.44*(1.-slope)+.32*shore+.22*basin-.20*polar);
    return {float(std::clamp(base.bed/4200.,-1.,1.)),shore,float(polar),moisture,slope,ridge,basin,access};
}

RoadSample roadSample(const Definition &world, D up) {
    assert(std::abs(glm::dot(up, up) - 1.) < 1.e-9);
    assert(!world.macro.tier || world.field);
    return survey(relief(world, up, Plates(world.seed)));
}

Surface sample(const Definition &world, D d) {
    world.validate();
    requirePrepared(world);
    double len = glm::length(d);
    if (!(len > 0 && std::isfinite(len)))
        throw std::invalid_argument("invalid surface direction");
    const Plates plates(world.seed);
    d /= len;
    return evaluate(world, d, plates, relief(world, d, plates));
}

namespace {
// Small, closed headwater basins. Use a fixed survey grid, independent of
// the currently selected render LOD. Cache the last survey per terrain job.
struct BasinSurvey {
    std::optional<Tile> cell;
    double spill{};
    std::uint64_t id{};

    void update(const Definition &world, D radial, const Plates &plates) {
        const auto tile = locate(radial, 16);
        if (cell == tile)
            return;
        cell = tile;
        const double floor = relief(world, direction(tile), plates).bed;
        spill = 0;
        if (floor < 8.)
            return;
        double level = floor + 8.;
        for (unsigned i = 0; i < cells; ++i) {
            for (D d : {direction(tile, i, 0), direction(tile, cells, i),
                        direction(tile, cells - i, cells), direction(tile, 0, cells - i)}) {
                level = std::min(level, relief(world, d, plates).bed);
                if (level < floor + .5)
                    return;
            }
        }
        // Leave a freeboard below the lowest sampled sill.
        spill = floor + .75 * (level - floor);
        id = (std::uint64_t(tile.face + 1) << 32) | (std::uint64_t(tile.x) << 16) | tile.y;
    }
};

std::optional<WaterColumn> column(const Definition &world, D d, const Plates &plates,
                                  const Surface &s, BasinSurvey &basin) {
    if (s.height == 0)
        return WaterColumn{WaterKind::ocean, 1, 0., d, {}, 1025.f};
    basin.update(world, d, plates);
    if (basin.spill > s.height)
        return WaterColumn{WaterKind::lake, basin.id, basin.spill, d, {}, 1000.f};

    // Incision is the terrain generator's meandering river network. Cut
    // the submerged channel below the surveyed bank elevation. Its free
    // surface inherits the one-metre metric gradient of the valley.
    if (s.incision <= .94)
        return {};
    const D downhill = s.normal * glm::dot(s.normal, d) - d;
    const double slope = glm::length(downhill);
    const D flow = downhill * (12. / std::sqrt(1. + 16. * slope * slope));
    return WaterColumn{WaterKind::river, 2, s.height, s.normal, glm::vec3(flow), 1000.f};
}

// The near mesh has a 17x17 climate grid. Reuse its two UV floats as exact
// 24-bit integers. mesh.vert unpacks all fields BEFORE raster interpolation.
float chart(unsigned grid, float a, float b, float c, float d) {
    static_assert(cells == 16);
    const auto q = [](float v) { return unsigned(v * 31.f + .5f); };
    return float(grid | q(a) << 5 | q(b) << 10 | q(c) << 15 | unsigned(d * 15.f + .5f) << 20);
}

enum class Survey { geometry, flight, hydraulic };
Terrain buildTerrain(const Definition &world, Patch patch, Survey survey) {
    const bool hydraulic = survey == Survey::hydraulic;
    const bool charts = survey != Survey::geometry && patch.tile.level >= 15;
    world.validate();
    requirePrepared(world);
    patch.tile.validate();
    if (patch.stitch > 15)
        throw std::invalid_argument("invalid stitch mask");
    auto start = Clock::now();
    Terrain result{};
    result.patch = patch;
    constexpr unsigned stride = cells + 1, count = stride * stride;
    const Plates plates(world.seed);
    std::array<Surface, count> values;
    std::array<D, count> positions;
    std::array<double, count> depths{};
    std::array<float, count> oceanBed{};
    BasinSurvey basin;
    for (unsigned i = 0; i < count; ++i) {
        const auto d = direction(patch.tile, i % stride, i / stride);
        const auto land = relief(world, d, plates);
        auto &s = values[i];
        s = evaluate(world, d, plates, land);
        oceanBed[i] = float(std::min(0., land.bed));
        if (hydraulic) {
            if (const auto wet = column(world, d, plates, s, basin)) {
                depths[i] = wet->kind == WaterKind::river
                    ? 3.5 * ramp(.94, .998, s.incision) * ramp(0., 3., s.height)
                    : wet->elevation - land.bed;
                s.height = wet->elevation;
                s.normal = wet->normal;
                s.water = float(.5 + .5 * ramp(0., 2., depths[i]));
                s.color = glm::mix(glm::vec3(.027f, .24f, .25f), glm::vec3(.008f, .055f, .14f),
                                   float(ramp(0., 8., depths[i])));
            } else {
                s.water = 0;
            }
        }
        positions[i] = d * (world.radius + values[i].height);
    }
    if (patch.tile.level >= 11 &&
        std::ranges::any_of(values, [](const Surface &s) { return s.water == 0.f; })) {
        const auto land = relief(world, direction(patch.tile), plates);
        diffuseTerrain(world, patch.tile, regime(land), values, positions);
    }
    auto sampled = Clock::now();
    result.origin = positions[count / 2];
    auto &mesh = result.mesh;
    mesh.vertices.reserve(count);
    mesh.indices.reserve(cells * cells * 6);
    uint64_t checksum = 0xcbf29ce484222325ull;
    auto hash = [&](uint64_t x) { checksum = (checksum ^ x) * 0x100000001b3ull; };
    for (unsigned i = 0; i < count; ++i) {
        const auto &s = values[i];
        glm::vec2 uv = glm::vec2(i % stride, i / stride) / float(cells);
        float elevation = float(s.height);
        if (charts) {
            // Negative first coordinate identifies chart payloads even when
            // the landed district omits distant ground texture bindings.
            uv = {-1.f-chart(i % stride, s.rock, s.soil, s.sand, s.ice),
                  chart(i / stride, s.gravel, s.vegetation, s.incision, s.snow)};
            // Keep the surface geometry at sea level. The signed bed in the
            // optical band resolves the waterline even on mixed wet triangles.
            elevation += std::max(-256.f, oceanBed[i]);
        }
        mesh.vertices.push_back({glm::vec3(positions[i] - result.origin),
                                 glm::vec3(s.normal),
                                 s.color,
                                 // Signed elevation in the near optical band.
                                 {s.water, 1.f + elevation / 65536.f},
                                 uv,
                                 {glm::vec3(east(s.normal)), 1.f}});
        if (hydraulic) {
            hash(std::bit_cast<uint64_t>(depths[i]));
            if (depths[i] > 0.)
                positions[i] -= direction(patch.tile, i % stride, i / stride) * depths[i];
        }
        for (int k = 0; k < 3; ++k) {
            hash(std::bit_cast<uint64_t>(positions[i][k]));
            hash(std::bit_cast<uint64_t>(s.normal[k]));
            hash(std::bit_cast<uint32_t>(s.color[k]));
        }
    }
    // A 2x2 fan can omit any subset of its four outer midpoints, including at corners.
    static_assert(cells % 2 == 0);
    for (unsigned y = 0; y < cells; y += 2)
        for (unsigned x = 0; x < cells; x += 2) {
            unsigned a = y * stride + x, c = a + stride + 1, prev = a;
            auto add = [&](unsigned index) {
                mesh.indices.insert(mesh.indices.end(), {c, prev, index});
                prev = index;
            };
            if (y || !(patch.stitch & Bottom))
                add(a + 1);
            add(a + 2);
            if (x + 2 != cells || !(patch.stitch & Right))
                add(a + stride + 2);
            add(a + 2 * stride + 2);
            if (y + 2 != cells || !(patch.stitch & Top))
                add(a + 2 * stride + 1);
            add(a + 2 * stride);
            if (x || !(patch.stitch & Left))
                add(a + stride);
            add(a);
        }
    for (auto index : mesh.indices)
        hash(index);
    result.checksum = checksum;
    mesh.finalize();
    auto built = Clock::now();
    result.collision.assign(positions.begin(), positions.end());
    using Ms = std::chrono::duration<double, std::milli>;
    result.generationMs = Ms(sampled - start).count();
    result.meshMs = Ms(built - sampled).count();
    result.collisionMs = Ms(Clock::now() - built).count();
    return result;
}
} // namespace

std::optional<WaterColumn> waterColumn(const Definition &world, D radial) {
    return waterColumn(world, radial, sample(world, radial));
}

std::optional<WaterColumn> waterColumn(const Definition &world, D radial, const Surface &s) {
    BasinSurvey survey;
    return column(world, radial, Plates(world.seed), s, survey);
}

Terrain generate(const Definition &world, Patch patch) {
    return buildTerrain(world, patch, Survey::geometry);
}
Terrain generateFlight(const Definition &world, Patch patch) {
    return buildTerrain(world, patch, Survey::flight);
}
Terrain generateHydraulic(const Definition &world, Patch patch) {
    return buildTerrain(world, patch, Survey::hydraulic);
}
} // namespace omg::planet
