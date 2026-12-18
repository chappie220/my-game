#include "engine/persistence/planet_state.hpp"
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#include "engine/persistence/windows_files.hpp"
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace omg::planet {
namespace {
namespace fs = std::filesystem;
constexpr size_t limit = 4 * 1024 * 1024;
uint64_t checksum(std::string_view payload) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char byte : payload)
        h = (h ^ byte) * 1099511628211ULL;
    return h;
}
fs::path slot(const fs::path &path, uint64_t revision) {
    auto file = path;
    file += (revision & 1) ? ".1" : ".0";
    return file;
}
void validate(const Expedition &s) {
    if (!(std::abs(glm::length(s.up) - 1.) < 1e-8 && std::isfinite(s.heading) && s.altitude >= 1.75 &&
          s.altitude <= 3e7) ||
        s.visits.size() > 65536)
        throw std::invalid_argument("invalid planet checkpoint");
    for (auto [tile, count] : s.visits) {
        tile.validate();
        if (!count)
            throw std::invalid_argument("invalid visit count");
    }
}
#ifdef _WIN32
void publish(const fs::path &path, const std::string &bytes) {
    winfile::publish(path, bytes);
}
#else
struct File {
    int fd;
    ~File() {
        if (fd >= 0)
            ::close(fd);
    }
};
void publish(const fs::path &path, const std::string &bytes) {
    auto dir = path.parent_path();
    if (dir.empty())
        dir = ".";
    File parent{::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
    if (parent.fd < 0)
        throw std::runtime_error("checkpoint directory unavailable");
    auto temp = path.string() + ".tmp-XXXXXX";
    File file{::mkstemp(temp.data())};
    if (file.fd < 0)
        throw std::runtime_error("cannot create checkpoint");
    try {
        size_t offset = 0;
        while (offset < bytes.size()) {
            auto n = ::write(file.fd, bytes.data() + offset, bytes.size() - offset);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                throw std::runtime_error("checkpoint write failed");
            offset += n;
        }
        if (::fsync(file.fd) != 0)
            throw std::runtime_error("checkpoint sync failed");
        fs::rename(temp, path);
    } catch (...) {
        ::unlink(temp.c_str());
        throw;
    }
    if (::fsync(parent.fd) != 0)
        throw std::runtime_error("checkpoint durability unknown; reopen slot");
}
#endif
} // namespace
std::optional<Expedition> restore(const fs::path &path, const Definition &def) {
    const auto key = def.key();
    std::optional<Expedition> latest;
    bool found = false;
    for (unsigned i = 0; i < 2; ++i) {
        auto p = slot(path, i);
        if (!fs::exists(p))
            continue;
        found = true;
        if (!fs::is_regular_file(p) || fs::file_size(p) > limit)
            continue;
        std::ifstream file(p, std::ios::binary);
        if (!file)
            throw std::runtime_error("cannot read checkpoint");
        uint64_t hash;
        if (!(file >> hash) || file.get() != '\n')
            continue;
        std::string body(std::istreambuf_iterator<char>{file}, {});
        if (checksum(body) != hash)
            continue;
        std::istringstream in(body);
        in.imbue(std::locale::classic());
        std::string format, identity;
        if (!(in >> format >> identity) || format != "OMG-P4-1" || identity != key)
            throw std::runtime_error("incompatible planet or checkpoint version");
        Expedition s;
        size_t n;
        if (!(in >> s.revision >> s.up.x >> s.up.y >> s.up.z >> s.heading >> s.altitude >> n) ||
            n > 65536 || !s.revision || s.revision % 2 != i)
            continue;
        for (size_t k = 0; k < n; ++k) {
            Tile t;
            uint64_t count;
            if (!(in >> t.face >> t.level >> t.x >> t.y >> count))
                break;
            s.visits.emplace(t, count);
        }
        if (s.visits.size() != n || !(in >> std::ws).eof())
            continue;
        validate(s);
        if (!latest || latest->revision < s.revision)
            latest = std::move(s);
    }
    if (found && !latest)
        throw std::runtime_error("no valid planet checkpoint");
    return latest;
}
void checkpoint(const fs::path &path, const Definition &def, Expedition &s) {
    validate(s);
    const auto prev = restore(path, def);
    if (s.revision == UINT64_MAX || (prev ? prev->revision : 0) != s.revision)
        throw std::runtime_error("stale planet checkpoint");
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "OMG-P4-1 " << def.key() << ' ' << s.revision + 1 << ' ' << std::setprecision(17) << s.up.x
        << ' ' << s.up.y << ' ' << s.up.z << ' ' << s.heading << ' ' << s.altitude << ' ' << s.visits.size()
        << '\n';
    for (auto [t, count] : s.visits)
        out << t.face << ' ' << t.level << ' ' << t.x << ' ' << t.y << ' ' << count << '\n';
    auto body = out.str();
    auto bytes = std::to_string(checksum(body)) + "\n" + body;
    if (bytes.size() > limit)
        throw std::length_error("checkpoint too large");
    publish(slot(path, s.revision + 1), bytes);
    ++s.revision;
}
} // namespace omg::planet
