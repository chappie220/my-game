#include "game/runtime/weather_fx.hpp"
#include "engine/settlement/stream.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>

namespace omg::settlement::walkable {
WeatherBatch weatherBatch(const env::WeatherSnapshot &w) {
    using enum env::WeatherKind;
    if (w.hailRate > 0. && w.hailRate >= std::max(w.snowRate,w.rainRate))
        return {Particle::Hail, unsigned(11500. * std::sqrt(std::min(w.hailRate, 24.))), .66f, .00083f};
    if (w.snowRate > 0. && w.snowRate >= w.rainRate)
        return {Particle::Snow, unsigned(34000. * std::sqrt(std::min(w.snowRate, 4.))), .74f, w.kind == blizzard ? .0075f : .0016f};
    if (w.rainRate > 0.) {
        const auto strength = float(std::sqrt(std::min(1., w.rainRate / 74.)));
        return {Particle::Rain, unsigned(139000.f * strength), .076f + .165f * strength,
                .0075f + .0165f * strength, w.kind == thunderstorm && w.lightningRate > 0.};
    }
    if (w.dust > 0.) return {Particle::Sand, unsigned(12000. * w.dust), .26f, .011f};
    return {};
}

void WeatherFx::setShelters(const Plan &plan, const city::Snapshot &survey, const glm::mat4 &transform) {
    west_ = -glm::vec3(transform[0]);
    shelters_.clear();
    shelters_.reserve(plan.parcels.size() + survey.buildings.size());
    for (const auto &p : plan.parcels) {
        // District footprints are already axis-aligned in the street chart.
        // Cover pitched eaves, entrance awnings and rooftop plant enclosures.
        const auto &r = p.footprint;
        glm::vec2 lo(r.x0, r.y0), hi(r.x1, r.y1);
        shelters_.push_back({.5f * (lo + hi), .5f * (hi - lo) + .65f, glm::mat2(1.f),
                             float(p.origin.z + p.floors * 3.6 + 2.)});
    }
    for (const auto &b : survey.buildings) {
        const auto &p = b.footprint;
        assert(p.size() == 4 && p[0] != p[1]);
        const glm::vec2 along(glm::normalize(p[1] - p[0]));
        const glm::mat2 axes(along, glm::vec2(-along.y, along.x));
        glm::vec2 lo(0), hi(0);
        for (auto v : p) {
            const auto point = glm::transpose(axes) * glm::vec2(v - p[0]);
            lo = glm::min(lo, point);
            hi = glm::max(hi, point);
        }
        auto local = glm::mat2(transform) * axes;
        glm::vec3 origin(transform * glm::vec4(p[0].x, p[0].y, b.base, 1.));
        shelters_.push_back({glm::vec2(origin) + local * (.5f * (lo + hi)), .5f * (hi - lo) + 1.35f,
                             glm::transpose(local), origin.z + float(b.height) + .5f});
    }
}

namespace {
using V = glm::vec3;
constexpr float radius = 15.f;
struct Random {
    std::uint32_t state;
    float next() {
        state = state * 747796405u + 2891336453u;
        const auto word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
        return float(((word >> 22u) ^ word) >> 8u) * 0x1p-24f;
    }
};

std::shared_ptr<const Mesh> prototype(bool ice) {
    auto mesh = std::make_shared<Mesh>();
    // Surface code -64 selects the depth-tested atmospheric branch in home.frag.
    const auto vertex = [&](V point, float intensity, glm::vec2 uv) {
        mesh->vertices.push_back({point, {0, 0, 1}, V(intensity), {-64.f, 0.f}, uv});
    };
    if (ice) {
        constexpr std::array<V, 4> ring{{{1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}}};
        for (int side : {-1, 1})
            for (unsigned i = 0; i < ring.size(); ++i) {
                const float facet = .53f + .23f * float((i * 3 + (side > 0)) % 4);
                vertex(ring[i], facet, {.42f, 0.f});
                vertex(ring[(i + 1) % 4], facet, {0.f, .42f});
                vertex({0, 0, float(side)}, facet, {});
            }
        for (unsigned i = 0; i < mesh->vertices.size(); ++i) mesh->indices.push_back(i);
    } else {
        for (float y : {-1.f, 1.f})
            for (float x : {-1.f, 1.f}) vertex({x, y, 0}, 1.f, {x, y});
        mesh->indices = {0, 1, 2, 1, 3, 2};
    }
    mesh->finalize();
    return mesh;
}

using Instances = std::vector<glm::mat4>;
void submit(Frame &frame, Instances instances, V color, float opacity, bool ice = false) {
    if (instances.empty()) return;
    static const auto ribbon = prototype(false), pellet = prototype(true);
    const auto &mesh = ice ? pellet : ribbon;
    Material m;
    m.model = Material::Model::Weather;
    m.emissive = color;
    m.roughness = opacity;
    Draw draw{mesh, 0, static_cast<unsigned>(mesh->indices.size()), true, false, glm::mat4(1.f), m};
    draw.instances = std::make_shared<const Instances>(std::move(instances));
    frame.draws.push_back(std::move(draw));
}

// The long axis follows the physical trajectory. Across it we integrate
// a narrow profile perpendicular to the viewing ray.
glm::mat4 ribbonAt(V position, V axis, V ray, float width) {
    V across = glm::cross(ray, axis);
    if (glm::dot(across, across) < 1.e-14f) {
        // A head-on trajectory projects to a circular point.
        across = glm::cross(ray, std::abs(ray.z) < .9f ? V(0, 0, 1) : V(1, 0, 0));
        axis = glm::normalize(glm::cross(across, ray)) * 1.e-6f;
    }
    across = glm::normalize(across);
    return {{across * width, 0}, {axis, 0}, {glm::normalize(glm::cross(across, axis)), 0}, {position, 1}};
}

LightningFlash strike(Frame &frame, V west, std::uint32_t event) {
    Random random{event + 97};
    V side(-west.y, west.x, 0);
    // The storm cell is fixed in the survey, west of the district and
    // displaced south along the clear arterial sightline.
    const V base = west * 1320.f + side * (415.f + 185.f * random.next());
    const V source = base + V(0, 0, 1200);
    Instances path;
    // Fractal midpoint displacement in a vertical curtain under the cloud base.
    auto channel = [&](auto &&self, V a, V b, float width, int depth) -> void {
        if (depth == 0) {
            const V center = .5f * (a + b);
            auto segment = ribbonAt(center, .82f * (b - a), glm::normalize(center - frame.eyeWorld), width);
            // Lightning needs a continuous core rather than tapered drop tips.
            path.push_back(segment);
            return;
        }
        const float span = glm::length(b - a);
        const float lateral = (random.next() - .5f) * .48f;
        const float along = (random.next() - .5f) * .24f;
        const V kink = .5f * (a + b) + span * (lateral * side + along * west);
        self(self, a, kink, width, depth - 1);
        if (depth == 5 || (depth == 4 && random.next() < .45f)) {
            const V fork = kink + span * ((random.next() < .5f ? .72f : -.72f) * side - V(0, 0, .85));
            self(self, kink, fork, .46f * width, 3);
        }
        self(self, kink, b, width, depth - 1);
    };
    channel(channel, source, base + 130.f * side, 3.9f, 7);
    const float flash = frame.atmosphere.fogLightning.z;
    Instances glow = path;
    for (auto &m : glow) m[0] *= 5.f;
    submit(frame, std::move(glow), V(3.f, 4.f, 8.f) * flash, .14f * flash);
    submit(frame, std::move(path), V(30.f, 39.f, 62.f) * flash, .96f * flash);
    const V delta = base + 130.f * side - frame.eyeWorld;
    const V right = glm::normalize(V(glm::transpose(frame.viewProjection)[0]));
    const float distance = glm::length(delta);
    assert(distance > 0.f);
    return {event, distance, glm::clamp(glm::dot(delta, right) / distance, -1.f, 1.f)};
}

// Wheel centres and support slopes follow vehicles::support. The emitter
// follows the contact patch, while ejected particles fall behind each tyre.
void spray(Frame &frame, const vehicles::Vehicle &v, const env::WeatherSnapshot &weather, float seconds) {
    const float speed = std::abs(v.speed);
    const float snow = float(weather.snowCover);
    const float load = std::max(float(weather.wetness), snow);
    if (speed <= 2.5f || load == 0.f) return;
    const float strength = load * glm::smoothstep(2.5f, 10.f, speed);
    const auto spec = vehicles::spec(v.model);
    const V forward(std::cos(v.yaw), std::sin(v.yaw), std::tan(v.pitch));
    const V left(-forward.y, forward.x, std::tan(v.roll));
    const V behind = v.speed > 0 ? -forward : forward;
    const V wind(frame.atmosphere.windPlanet);
    Random random{0x751ba5u};
    const auto count = unsigned(1050.f * strength);
    Instances mist, drops;
    mist.reserve(count);
    drops.reserve(3 * count);
    for (float axle : {-1.f, 1.f})
        for (float side : {-1.f, 1.f}) {
            const V wheel = V(v.x,v.y,v.z) + (.5f * spec.base * axle) * forward
                          + (.5f * spec.track * side) * left;
            for (unsigned i = 0; i < count; ++i) {
                const bool fine = (i % 4) == 0;
                const float seed = random.next();
                const float along = speed * (.48f + .48f * random.next());
                const float across = (.02f + .23f * random.next()) * speed;
                const float rise = speed * (.10f + .34f * random.next());
                const float lifetime = std::min(.47f, 2.f * rise / 9.81f);
                const float t = glm::fract(seed + seconds / lifetime);
                const float age = t * lifetime;
                const float scatter = random.next() - .5f;
                const V velocity = along * behind + side * across * left + V(0,0,rise)
                                 + wind * (fine ? .08f : .023f);
                const V p = wheel + .15f * behind + (.19f * scatter) * left + age * velocity
                          + V(0,0,.038f - 4.905f * age * age);
                const V delta = p - frame.eyeWorld;
                if (glm::dot(delta, delta) < .85f * .85f) continue;
                const float fade = 1.f - t * t;
                const float width = fine ? (.038f + .17f * t) * fade : (.008f + .008f * scatter) * fade;
                const V axis = (velocity - V(0,0,9.81f * age)) * ((fine ? .022f : .003f) * fade);
                (fine ? mist : drops).push_back(ribbonAt(p, axis, glm::normalize(delta), width));
            }
        }
    const float light = .14f + .86f * glm::smoothstep(-.12f, .25f, frame.light.direction.z);
    const V color = light * glm::mix(V(.55f,.64f,.74f), V(.94f,1.03f,1.19f), snow);
    submit(frame, std::move(mist), color, .047f + .025f * snow);
    submit(frame, std::move(drops), color, .31f + .29f * snow);
}
} // namespace

std::optional<LightningFlash> WeatherFx::append(Frame &frame, const env::WeatherSnapshot &weather, float seconds,
                                                 std::span<const vehicles::Vehicle> cars,
                                                 env::WeatherTransport transport) const {
    for (const auto &car : cars) spray(frame, car, weather, seconds);
    const auto batch = weatherBatch(weather);
    if (batch.particle == Particle::None) return std::nullopt;
    assert(glm::length(west_) > .99f);
    std::optional<LightningFlash> flash;
    if (batch.lightning && frame.atmosphere.fogLightning.z > .015f)
        flash = strike(frame, west_, std::uint32_t(transport.cycles));
    const V eye = frame.eyeWorld;
    const bool sand = batch.particle == Particle::Sand;
    const bool snow = batch.particle == Particle::Snow;
    const bool hail = batch.particle == Particle::Hail;
    const V wind(frame.atmosphere.windPlanet);
    const float coupling = hail ? .27f : snow ? .78f : sand ? .94f : .63f;
    const V fall(0, 0, hail ? 21.f : snow ? 1.38f : sand ? .11f : 8.9f);
    const V velocity = wind * coupling - fall;
    const V travel = V(transport.windTravel) * coupling - seconds * fall;
    const V extent(radius, radius, sand ? 1.55f : radius);
    const V center(eye.x, eye.y, sand ? extent.z : eye.z);

    // Restrict shelter tests to the immediate neighbourhood, keeping the
    // immutable full set independent of camera yaw, streaming and frustum.
    // Maximum half-exposure at the largest size and velocity sample,
    // including flutter and the swept width of the primitive.
    const float margin = .5f * batch.exposure * 1.36f * (1.07f * glm::length(velocity) + 5.f) + .08f;
    std::vector<const Shelter *> nearby;
    for (const auto &s : shelters_) {
        const auto delta = glm::abs(s.toLocal * (glm::vec2(center) - s.center));
        if (glm::all(glm::lessThanEqual(delta, s.half + (radius + margin))))
            nearby.push_back(&s);
    }

    // Moving OBBs live only for this frame. Include slope-induced roof rise
    // and test the full streak radius against the moving envelope below.
    std::vector<Shelter> cabins;
    cabins.reserve(cars.size());
    for (const auto &car : cars) {
        const auto box = vehicles::bounds(car);
        const glm::vec2 forward(std::cos(box.yaw), std::sin(box.yaw));
        const glm::mat2 axes(forward, glm::vec2(-forward.y, forward.x));
        cabins.push_back({{box.x,box.y}, {box.hx,box.hy}, glm::transpose(axes), box.z + box.hz});
        nearby.push_back(&cabins.back());
    }

    Random random{0xa1503u};
    Instances particles;
    particles.reserve(batch.count / 4);
    for (unsigned i = 0; i < batch.count; ++i) {
        // Advance a world-locked periodic lattice and wrap around the eye.
        // Consume a fixed number of random samples before any rejection.
        const V start{random.next(), random.next(), random.next()};
        const float size = .64f + .72f * random.next();
        const float phase = 6.283185f * random.next();
        const float variation = .93f + .14f * random.next();
        V motion = velocity * variation;
        V displacement = travel * variation;
        if (snow || sand) {
            const float angle = phase + seconds * (1.85f + size);
            const V oscillation(std::sin(angle), std::cos(angle), .52f * std::sin(2.f * angle));
            const V tangent(std::cos(angle), -std::sin(angle), 1.04f * std::cos(2.f * angle));
            const float amplitude = weather.kind == env::WeatherKind::blizzard ? .93f : .18f;
            displacement += amplitude * oscillation;
            motion += amplitude * (1.85f + size) * tangent;
        }
        const V position = center + glm::mod(start * (2.f * extent) + displacement - center, 2.f * extent) - extent;
        const V delta = position - eye;
        const float d2 = glm::dot(delta, delta);
        if (d2 < .25f || d2 > radius * radius) continue;
        const auto clip = frame.viewProjection * glm::vec4(position, 1);
        if (std::max(std::abs(clip.x), std::abs(clip.y)) > clip.w + 1.f) continue;

        const float distance = std::sqrt(d2);
        const float width = size * (snow ? .014f : hail ? .010f : .0026f + .00115f * distance);
        const V axis = motion * (.5f * batch.exposure * size);
        // A streak may cross a wall even if its centre is outside. Enclose
        // every corner of the transformed primitive in the rejection radius.
        const float reach = glm::length(axis) + 2.f * width;
        if (std::ranges::any_of(nearby, [&](const Shelter *s) {
                const auto local = s->toLocal * (glm::vec2(position) - s->center);
                return position.z <= s->roof + reach && glm::all(glm::lessThanEqual(glm::abs(local), s->half + reach));
            })) continue;

        const auto ray = delta / distance;
        auto model = ribbonAt(position, axis, ray, width);
        // Extend projected motion by the particle diameter, preserving the
        // body of a flake or ice pellet moving straight toward the observer.
        model[1] += glm::vec4(width * glm::cross(glm::vec3(model[0]) / width, ray), 0);
        if (hail) {
            // Orient the facets independently about the fall axis.
            const V a(model[0]), b=width*V(model[2]);
            model[0] = glm::vec4(a*std::cos(phase)+b*std::sin(phase),0);
            model[2] = glm::vec4(b*std::cos(phase)-a*std::sin(phase),0);
        }
        particles.push_back(model);
    }
    const float day = glm::smoothstep(-.12f, .25f, frame.light.direction.z);
    const float light = .15f + .85f * day + .65f * frame.atmosphere.fogLightning.z;
    const V tint = sand ? V(.68f, .39f, .135f) : hail ? V(.92f, 1.13f, 1.31f)
                 : snow ? V(.95f, 1.11f, 1.3f) : V(.47f, .58f, .71f);
    submit(frame, std::move(particles), light * tint, batch.opacity, hail);
    return flash;
}
} // namespace omg::settlement::walkable
