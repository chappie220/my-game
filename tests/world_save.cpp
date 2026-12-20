#include "engine/persistence/world_save.hpp"

#include "save_link.hpp"
#include <cstdlib>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace {
using namespace omg;
using namespace omg::planet;
namespace fs = std::filesystem;

void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

void rejects(auto action) {
    try {
        action();
    } catch (const std::runtime_error &) {
        return;
    } catch (const std::logic_error &) {
        return;
    }
    throw std::runtime_error("accepted invalid world state");
}

std::string bytes(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    check(bool(in), "missing world generation");
    return {std::istreambuf_iterator<char>(in), {}};
}

void replace(const fs::path &path, const std::string &data) {
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << data;
    out.close();
}

std::string signedPayload(std::string payload) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : payload)
        hash = (hash ^ c) * 1099511628211ULL;
    return payload + std::to_string(hash) + "\n";
}

void equal(const WorldSave &a, const WorldSave &b) {
    const auto &x = a.expedition, &y = b.expedition;
    check(x.revision == y.revision && x.up == y.up && x.heading == y.heading &&
          x.altitude == y.altitude && x.visits == y.visits && a.hour == b.hour && a.pitch == b.pitch &&
          a.sourceChecksum == b.sourceChecksum, "expedition or time changed");
    check(a.profile == b.profile && a.quests == b.quests && a.thirdPerson == b.thirdPerson &&
          a.grounded == b.grounded && bool(a.district) == bool(b.district), "player or mode changed");
    check(bool(a.weather) == bool(b.weather), "weather presence changed");
    if (a.weather) {
        const auto &m = *a.weather, &n = *b.weather;
        const auto snapshot = [](const env::WeatherSnapshot &w) {
            return std::tie(w.kind, w.cloudCover, w.cloudThickness, w.darkness, w.cirrusCover,
                            w.convection, w.rainRate, w.snowRate, w.hailRate, w.lightningRate,
                            w.visibility, w.fogDensity, w.fogHeight, w.dust, w.turbidity,
                            w.wetness, w.snowCover, w.frostCover, w.hailCover, w.glazeCover,
                            w.wind, w.temperature, w.surfaceTemperature, w.humidity, w.pressure,
                            w.aurora, w.lightPollution);
        };
        check(snapshot(m.current) == snapshot(n.current) && snapshot(m.target) == snapshot(n.target) &&
              m.transport.cycles == n.transport.cycles && m.transport.windTravel == n.transport.windTravel &&
              m.trend == n.trend && m.elapsedSeconds == n.elapsedSeconds, "weather changed");
    }
    if (!a.district)
        return;
    const auto &p = *a.district, &q = *b.district;
    check(p.place == q.place && p.layout == q.layout && p.surveyUp == q.surveyUp && p.feet == q.feet &&
          p.facing == q.facing && p.carThird == q.carThird && p.driving == q.driving, "street pose changed");
    auto fields = [](const vehicles::Vehicle &v) {
        return std::tie(v.model, v.x, v.y, v.z, v.yaw, v.speed, v.steer, v.pitch, v.roll);
    };
    for (unsigned i = 0; i < p.cars.size(); ++i)
        check(fields(p.cars[i]) == fields(q.cars[i]), "vehicle changed");
    check(p.building == q.building && p.floor == q.floor && p.windows == q.windows &&
          p.doors == q.doors && p.deadbolt == q.deadbolt && p.air == q.air && p.rooms == q.rooms,
          "interior changed");
}
} // namespace

int main() {
    auto pattern = (fs::temp_directory_path() / "omg-world-XXXXXX").string();
#ifdef _WIN32
    check(!_mktemp_s(pattern.data(),pattern.size()+1) && fs::create_directory(pattern),"temp directory failed");
#else
    check(mkdtemp(pattern.data()), "mkdtemp failed");
#endif
    struct Cleanup {
        fs::path path;
        ~Cleanup() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    } directory{pattern};
    const auto path = directory.path / "world";
    const fs::path prev = path.string() + ".prev";
    Definition def;
    check(!loadWorld(path, def), "empty slot loaded a world");
    WorldSave s;
    auto commit = [&] {
        const auto revision = s.expedition.revision;
        saveWorld(path, def, s);
        const auto read = loadWorld(path, def).value();
        check(!read.recovered && !s.recovered && read.expedition.revision == revision + 1, "bad commit");
        equal(s, read);
    };

    // Flight, street, live vehicle, core interior and surveyed multi-room interior.
    s.expedition.up = glm::normalize(glm::dvec3(.245, .37, -.893));
    s.expedition.heading = -1.023456789123456;
    s.expedition.altitude = 1.e7;
    s.expedition.visits = {{{0, 19, 250, 8}, 1}, {{3, 24, 9000, 1}, 17}};
    s.pitch = .3745123798654;
    s.hour = 21.123456789012345;
    s.profile = character::randomize(123);
    s.quests = {2, {1, 2, 3}};
    s.thirdPerson = true;
    commit();
    const auto flight = bytes(path);
    check(flight.starts_with("OMG-WORLD-3 ") && !fs::exists(prev), "invalid initial generation");

    // Strip the v2 optional-weather flag, then sign the v1 payload independently.
    auto v2 = flight.substr(0, flight.rfind("planet\n"));
    v2.replace(0,12,"OMG-WORLD-2 ");
    const auto old2=directory.path/"old2";
    replace(old2,signedPayload(v2));
    auto second=loadWorld(old2,def).value();
    check(!second.industrial && second.quests==s.quests,"invalid v2 migration");
    saveWorld(old2,def,second);
    check(bytes(old2).starts_with("OMG-WORLD-3 ") && bytes(old2.string()+".prev")==signedPayload(v2),"v2 backup");
    auto legacy = v2.substr(0,v2.size()-2);
    legacy.replace(0, 12, "OMG-WORLD-1 ");
    const auto old = directory.path / "old";
    replace(old, signedPayload(legacy));
    auto migrated = loadWorld(old, def).value();
    check(!migrated.weather && bytes(old) == signedPayload(legacy), "migration modified the original");
    saveWorld(old, def, migrated);
    check(bytes(old).starts_with("OMG-WORLD-3 ") && bytes(old.string() + ".prev") == signedPayload(legacy),
          "migration lost backup");
    replace(old, "damaged");
    check(loadWorld(old, def)->recovered, "legacy recovery failed");

    env::Cell cell;
    cell.up = s.expedition.up;
    env::WeatherEvolution weather(env::weatherPreset(env::WeatherKind::freezingRain, cell));
    weather.step(env::weatherPreset(env::WeatherKind::clear, cell), 3.25, 240.);
    s.weather = weather.state();
    s.grounded = true;
    s.expedition.altitude = 1.75;
    auto &d = s.district.emplace();
    d.place = 9384756;
    d.layout = 4689301;
    d.surveyUp = s.expedition.up;
    d.feet = {2.739831237548023, -4.15, -.057};
    d.facing = glm::normalize(glm::dvec3(1., -.15, .074));
    d.cars = {{{vehicles::Model::electric, -31, -2.95f, -.057f}, {vehicles::Model::trail, 12, 3, -.057f}}};
    commit();
    auto weatherBytes=bytes(path);
    auto weatherV2=weatherBytes.substr(0,weatherBytes.rfind("planet\n"));
    weatherV2.replace(0, 12, "OMG-WORLD-2 ");
    const auto weatherFile=directory.path/"old-weather";
    replace(weatherFile,signedPayload(weatherV2));
    auto withWeather=loadWorld(weatherFile,def).value();
    check(withWeather.district && withWeather.weather &&
          withWeather.weather->elapsedSeconds==s.weather->elapsedSeconds &&
          withWeather.district->place==d.place,"v2 weather or district lost");
    check(bytes(prev) == flight, "backup does not match previous generation");
    d.cars[1] = {vehicles::Model::trail, 162.85f, -21.73f, 1.8f, .9f, 6.01f, .2f, -.1f, .01f};
    d.driving = 1;
    d.carThird = false;
    commit();
    d.driving.reset();
    d.cars[1].speed = 0;
    d.building = 2333;
    d.floor = 3;
    d.doors = {{.42, .5, false}, {0, 0, true}};
    d.air = env::room(89., {.kelvin = 298.25, .humidity = .8});
    d.air->occupants = 1;
    d.air->glazing = 2.15;
    d.air->leakage = .018;
    d.air->tracer = 1;
    env::indoorStep({&*d.air, 1}, {}, {.solar = 200}, 120.);
    commit();
    auto core = s;
    d.building = 101;
    d.floor = 1;
    d.rooms = {*d.air, env::room(43.)};
    d.air.reset();
    d.windows = {0., 1.};
    d.doors = {{0, 0, false}, {.923, 1, false}};
    d.deadbolt = .271;
    commit();
    const auto stale = s;
    const auto primary = bytes(path), backup = bytes(prev);
    auto other = def;
    ++other.seed;
    rejects([&] { loadWorld(path, other); });
    rejects([&] { saveWorld(path, other, s); });
    rejects([&] { saveWorld(path, def, core); });
    replace(path, "OMG-WORLD-4 future\n");
    rejects([&] { loadWorld(path, def); });
    rejects([&] { saveWorld(path, def, s); });
    check(bytes(prev) == backup, "incompatible save rotated backup");

    for (auto damage : {std::string(), primary.substr(0, 4), primary.substr(0, primary.size() / 2),
                        primary + "garbage", primary}) {
        if (damage == primary)
            damage[damage.size() / 2] ^= 1;
        replace(path, damage);
        auto recovered = loadWorld(path, def).value();
        check(recovered.recovered, "damaged primary did not roll back");
        equal(core, recovered);
    }
    s = loadWorld(path, def).value();
    s.hour += .25;
    commit();
    check(bytes(prev) == backup, "rollback overwrote intact backup");
    // Recovery has reused a revision number. The earlier writer is still stale.
    auto lost = stale;
    rejects([&] { saveWorld(path, def, lost); });

    const auto intact = bytes(path);
    replace(prev, primary); // Same revision as the new primary, different content.
    rejects([&] { saveWorld(path, def, s); });
    replace(prev, "unrelated file");
    rejects([&] { saveWorld(path, def, s); });
    check(bytes(prev) == "unrelated file", "overwrote unrelated backup");
    replace(prev, intact); // Crash between the two renames.
    equal(s, loadWorld(path, def).value());
    replace(prev, backup);
    auto invalid = [&](auto modify) {
        auto candidate = s;
        modify(candidate);
        rejects([&] { saveWorld(path, def, candidate); });
        check(bytes(path) == intact && bytes(prev) == backup, "invalid save changed a generation");
    };
    invalid([](auto &v) { v.weather->current.wetness = 1.1; });
    invalid([](auto &v) { v.weather->current.snowCover = -.01; });
    invalid([](auto &v) { v.weather->target.pressure = std::numeric_limits<double>::infinity(); });
    invalid([](auto &v) { v.weather->current.wind.y = std::numeric_limits<double>::quiet_NaN(); });
    invalid([](auto &v) { v.profile.values[0] = 500; });
    invalid([](auto &v) { v.quests.steps[1] = 3; });
    invalid([](auto &v) { v.expedition.up = {}; });
    invalid([](auto &v) { v.district->driving = 2; });
    invalid([](auto &v) { v.district->air->co2 = -1.; });
    invalid([](auto &v) { v.district->doors[1].progress = .5; });
    invalid([](auto &v) { v.district->cars[0].speed = std::numeric_limits<float>::quiet_NaN(); });
    invalid([](auto &v) { v.expedition.visits.begin()->second = 0; });

    // A valid checksum must not make malformed input trustworthy.
    auto payload = intact.substr(0, intact.rfind('\n', intact.size() - 2) + 1);
    auto damaged = payload;
    damaged.replace(damaged.rfind(' ', damaged.size() - 2) + 1, 1, "2");
    replace(path, signedPayload(damaged));
    rejects([&] { loadWorld(path, def); });
    payload.replace(payload.find('\n') + 1, 1, "-1");
    replace(path, signedPayload(payload));
    rejects([&] { loadWorld(path, def); });
    replace(path, "bad");
    replace(prev, "bad");
    rejects([&] { loadWorld(path, def); });
    const auto link = directory.path / "link";
    makeLink(path, link);
    rejects([&] { saveWorld(link, def, s); });
}
