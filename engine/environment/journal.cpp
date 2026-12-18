#include "engine/environment/world.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#ifdef _WIN32
#include "engine/persistence/windows_files.hpp"
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/file.h>
#endif

namespace omg::env {
namespace {
#ifdef _WIN32
using File = winfile::Journal;
#else
struct File {
    int fd;
    File(const std::filesystem::path &p, bool write)
        : fd(open(p.c_str(), (write ? O_RDWR | O_CREAT | O_APPEND : O_RDONLY) | O_CLOEXEC | O_NOFOLLOW,
                  0600)) {
        if (fd < 0)
            throw std::runtime_error("cannot open environment log");
        if (flock(fd, write ? LOCK_EX : LOCK_SH)) {
            close(fd);
            throw std::runtime_error("cannot lock environment log");
        }
    }
    ~File() { close(fd); }
};
#endif
struct Log {
    uint64_t hash = 14695981039346656037ull, hour{};
    size_t end{};
    double fraction{};
    std::string config;
    std::vector<Event> events;
};
uint64_t digest(uint64_t h, std::string_view s) {
    for (unsigned char c : s)
        h = (h ^ c) * 1099511628211ull;
    return h;
}
void require(bool ok) {
    if (!ok)
        throw std::runtime_error("invalid or stale environment log");
}
constexpr size_t limit = 16 * 1024 * 1024;
Log readLog(const File &file) {
    Log log;
#ifdef _WIN32
    auto data = file.read(limit);
    auto size = data.size();
#else
    int fd = file.fd;
    auto size = lseek(fd, 0, SEEK_END);
    require(size >= 0 && size <= static_cast<off_t>(limit));
    std::string data(size, ' ');
    require(pread(fd, data.data(), size, 0) == size);
#endif
    for (;;) {
        auto end = data.find('\n', log.end);
        if (end == std::string::npos)
            break; // A torn append is not a committed record.
        auto line = data.substr(log.end, end - log.end);
        auto split = line.rfind(' ');
        require(split != std::string::npos);
        std::istringstream in(line);
        in.imbue(std::locale::classic());
        std::string config;
        uint64_t hour, checksum;
        double fraction;
        size_t count;
        require(bool(in >> config >> hour >> fraction >> count));
        require(hour <= 1000000 && fraction >= 0 && fraction < 1 && count <= 65536 - log.events.size());
        require(hour > log.hour || (hour == log.hour && fraction >= log.fraction));
        if (!log.end)
            log.config = config;
        require(config == log.config);
        for (size_t i = 0; i < count; ++i) {
            Event e{};
            require(bool(in >> e.hour >> e.building >> e.occupants >> e.window));
            require(e.hour >= log.hour && e.hour <= hour);
            log.hour = e.hour;
            log.events.push_back(e);
        }
        log.hash = digest(log.hash, line.substr(0, split));
        require(bool(in >> checksum) && checksum == log.hash && (in >> std::ws).eof());
        log.hour = hour;
        log.fraction = fraction;
        log.end = end + 1;
    }
    require(!size || log.end);
    return log;
}
std::string key(planet::Definition d, unsigned level, unsigned buildings, const Orbit &o) {
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << "ENV1/" << d.key() << '/' << level << '/' << buildings << '/' << std::setprecision(17)
      << o.rotationHours << '/' << o.yearDays << '/' << o.tilt << '/' << o.flux;
    return s.str();
}
} // namespace
void World::save(const std::filesystem::path &p) const {
    File file(p, true);
    auto log = readLog(file);
    auto config = key(def_, level_, buildings_.size(), orbit_);
    require(!log.end || log.config == config);
    require(hour_ <= 1000000 && events_.size() <= 65536 && events_.size() >= log.events.size() &&
            std::equal(log.events.begin(), log.events.end(), events_.begin()));
    require(hour_ > log.hour || (hour_ == log.hour && fraction_ >= log.fraction));
    if (log.end && log.hour == hour_ && log.fraction == fraction_ && events_.size() == log.events.size())
        return;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << config << ' ' << hour_ << ' ' << std::setprecision(17) << fraction_ << ' '
        << events_.size() - log.events.size();
    for (size_t i = log.events.size(); i < events_.size(); ++i) {
        auto e = events_[i];
        require(e.hour >= log.hour);
        out << ' ' << e.hour << ' ' << e.building << ' ' << e.occupants << ' ' << e.window;
    }
    auto data = out.str();
    data += " " + std::to_string(digest(log.hash, data)) + "\n";
    require(log.end + data.size() <= limit);
#ifdef _WIN32
    file.append(log.end, data);
#else
    require(!ftruncate(file.fd, log.end) &&
            write(file.fd, data.data(), data.size()) == static_cast<ssize_t>(data.size()) &&
            !fsync(file.fd));
    auto parent = p.has_parent_path() ? p.parent_path() : std::filesystem::path(".");
    int dir = open(parent.c_str(), O_DIRECTORY | O_RDONLY);
    require(dir >= 0);
    int rc = fsync(dir);
    close(dir);
    require(rc == 0);
#endif
}
World World::restore(const std::filesystem::path &p, planet::Definition def) {
    File file(p, false);
    auto log = readLog(file);
    require(log.end);
    auto input = log.config;
    std::replace(input.begin(), input.end(), '/', ' ');
    std::istringstream in(input);
    in.imbue(std::locale::classic());
    std::string version, identity;
    Orbit orbit;
    unsigned level, buildings;
    require(bool(in >> version >> identity >> level >> buildings >> orbit.rotationHours >> orbit.yearDays >>
                 orbit.tilt >> orbit.flux));
    require(log.config == key(def, level, buildings, orbit));
    World world(def, level, buildings, orbit);
    for (auto e : log.events) {
        world.advance(e.hour - world.hour_);
        world.occupy(e.building, e.occupants, e.window);
    }
    world.advance(log.hour - world.hour_);
    world.fraction_ = log.fraction;
    return world;
}
} // namespace omg::env
