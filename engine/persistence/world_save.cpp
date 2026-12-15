#include "engine/persistence/world_save.hpp"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace omg::planet {
namespace {
using Path = std::filesystem::path;
using Id = std::uint64_t;
constexpr std::string_view magic = "OMG-WORLD-1 ";
constexpr std::size_t byteLimit = 16 * 1024 * 1024;
constexpr unsigned visitLimit = 65536, roomLimit = 4096, openingLimit = 65536;

void require(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

Id checksum(std::string_view bytes) {
    Id h = 14695981039346656037ULL;
    for (unsigned char c : bytes)
        h = (h ^ c) * 1099511628211ULL;
    return h;
}

void validate(WorldSave &s) {
    const auto unit = [](glm::dvec3 v) { return std::abs(glm::length(v) - 1.) < 1.e-7; };
    const auto &e = s.expedition;
    require(unit(e.up) && std::isfinite(e.heading) && e.altitude >= 1.75 && e.altitude <= 3.e7 &&
            std::abs(s.pitch) <= 1.2 && s.hour >= 0 && s.hour <= 1.e6 &&
            (!s.grounded || (s.district && e.altitude == 1.75)), "invalid world pose, mode or time");
    for (const auto &[tile, count] : e.visits) {
        tile.validate();
        require(count != 0, "empty world visit");
    }
    require(character::valid(s.profile) && quests::QuestManager{}.restore(s.quests),
            "invalid world character or quest state");
    if (!s.district)
        return;

    auto &d = *s.district;
    require(d.place && d.layout && unit(d.surveyUp) && glm::length(d.feet) < 1.e7 &&
            unit(d.facing) && std::abs(d.facing.z) < 1., "invalid district identity or pose");
    require(!d.driving || (*d.driving < d.cars.size() && !d.building), "invalid driver");
    for (const auto &car : d.cars)
        require(std::abs(car.x) < 1.e7f && std::abs(car.y) < 1.e7f && std::abs(car.z) < 1.e7f &&
                std::abs(car.yaw) <= std::numbers::pi_v<float> && car.speed >= -4.f &&
                car.speed <= vehicles::spec(car.model).top && std::abs(car.steer) <= .55f &&
                std::abs(car.pitch) <= std::atan(.55f) && std::abs(car.roll) <= std::atan(.42f),
                "invalid world vehicle");
    require(d.building ? *d.building && d.floor < 65536 :
            !d.floor && !d.air && d.rooms.empty() && d.doors.empty() && d.windows.empty(),
            "invalid active building");
    require(!d.air || d.rooms.empty(), "conflicting indoor air states");
    if (d.air)
        env::indoorStep({&*d.air, 1}, {}, {}, 0);
    if (!d.rooms.empty())
        env::indoorStep(d.rooms, {}, {}, 0);
    for (const auto &door : d.doors)
        require(door.progress >= 0 && door.progress <= 1 && door.target >= 0 && door.target <= 1 &&
                (!door.locked || (!door.progress && !door.target)), "invalid world door");
    require(d.deadbolt == 0 || (d.deadbolt > 0 && d.deadbolt <= 1 && !d.doors.empty() &&
            !d.doors.front().progress && !d.doors.front().target), "invalid entrance bolt");
    for (const auto window : d.windows)
        require(window == 0 || window == 1, "invalid world window");
}

// Decimal round-trip fields, independent of locale, native padding and byte order.
// Require every field to end at a delimiter, including the checksum.
struct Writer {
    std::string data;

    void put(auto value) {
        char buffer[64];
        auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
        require(result.ec == std::errc{}, "world field overflow");
        data.append(buffer, result.ptr);
        data.push_back(' ');
    }
    void put(bool flag) { put(unsigned(flag)); }
    void row(auto... values) {
        (put(values), ...);
        data.back() = '\n';
    }
};

struct Reader {
    std::string_view data;

    void get(auto &value) {
        auto [end, ec] = std::from_chars(data.data(), data.data() + data.size(), value);
        require(ec == std::errc{} && end != data.data() + data.size() &&
                (*end == ' ' || *end == '\n'), "invalid world field");
        data.remove_prefix(std::size_t(end - data.data()) + 1);
    }
    void get(bool &flag) {
        unsigned n;
        get(n);
        require(n <= 1, "invalid world flag");
        flag = n != 0;
    }
    void row(auto &...values) { (get(values), ...); }
    unsigned count(unsigned limit) {
        unsigned n;
        get(n);
        require(n <= limit, "invalid world record count");
        return n;
    }
};

void airRow(auto &io, auto &r) {
    io.row(r.volume, r.kelvin, r.o2, r.co2, r.vapor, r.inert, r.condensate, r.tracer, r.leakage,
           r.window, r.ventilation, r.conductance, r.glazing, r.equipment, r.capacity, r.emission,
           r.filter, r.occupants);
}

void poseRows(auto &io, auto &d) {
    io.row(d.place, d.layout, d.surveyUp.x, d.surveyUp.y, d.surveyUp.z);
    io.row(d.feet.x, d.feet.y, d.feet.z, d.facing.x, d.facing.y, d.facing.z, d.carThird);
    for (auto &v : d.cars)
        io.row(v.x, v.y, v.z, v.yaw, v.speed, v.steer, v.pitch, v.roll);
}

std::string encode(const WorldSave &s, const std::string &prefix, Id &digest) {
    Writer w{prefix};
    const auto &e = s.expedition;
    w.row(e.revision + 1, e.up.x, e.up.y, e.up.z, e.heading, e.altitude, s.hour, s.pitch,
          s.grounded, s.thirdPerson);
    for (auto slider : s.profile.values)
        w.put(slider);
    w.row(s.quests.active, s.quests.steps[0], s.quests.steps[1], s.quests.steps[2]);
    require(e.visits.size() <= visitLimit, "too many world visits");
    w.row(e.visits.size());
    for (const auto &[t, count] : e.visits)
        w.row(t.face, t.level, t.x, t.y, count);
    w.row(s.district.has_value());
    if (s.district) {
        const auto &d = *s.district;
        // Model order is fixed by the two parking bays in this generator.
        require(d.cars[0].model == vehicles::Model::electric && d.cars[1].model == vehicles::Model::trail,
                "world vehicle layout changed");
        poseRows(w, d);
        w.row(d.driving.has_value(), d.building.has_value());
        if (d.driving)
            w.row(*d.driving);
        if (d.building) {
            w.row(*d.building, d.floor, d.air.has_value(), d.deadbolt);
            if (d.air)
                airRow(w, *d.air);
            require(d.rooms.size() <= roomLimit && d.doors.size() <= openingLimit &&
                    d.windows.size() <= openingLimit, "invalid building record count");
            w.row(d.rooms.size(), d.doors.size(), d.windows.size());
            for (const auto &room : d.rooms)
                airRow(w, room);
            for (const auto &door : d.doors)
                w.row(door.progress, door.target, door.locked);
            for (auto window : d.windows)
                w.row(window);
        }
    }
    digest = checksum(w.data);
    w.row(digest);
    require(w.data.size() <= byteLimit, "world save too large");
    return std::move(w.data);
}

WorldSave decode(std::string_view payload, Id digest) {
    Reader r{payload};
    WorldSave s;
    s.sourceChecksum = digest;
    auto &e = s.expedition;
    r.row(e.revision, e.up.x, e.up.y, e.up.z, e.heading, e.altitude, s.hour, s.pitch,
          s.grounded, s.thirdPerson);
    require(e.revision != 0, "invalid world revision");
    for (auto &slider : s.profile.values)
        r.get(slider);
    r.row(s.quests.active, s.quests.steps[0], s.quests.steps[1], s.quests.steps[2]);
    for (unsigned n = r.count(visitLimit); n; --n) {
        Tile tile;
        Id count;
        r.row(tile.face, tile.level, tile.x, tile.y, count);
        require(e.visits.emplace(tile, count).second, "duplicate world visit");
    }
    bool district;
    r.get(district);
    if (district) {
        auto &d = s.district.emplace();
        d.cars[1].model = vehicles::Model::trail;
        poseRows(r, d);
        bool driving, building;
        r.row(driving, building);
        if (driving)
            r.get(d.driving.emplace());
        if (building) {
            bool air;
            r.row(d.building.emplace(), d.floor, air, d.deadbolt);
            if (air)
                airRow(r, d.air.emplace());
            d.rooms.resize(r.count(roomLimit));
            d.doors.resize(r.count(openingLimit));
            d.windows.resize(r.count(openingLimit));
            for (auto &room : d.rooms)
                airRow(r, room);
            for (auto &door : d.doors)
                r.row(door.progress, door.target, door.locked);
            for (auto &window : d.windows)
                r.get(window);
        }
    }
    require(r.data.empty(), "trailing world data");
    validate(s);
    return s;
}

struct File {
    int fd;
    explicit File(int descriptor) : fd(descriptor) {}
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    ~File() {
        if (fd >= 0)
            close(fd);
    }
};

std::optional<std::string> readFile(const Path &path) {
    File file(open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW));
    if (file.fd < 0 && errno == ENOENT)
        return {};
    struct stat info{};
    require(file.fd >= 0 && !fstat(file.fd, &info) && S_ISREG(info.st_mode) &&
            info.st_size >= 0 && info.st_size <= off_t(byteLimit), "invalid world save file");
    std::string bytes(std::size_t(info.st_size), '\0');
    for (std::size_t pos = 0; pos < bytes.size();) {
        auto n = read(file.fd, bytes.data() + pos, bytes.size() - pos);
        if (n < 0 && errno == EINTR)
            continue;
        require(n > 0, "world save read failed");
        pos += std::size_t(n);
    }
    return bytes;
}

void publish(const Path &path, int parent, std::string_view bytes) {
    auto temporary = (path.parent_path() / ".omg-world-XXXXXX").string();
    File file(mkostemp(temporary.data(), O_CLOEXEC));
    require(file.fd >= 0, "cannot stage world save");
    try {
        while (!bytes.empty()) {
            auto n = write(file.fd, bytes.data(), bytes.size());
            if (n < 0 && errno == EINTR)
                continue;
            require(n > 0, "world save write failed");
            bytes.remove_prefix(std::size_t(n));
        }
        require(!fsync(file.fd), "world save sync failed");
        require(!close(std::exchange(file.fd, -1)), "world save close failed");
        require(!rename(temporary.c_str(), path.c_str()), "world save publication failed");
    } catch (...) {
        unlink(temporary.c_str());
        throw;
    }
    require(!fsync(parent), "world save durability uncertain, reload before saving");
}

// Only torn or checksum-corrupt data can roll back. Never hide an incompatible
// version, a different planet or an intact but invalid payload behind .prev.
std::optional<WorldSave> verify(std::string_view bytes, const std::string &prefix) {
    if (bytes.starts_with("OMG-WORLD-") && !magic.starts_with(bytes))
        require(bytes.starts_with(magic), "unsupported world save version");
    if (bytes.size() < 2 || !bytes.ends_with('\n'))
        return {};
    auto split = bytes.rfind('\n', bytes.size() - 2);
    if (split == std::string_view::npos)
        return {};
    auto body = bytes.substr(0, split + 1);
    auto digest = checksum(body);
    if (bytes.substr(split + 1) != std::to_string(digest) + "\n")
        return {};
    require(body.starts_with(prefix), "world save definition mismatch");
    return decode(body.substr(prefix.size()), digest);
}

struct Slot {
    File directory;
    Path previous;
    std::string prefix;
    std::optional<std::string> current;
    std::optional<WorldSave> latest;

    Slot(const Path &path, const Definition &def, int lock)
        : directory(open(path.has_parent_path() ? path.parent_path().c_str() : ".",
                         O_RDONLY | O_DIRECTORY | O_CLOEXEC)),
          previous(path.string() + ".prev"), prefix(std::string(magic) + def.key() + "\n") {
        require(path.has_filename() && path.native().find('\0') == std::string::npos, "invalid world path");
        // Lock a stable inode across both renames and the stale-generation check.
        require(directory.fd >= 0 && !flock(directory.fd, lock), "world save directory unavailable");
        current = readFile(path);
        if (current)
            latest = verify(*current, prefix);
        const auto backup = readFile(previous);
        if (backup) {
            auto valid = verify(*backup, prefix);
            if (valid && !latest) {
                latest = std::move(valid);
                latest->recovered = true;
            } else if (valid) {
                // A crash after publishing .prev can leave two identical generations.
                require(valid->expedition.revision < latest->expedition.revision ||
                        valid->sourceChecksum == latest->sourceChecksum, "conflicting world backup");
            } else {
                require(backup->starts_with(magic) || magic.starts_with(*backup),
                        "unrecognized file at world backup path");
            }
        }
        require(latest || (!current && !backup), "no intact world save");
    }
};
} // namespace

std::optional<WorldSave> loadWorld(const Path &path, const Definition &def) {
    return Slot(path, def, LOCK_SH).latest;
}

void saveWorld(const Path &path, const Definition &def, WorldSave &save) {
    Slot slot(path, def, LOCK_EX);
    auto &revision = save.expedition.revision;
    require(revision != UINT64_MAX && revision == (slot.latest ? slot.latest->expedition.revision : 0) &&
            save.sourceChecksum == (slot.latest ? slot.latest->sourceChecksum : 0), "stale world save");
    validate(save);
    Id digest;
    const auto bytes = encode(save, slot.prefix, digest);
    // After a rollback the old primary is corrupt. Keep the verified backup.
    if (slot.latest && !slot.latest->recovered)
        publish(slot.previous, slot.directory.fd, *slot.current);
    publish(path, slot.directory.fd, bytes);
    ++revision;
    save.sourceChecksum = digest;
    save.recovered = false;
}
} // namespace omg::planet
