#include "engine/settlement/replay.hpp"
#include <bit>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#include "engine/persistence/windows_files.hpp"
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace omg::city {
namespace {
namespace fs = std::filesystem;
constexpr std::size_t limit = 256 * 1024; // L6 has at most 24,576 overrides.

std::string version() {
  Config local;
  return std::format("OMG-CIV1 {} {} {} {} {} {}\n", regionalVersion,
                     regionalAddressVersion, Policy{}.version, local.generator,
                     local.configuration, local.environment);
}

// The plan ID covers every input. Require the canonical encoding byte for
// byte as well, including sorted unique overrides and a final line break.
std::string encode(const GlobalConfig &c, Id id) {
  auto &w = c.world;
  if (planId(c) != id)
    throw std::invalid_argument("stale civilization plan ID");
  auto bytes = version() + std::format("{} {} {} {} {} {} {} {} {}\n", id, w.id,
                                       w.seed, w.generator, w.topology,
                                       std::bit_cast<Id>(w.radius), c.level,
                                       c.population, c.identities.size());
  // The optional block keeps old procedural recipes byte-for-byte identical.
  if (w.macro.tier != 0)
    bytes += std::format("macro {} {} {}\n", w.macro.revision, w.macro.tier,
                         w.macro.model);
  for (auto [index, identity] : c.identities)
    bytes += std::format("{} {}\n", index, unsigned(identity));
  if (!c.regionalPopulation.empty()) {
    bytes += std::format("population {}\n", c.regionalPopulation.size());
    for (auto [index, residents] : c.regionalPopulation)
      bytes += std::format("{} {}\n", index, residents);
  }
  if (bytes.size() > limit)
    throw std::length_error("civilization recipe too large");
  return bytes;
}

#ifdef _WIN32
std::string load(const fs::path &path) {
  auto bytes = winfile::read(path, limit);
  if (!bytes)
    throw std::system_error(std::make_error_code(std::errc::no_such_file_or_directory),
                            "open civilization recipe");
  return std::move(*bytes);
}
#else
struct File {
  int fd;
  explicit File(int value) : fd(value) {
    if (fd < 0)
      throw std::system_error(errno, std::generic_category(),
                              "open civilization recipe");
  }
  File(const File &) = delete;
  ~File() { close(fd); }
};

std::string load(const fs::path &path) {
  File input(
      open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
  struct stat info{};
  if (fstat(input.fd, &info) != 0 || !S_ISREG(info.st_mode) ||
      info.st_size <= 0 || std::uintmax_t(info.st_size) > limit)
    throw std::runtime_error("invalid civilization recipe size or type");
  // Reserve a sentinel byte to reject a file growing while being read.
  std::string bytes(std::size_t(info.st_size) + 1, '\0');
  std::size_t pos = 0;
  while (pos < bytes.size()) {
    auto n = read(input.fd, bytes.data() + pos, bytes.size() - pos);
    if (n < 0 && errno == EINTR)
      continue;
    if (n < 0)
      throw std::runtime_error("cannot read civilization recipe");
    if (!n)
      break;
    pos += std::size_t(n);
  }
  if (pos != bytes.size() - 1)
    throw std::runtime_error("civilization recipe length changed");
  bytes.resize(pos);
  return bytes;
}
#endif
} // namespace

void saveRecipe(const fs::path &path, const GlobalPlan &plan) {
  auto bytes = encode(plan.config, plan.id);
#ifdef _WIN32
  winfile::publish(path, bytes, false);
#else
  auto dir = path.has_parent_path() ? path.parent_path() : fs::path(".");
  File parent(open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  auto name = (dir / ".omg-civilization-XXXXXX").string();
  File file(mkostemp(name.data(), O_CLOEXEC));
  try {
    for (std::size_t pos = 0; pos < bytes.size();) {
      auto n = write(file.fd, bytes.data() + pos, bytes.size() - pos);
      if (n < 0 && errno == EINTR)
        continue;
      if (n <= 0)
        throw std::runtime_error("cannot write civilization recipe");
      pos += std::size_t(n);
    }
    if (fsync(file.fd) != 0 || renameat2(AT_FDCWD, name.c_str(), AT_FDCWD,
                                         path.c_str(), RENAME_NOREPLACE) != 0)
      throw std::system_error(errno, std::generic_category(),
                              "publish civilization recipe");
  } catch (...) {
    unlink(name.c_str());
    throw;
  }
  if (fsync(parent.fd) != 0)
    throw std::runtime_error(
        "recipe published, durability uncertain; reopen before retry");
#endif
}

GlobalPlan replay(const fs::path &path,
                  std::optional<planet::MacroOptions> expectedMacro) {
  auto bytes = load(path);
  auto prefix = version();
  if (!bytes.starts_with(prefix))
    throw std::runtime_error(
        "unsupported civilization recipe or model version");
  std::istringstream in(bytes.substr(prefix.size()));
  in.imbue(std::locale::classic());
  GlobalConfig c;
  auto &w = c.world;
  Id id, radius;
  unsigned count;
  if (!(in >> id >> w.id >> w.seed >> w.generator >> w.topology >> radius >>
        c.level >> c.population >> count) ||
      c.level < 1 || c.level > 6 || count > (6u << (2 * c.level)))
    throw std::runtime_error("invalid civilization recipe header");
  w.radius = std::bit_cast<double>(radius);
  in >> std::ws;
  if (in.peek() == 'm') {
    std::string section;
    if (!(in >> section >> w.macro.revision >> w.macro.tier >> w.macro.model) ||
        section != "macro" || w.macro.tier == 0)
      throw std::runtime_error("invalid civilization recipe macro section");
  }
  if (expectedMacro && w.macro != *expectedMacro)
    throw std::invalid_argument("explicit planet AI settings differ from civilization recipe");
  for (unsigned i = 0; i < count; ++i) {
    unsigned index, identity;
    if (!(in >> index >> identity) || identity > unsigned(Identity::North) ||
        !c.identities.emplace(index, Identity(identity)).second)
      throw std::runtime_error("invalid regional identity");
  }
  std::string section;
  if (in >> section) {
    if (section != "population" || !(in >> count) || count > (6u << (2 * c.level)))
      throw std::runtime_error("invalid population section");
    for (unsigned i = 0; i < count; ++i) {
      unsigned index;
      Id residents;
      if (!(in >> index >> residents) ||
          !c.regionalPopulation.emplace(index, residents).second)
        throw std::runtime_error("invalid population reservation");
    }
  }
  if (encode(c, id) != bytes)
    throw std::runtime_error("noncanonical civilization recipe");
  return planSettlements(c);
}
} // namespace omg::city
