#include "engine/persistence/home_save.hpp"
#include <array>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>

#ifdef _WIN32
#include "engine/persistence/windows_files.hpp"
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace omg::city::home {
namespace {
using Path = std::filesystem::path;
constexpr std::string_view magic = "OMG-HOME-1\n";
constexpr size_t limit = size_t{16} * 1024 * 1024, maxHomes = 4096;

void require(bool ok, const char *reason = "invalid home snapshot") {
  if (!ok)
    throw std::runtime_error(reason);
}

Id checksum(std::string_view bytes) {
  Id h = 14695981039346656037ULL;
  for (unsigned char c : bytes)
    h = (h ^ c) * 1099511628211ULL;
  return h;
}

// Little-endian uint64 and binary64, never raw GLM or native structs.
struct Writer {
  std::string data;
  void put(Id v) {
    require(data.size() <= limit - 8, "home snapshot too large");
    for (unsigned i = 0; i < 64; i += 8)
      data.push_back(char((v >> i) & 255u));
  }
  void number(double v) {
    require(std::isfinite(v));
    put(std::bit_cast<Id>(v));
  }
  void point(Point v) {
    number(v.x);
    number(v.y);
  }
  void vector(Vec v) {
    number(v.x);
    number(v.y);
    number(v.z);
  }
  void box(Box b) {
    vector(b.lo);
    vector(b.hi);
  }
};
struct Reader {
  std::string_view data;
  Id get() {
    require(data.size() >= 8, "truncated home snapshot");
    Id v{};
    for (unsigned i = 0; i < 8; ++i)
      v |= Id(static_cast<unsigned char>(data[i])) << (i * 8);
    data.remove_prefix(8);
    return v;
  }
  double number() {
    double d = std::bit_cast<double>(get());
    require(std::isfinite(d));
    return d;
  }
  bool flag() {
    auto v = get();
    require(v <= 1);
    return v != 0;
  }
  void expect(Id v) { require(get() == v, "home layout changed"); }
};

Id fingerprint(const Plan &p) {
  Writer w;
  w.put(p.building);
  w.vector(p.origin);
  w.point(p.x);
  w.point(p.y);
  w.number(p.thickness);
  w.put(p.powered);
  w.put(p.levels.size());
  for (auto &level : p.levels) {
    w.put(level.id);
    w.box(level.inside);
  }
  w.put(p.rooms.size());
  for (auto &r : p.rooms) {
    w.put(r.id);
    w.put(r.floor);
    w.put(Id(r.purpose));
    w.box(r.clear);
  }
  w.put(p.doors.size());
  for (auto &d : p.doors) {
    w.put(d.id);
    w.put(d.from);
    w.put(d.to);
    w.box(d.closed);
    w.point(d.hinge);
    w.number(d.sweep);
  }
  w.put(p.windows.size());
  for (auto &pane : p.windows) {
    w.put(pane.id);
    w.put(pane.room);
    w.put(pane.wall);
    w.put(pane.operable);
    w.box(pane.opening);
  }
  w.put(p.stairs.size());
  for (auto &s : p.stairs) {
    w.put(s.lower);
    w.put(s.upper);
    w.box(s.well);
    w.number(s.landing);
    w.put(s.count);
  }
  for (auto boxes : {&p.barriers, &p.surfaces}) {
    w.put(boxes->size());
    for (auto &box : *boxes)
      w.box(box);
  }
  return checksum(w.data);
}

const Plan &lookup(const FindPlan &find, Id id) {
  auto p = find(id);
  require(p && p->building == id, "home no longer available");
  return *p;
}

void player(const HomeSave &s) {
  require(glm::length(s.feet) < 1e9 && std::isfinite(s.yaw) &&
              std::abs(s.pitch) <= std::numbers::pi / 2. + 1e-6 &&
              s.seconds >= 0 && s.seconds < 1e12 && s.homes.size() <= maxHomes,
          "invalid home pose, clock or count");
}

// Keep the last air tick, including the previous control values. Door or
// lamp inputs can legitimately have changed since the last simulation tick.
constexpr std::array fields{
    &env::Room::kelvin, &env::Room::o2,     &env::Room::co2,
    &env::Room::vapor,  &env::Room::inert,  &env::Room::condensate,
    &env::Room::tracer, &env::Room::window, &env::Room::equipment};

std::string encode(std::string_view prefix, const HomeSave &s,
                   const FindPlan &find) {
  player(s);
  Writer w{std::string(prefix)};
  w.put(s.revision + 1);
  w.vector(s.feet);
  w.number(s.yaw);
  w.number(s.pitch);
  w.number(s.seconds);
  w.put(s.homes.size());
  for (auto &[id, state] : s.homes) {
    auto &p = lookup(find, id);
    require(state.air.size() == p.rooms.size() &&
                state.lights.size() == p.rooms.size() &&
                state.doors.size() == p.doors.size() &&
                state.targetDegrees.size() == p.doors.size() &&
                state.windows.size() == p.windows.size() && state.validBolt(p),
            "home state size mismatch");
    w.put(id);
    w.put(fingerprint(p));
    for (size_t i = 0; i < p.rooms.size(); ++i) {
      w.put(p.rooms[i].id);
      w.put(state.lights[i]);
      auto &air = state.air[i];
      w.put(air.occupants);
      for (auto field : fields)
        w.number(air.*field);
    }
    for (size_t i = 0; i < p.doors.size(); ++i) {
      w.put(p.doors[i].id);
      w.number(state.doors[i]);
      // Endpoint codes retain the previous closed/open flag. Intermediate
      // stops use literal degrees, which never conflict with 0 or 1.
      auto goal = state.targetDegrees[i];
      require(goal <= Door::full && goal % Door::notch == 0);
      // The old unbolted representation is unchanged. Codes 2 and 3
      // carry the extension fraction for a closed entrance only.
      if (!i && state.locked()) {
        w.put(state.boltTarget ? 2 : 3);
        w.number(state.deadbolt);
      } else
        w.put(goal == Door::full ? 1 : goal);
    }
    for (size_t i = 0; i < p.windows.size(); ++i) {
      w.put(p.windows[i].id);
      w.put(state.windows[i]);
    }
  }
  w.put(checksum(w.data));
  return std::move(w.data);
}

HomeSave decode(std::string_view payload, const FindPlan &find) {
  Reader r{payload};
  HomeSave s;
  s.revision = r.get();
  require(s.revision);
  s.feet = Vec{r.number(), r.number(), r.number()};
  s.yaw = r.number();
  s.pitch = r.number();
  s.seconds = r.number();
  player(s);
  auto count = r.get();
  require(count <= maxHomes);
  for (Id i = 0; i < count; ++i) {
    auto id = r.get();
    auto &p = lookup(find, id);
    r.expect(fingerprint(p));
    auto state = initial(p, {});
    for (size_t j = 0; j < p.rooms.size(); ++j) {
      r.expect(p.rooms[j].id);
      state.lights[j] = r.flag();
      auto &air = state.air[j];
      air.occupants = r.flag();
      for (auto field : fields)
        air.*field = r.number();
    }
    for (size_t j = 0; j < p.doors.size(); ++j) {
      r.expect(p.doors[j].id);
      state.doors[j] = r.number();
      auto goal = r.get();
      if (!j && (goal == 2 || goal == 3)) {
        state.targetDegrees[j] = 0;
        state.boltTarget = goal == 2;
        state.deadbolt = r.number();
        require(state.locked() && state.validBolt(p));
        continue;
      }
      require(goal == 1 || (goal < Door::full && goal % Door::notch == 0));
      state.targetDegrees[j] = goal == 1 ? Door::full : unsigned(goal);
    }
    for (size_t j = 0; j < p.windows.size(); ++j) {
      r.expect(p.windows[j].id);
      state.windows[j] = r.flag();
    }
    env::indoorStep(state.air, {}, {}, 0);
    ventilate(p, state, {}, 0, 0);
    require(s.homes.emplace(id, std::move(state)).second);
  }
  require(r.data.empty());
  return s;
}

#ifdef _WIN32
using File = winfile::DirectoryLock;
std::optional<std::string> readFile(const Path &path) {
  return winfile::read(path, limit);
}
void publish(const Path &path, const File &, std::string_view bytes, bool replace = true) {
  winfile::publish(path, bytes, replace);
}
#else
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
  File file{open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW)};
  if (file.fd < 0 && errno == ENOENT)
    return {};
  struct stat info{};
  require(file.fd >= 0 && !fstat(file.fd, &info) && S_ISREG(info.st_mode) &&
              info.st_size >= 0 && info.st_size <= off_t(limit),
          "home slot must be a readable, bounded regular file");
  std::string data(size_t(info.st_size), '\0');
  for (size_t pos = 0; pos < data.size();) {
    auto n = read(file.fd, data.data() + pos, data.size() - pos);
    if (n < 0 && errno == EINTR)
      continue;
    require(n > 0, "home read failed");
    pos += size_t(n);
  }
  return data;
}

void publish(const Path &path, const File &parent, std::string_view bytes,
             bool replace) {
  auto temp = (path.parent_path() / ".omg-home-XXXXXX").string();
  File file{mkostemp(temp.data(), O_CLOEXEC)};
  require(file.fd >= 0, "cannot stage home snapshot");
  try {
    while (!bytes.empty()) {
      auto n = write(file.fd, bytes.data(), bytes.size());
      if (n < 0 && errno == EINTR)
        continue;
      require(n > 0, "home write failed");
      bytes.remove_prefix(size_t(n));
    }
    require(!fsync(file.fd), "home sync failed");
    auto status = close(file.fd);
    file.fd = -1;
    require(!status, "home close failed");
    require(!renameat2(AT_FDCWD, temp.c_str(), AT_FDCWD, path.c_str(),
                       replace ? 0 : RENAME_NOREPLACE),
            "home publish failed");
  } catch (...) {
    unlink(temp.c_str());
    throw;
  }
  require(!fsync(parent.fd), "home durability uncertain, reload before saving");
}
#endif
std::string identity(const Path &path, std::string_view world) {
  auto name = path.filename().string();
  require(!name.empty() && path.native().find('\0') == std::string::npos &&
              !world.empty() && world.size() <= limit / 2,
          "invalid home slot or world");
  Writer w{std::string(magic)};
  w.put(name.size());
  w.data += name;
  w.put(world.size());
  w.data += world;
  return std::move(w.data);
}

std::string_view payload(std::string_view bytes, std::string_view prefix) {
  return bytes.substr(prefix.size(), bytes.size() - prefix.size() - 8);
}

Id generation(std::string_view bytes) {
  return Reader{bytes.substr(bytes.size() - 8)}.get();
}

struct Slot {
  File dir;
  Path previous;
  std::string prefix;
  std::optional<std::string> current, backup;
  std::optional<HomeSave> latest;

  bool valid(std::string_view data) const {
    // A torn identity can be replaced only alongside an intact generation.
    // Do not mistake arbitrary short text for a recognized file.
    if (data.empty() || (data.starts_with(magic) && prefix.starts_with(data)))
      return false;
    if (!data.starts_with(prefix)) {
      if (data.starts_with(magic))
        throw std::runtime_error("home basename or world mismatch");
      require(!data.starts_with("OMG-HOME-"), "unsupported home version");
      throw std::runtime_error("cannot overwrite unrecognized home file");
    }
    if (data.size() < prefix.size() + 8)
      return false;
    return generation(data) == checksum(data.substr(0, data.size() - 8));
  }

  Slot(const Path &path, std::string_view world, const FindPlan &find,
       [[maybe_unused]] bool writing)
#ifdef _WIN32
      : dir(path), previous(Path(path) += ".prev"), prefix(identity(path, world)) {
#else
      : dir(open(path.has_parent_path() ? path.parent_path().c_str() : ".",
                 O_RDONLY | O_DIRECTORY | O_CLOEXEC)),
        previous(path.string() + ".prev"), prefix(identity(path, world)) {
    // Serialize cooperating writers across atomic replacement of both names.
    require(dir.fd >= 0 && !flock(dir.fd, writing ? LOCK_EX : LOCK_SH),
            "home directory unavailable");
#endif
    current = readFile(path);
    if (current && valid(*current)) {
      latest = decode(payload(*current, prefix), find);
      latest->sourceChecksum = generation(*current);
    }
    // Check both reserved names on entry, before the user starts playing.
    backup = readFile(previous);
    if (backup && valid(*backup)) {
      auto bytes = payload(*backup, prefix);
      if (latest)
        require(Reader{bytes}.get() <= latest->revision,
                "newer home backup present");
      else {
        latest = decode(bytes, find);
        latest->recovered = true;
        latest->sourceChecksum = generation(*backup);
      }
    } else if (!latest && (current || backup)) {
      throw std::runtime_error("no intact home snapshot");
    }
  }
};
} // namespace

std::optional<HomeSave> loadHome(const Path &path, std::string_view world,
                                 const FindPlan &find) {
  return Slot(path, world, find, false).latest;
}

void saveHome(const Path &path, std::string_view world, const FindPlan &find,
              HomeSave &save) {
  Slot slot(path, world, find, true);
  // Recovery can reuse a lost revision number for different gameplay.
  require(save.revision != UINT64_MAX &&
              save.revision == (slot.latest ? slot.latest->revision : 0) &&
              save.sourceChecksum ==
                  (slot.latest ? slot.latest->sourceChecksum : 0),
          "stale home snapshot");
  auto bytes = encode(slot.prefix, save, find);
  // Check the exact reader against the proposed state before rotating files.
  require(decode(payload(bytes, slot.prefix), find).homes == save.homes,
          "home climate model changed");
  if (slot.current && slot.latest && !slot.latest->recovered)
    publish(slot.previous, slot.dir, *slot.current, slot.backup.has_value());
  publish(path, slot.dir, bytes, slot.current.has_value());
  ++save.revision;
  save.sourceChecksum = generation(bytes);
  save.recovered = false;
}
} // namespace omg::city::home
