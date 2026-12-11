#include "engine/environment/world.hpp"
#include "engine/environment/paths.hpp"
#include <charconv>
#include <iostream>
using namespace omg;
unsigned number(std::string_view s) {
    unsigned n{};
    auto [p, e] = std::from_chars(s.begin(), s.end(), n);
    if (e != std::errc{} || p != s.end())
        throw std::invalid_argument("expected unsigned integer");
    return n;
}
int main(int argc, char **argv) try {
    if (argc < 3 || argc > 6)
        throw std::invalid_argument("usage: omg_environment HOURS OUT.csv [LEVEL [BUILDINGS [LOG]]]");
    unsigned hours = number(argv[1]), level = argc >= 4 ? number(argv[3]) : 3,
             count = argc >= 5 ? number(argv[4]) : 1;
    std::filesystem::path path = argc == 6 ? argv[5] : "";
    env::distinctOutputs({path, argv[2]});
    auto w = !path.empty() && std::filesystem::exists(path) ? env::World::restore(path, {})
                                                            : env::World({}, level, count);
    if (w.grid()[0].tile.level != level || w.buildings().size() != count)
        throw std::invalid_argument("log configuration mismatch");
    TaskSystem workers(1);
    env::Costs cost;
    auto task = workers.submit([&] { w.advance(hours, &cost); });
    task.get();
    w.report(argv[2]);
    if (!path.empty())
        w.save(path);
    auto b = w.budget();
    std::cout << "hours=" << w.time() << " cells=" << w.grid().size() << " state_bytes=" << w.bytes()
              << " worker_ms=" << task.executionTime().count() / 1e6 << " weather_ms=" << cost.weatherMs
              << " water_ms=" << cost.waterMs << " vegetation_ms=" << cost.ecologyMs
              << " indoor_ms=" << cost.indoorMs << " ocean_evap_kg=" << b.oceanEvap
              << " rain_to_ocean_kg=" << b.oceanRain << " discharge_kg=" << b.discharge
              << " residual_kg=" << w.residual() << '\n';
    return 0;
} catch (std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
