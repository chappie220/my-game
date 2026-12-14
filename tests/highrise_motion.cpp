#include "game/highrise/motion.hpp"
#include "tests/highrise_validation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
using namespace omg::highrise;
using Intent = omg::city::home::Intent;
constexpr double dt = 1. / 60;
void check(bool ok, const char *msg) {
    if (!ok) throw std::runtime_error(msg);
}
void tick(Motion &m, Intent in = {}, int count = 1) {
    while (count-- > 0) {
        m.step(in, dt);
        check(m.standing(), "support lost or body intersected solid");
    }
}
void use(Motion &m) {
    Intent in;
    in.use = true;
    tick(m, in);
    tick(m, {}, 60);
}

void interactions(const Scene &s) {
    // The closed glazing and moving double panels use the same collision
    // representation as the actual visible leaves.
    Motion m(s);
    Intent walk;
    walk.move.y = 1.;
    walk.run = true;
    tick(m, walk, 60);
    check(m.feet().y < s.entry.y - .25 && !m.open(0), "walked through closed glass doors");
    use(m);
    check(m.open(0) == 1. && std::abs(std::cos(m.leaf(0).yaw)) < 1e-7 &&
          std::abs(std::cos(m.leaf(0, true).yaw)) < 1e-7 &&
          m.hingeSign(0) == -m.hingeSign(0, true), "entrance is not double hinged");
    tick(m, walk, 5);
    use(m);
    tick(m, {}, 60);
    check(m.stats().blockedClosures == 1 && m.open(0) == 1., "door closed on occupant");

    Motion lift(s);
    check(lift.travel("elevator") && lift.stats().rides == 1 && lift.floor() == 1,
          "lift failed to transport to a real landing");
    Intent ride;
    ride.use = true;
    ride.run = true;
    tick(lift, ride);
    check(lift.floor() == 0 && lift.stats().rides == 2, "lift previous floor");
    ride.run = false;
    for (int i = 1; i <= s.floors; ++i) {
        const auto button = s.cores.at(lift.floor()).lifts[1];
        lift.lookAt({button.x + .82, button.y - .046, button.z + 1.15});
        tick(lift, ride);
        check(lift.floor() == i % s.floors, "elevator skipped a floor");
    }
    auto blocked = s;
    const auto high = s.cores.at(1).lifts[1];
    blocked.shell.push_back({{high.x, high.y - 1.08, high.z + .65},
                             {.25, .25, .65}, 0., "block", true});
    Motion reject(blocked);
    check(!reject.travel("elevator") && !reject.stats().rides && reject.floor() == 0,
          "lift ignored occupied landing");
    auto sealed = s;
    const auto stair = s.cores.at(1).stair;
    sealed.shell.push_back({{stair.x, stair.y, stair.z - .10}, {1.2, 1.6, .10}, 0.,
                            "floor", true, true});
    Motion denied(sealed);
    check(!denied.travel("all") && denied.stats().climbed < 18,
          "sealed stair shaft remained passable");

    if (s.mode != Mode::Apartment) return;
    Motion flat(s);
    check(flat.travel("apartment"), "flat not reached");
    const auto found = std::ranges::find_if(s.units, [&](auto &u) {
        return u.level == flat.floor() && flat.open(u.portal) == 1.;
    });
    check(found != s.units.end(), "missing opened unit");
    const auto i = found->portal;
    const auto &p = s.portals.at(i);
    flat.lookAt({p.center.x, p.center.y, p.center.z + 1.60});
    // Step back far enough to clear the door swing, then approach the viewer.
    walk.run = false;
    walk.move.y = -1.;
    tick(flat, walk, 18);
    use(flat);
    check(flat.open(i) == 0., "apartment cannot latch");
    walk.move.y = 1.;
    tick(flat, walk, 19);
    Intent bolt;
    bolt.bolt = true;
    tick(flat, bolt);
    use(flat);
    check(flat.locked(i) && flat.open(i) == 0., "E defeated the interior bolt");
    for (const auto &u : s.units)
        if (u.portal != i) check(!flat.locked(u.portal), "bolt affected another apartment");
    Intent peek;
    peek.lookThrough = peek.use = true;
    peek.move.y = 1.;
    auto start = flat.feet();
    tick(flat, peek, 15);
    check(flat.peeking() && flat.feet().y == start.y && flat.feet().x == start.x &&
          (flat.eye().y - p.center.y) * p.inward.y < 0. &&
          flat.facing().y * p.inward.y < -.99, "invalid apartment peephole");
    tick(flat);
    tick(flat, bolt);
    check(!flat.locked(i) && !flat.peeking(), "bolt or viewer stuck");
}

void routes(const Scene &s) {
    validate(s);
    Motion m(s);
    auto last = m.feet();
    std::array<bool, 6> landing{};
    double minHead = std::numeric_limits<double>::infinity();
    check(last.y < s.entry.y && m.standing(), "did not start on the street");
    const auto ok = m.travel("all", [&](const Motion &player) {
        auto p = player.feet();
        check(player.standing(), "invalid player support or collision");
        check(std::hypot(p.x - last.x, p.y - last.y) <= 1.82 * dt + 1e-6 &&
              std::abs(p.z - last.z) < .215, "jump or teleport");
        last = p;
        auto floor = player.floor();
        if (std::abs(p.z - altitude(floor) - .5 * height(floor)) < 1e-7)
            landing.at(floor) = true;
        minHead = std::min(minHead, player.headroom());
    });
    auto t = m.stats();
    std::cout << "seed=" << s.seed << " floors=" << s.floors
              << " mode=" << (s.mode == Mode::Apartment ? "apartment" : "office")
              << " units=" << t.visited << "/" << s.units.size()
              << " ticks=" << t.ticks << " up=" << t.climbed << " down=" << t.descended
              << " doors=" << t.opened << " minHead=" << minHead << " maxRise=" << t.maxRise
              << " walked=" << t.pathLength << " props=" << s.props.size()
              << " xyz=" << last.x << "," << last.y << "," << last.z
              << " solid_shell_overlap=0 solid_prop_overlap=0 solid_prop_shell_overlap=0 core_delta=0"
              << " calls=" << s.callsA << "," << s.callsB << "," << s.callsCommercial
              << std::endl;
    check(ok && !t.rides && t.visited == s.units.size() && m.floor() == 0 && last.y < s.entry.y,
          "failed street -> stairs -> all units -> street");
    for (int i = 0; i < s.floors - 1; ++i) check(landing.at(i), "skipped intermediate landing");
    const auto count = unsigned(18 * (s.floors - 1));
    check(t.climbed == count && t.descended == count && minHead >= 2.05,
          "missed riser or insufficient clearance");
    for (const auto &u : s.units) check(m.open(u.portal) == 1., "missed unit door");
}
} // namespace

int main(int argc, char **argv) try {
    if (argc < 2 || argc > 6)
        throw std::invalid_argument("assets [seedCount=1] [firstSeed=4] [both|apartment|office] [floors]");
    const auto count = argc > 2 ? std::stoul(argv[2]) : 1ul;
    const auto first = argc > 3 ? std::stoull(argv[3]) : 4ull;
    const std::string_view filter = argc > 4 ? argv[4] : "both";
    const auto fixed = argc > 5 ? std::stoi(argv[5]) : 0;
    check(count && (filter == "both" || filter == "apartment" || filter == "office"),
          "empty test suite or invalid mode");
    unsigned passed = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto seed = first + i;
        for (Mode mode : {Mode::Apartment, Mode::Office}) {
            if ((filter == "office" && mode == Mode::Apartment) ||
                (filter == "apartment" && mode == Mode::Office)) continue;
            auto s = generate(mode, fixed ? fixed : 4 + int(seed % 3), seed, argv[1]);
            routes(s);
            if (seed == 4) interactions(s);
            ++passed;
        }
    }
    std::cout << "PASS buildings=" << passed << " seed_start=" << first
              << " seeds=" << count << " mode=" << filter << '\n';
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
