#include "engine/settlement/edits.hpp"
#include <fcntl.h>
#include <format>
#include <sstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
namespace omg::city {
namespace {
void require(bool ok) {
  if (!ok)
    throw std::runtime_error(
        "invalid, stale or inaccessible settlement journal");
}
struct File {
  int fd;
  explicit File(const std::filesystem::path &p, bool write)
      : fd(open(p.c_str(),
                O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK |
                    (write ? O_RDWR | O_CREAT : O_RDONLY),
                0600)) {
    require(fd >= 0);
    struct stat info{};
    if (fstat(fd, &info) || !S_ISREG(info.st_mode)) {
      close(fd);
      throw std::runtime_error("settlement journal must be a regular file");
    }
    if (flock(fd, write ? LOCK_EX : LOCK_SH)) {
      close(fd);
      throw std::runtime_error("journal lock");
    }
  }
  ~File() { close(fd); }
  File(const File &) = delete;
};
constexpr size_t limit = 8 * 1024 * 1024;
struct Log {
  Changes edits;
  size_t end{};
  Id hash{14695981039346656037ULL};
  Id digest(std::string_view line) {
    for (unsigned char byte : line)
      hash = (hash ^ byte) * 1099511628211ULL;
    return hash;
  }
  explicit Log(int fd) {
    auto size = lseek(fd, 0, SEEK_END);
    require(size >= 0 && size <= off_t(limit));
    std::string data(size, ' ');
    require(pread(fd, data.data(), size, 0) == size);
    for (;;) {
      auto pos = data.find('\n', end);
      if (pos == std::string::npos)
        break;
      std::string line = data.substr(end, pos - end);
      std::istringstream in(line);
      in.imbue(std::locale::classic());
      std::string magic;
      Id key, revision, parcel, sum;
      Edit e;
      require(bool(in >> magic >> key >> revision >> parcel >> e.demolished >>
                   e.rgb >> sum));
      require(magic == "CITY1" && e.rgb <= 0xffffff &&
              (!end || key == edits.base) && revision == edits.revision + 1);
      require(digest(line.substr(0, line.rfind(' '))) == sum &&
              (in >> std::ws).eof());
      edits.base = key;
      edits.revision = revision;
      edits.parcels[parcel] = e;
      end = pos + 1;
    }
    require(!size || end);
  }
};
void writeAll(int fd, size_t offset, std::string_view line) {
  for (size_t sent = 0; sent < line.size();) {
    auto n = pwrite(fd, line.data() + sent, line.size() - sent, offset + sent);
    if (n < 0 && errno == EINTR)
      continue;
    require(n > 0);
    sent += size_t(n);
  }
  require(!fsync(fd));
}
void syncDirectory(const std::filesystem::path &path) {
  int dir = open(path.has_parent_path() ? path.parent_path().c_str() : ".",
                 O_RDONLY | O_DIRECTORY);
  require(dir >= 0);
  int result = fsync(dir);
  close(dir);
  require(!result);
}
std::string record(Log &log, Id base, Id parcel, Edit e) {
  require(e.rgb <= 0xffffff);
  auto line = std::format("CITY1 {} {} {} {} {}", base, ++log.edits.revision,
                          parcel, unsigned(e.demolished), e.rgb);
  line += std::format(" {}\n", log.digest(line));
  return line;
}
} // namespace
Changes exportChanges(const std::filesystem::path &path,
                      const Changes &values) {
  require(!values.parcels.empty());
  auto temp = path.string() + ".tmp.XXXXXX";
  int fd = mkstemp(temp.data());
  require(fd >= 0);
  struct Cleanup {
    int fd;
    const std::string &name;
    ~Cleanup() {
      close(fd);
      unlink(name.c_str());
    }
  } guard{fd, temp};
  Log log(fd);
  std::string data;
  for (auto &[parcel, e] : values.parcels) {
    data += record(log, values.base, parcel, e);
    require(data.size() <= limit);
  }
  writeAll(fd, 0, data);
  auto verified = Log(fd).edits;
  require(verified.parcels == values.parcels && verified.base == values.base);
  require(!link(temp.c_str(), path.c_str()));
  syncDirectory(path);
  return verified;
}
Changes readChanges(const std::filesystem::path &path, Id base,
                    Migration migrate) {
  if (!std::filesystem::exists(path))
    return {base, 0, {}};
  File file(path, false);
  Log log(file.fd);
  require(log.end);
  if (log.edits.base != base && migrate) {
    auto source = std::move(log.edits);
    log.edits = migrate(source, base);
  }
  require(log.edits.base == base);
  return log.edits;
}
void appendChange(const std::filesystem::path &path, Changes &changes,
                  Id parcel, Edit e) {
  require(e.rgb <= 0xffffff);
  File file(path, true);
  Log log(file.fd);
  if (!log.end)
    log.edits.base = changes.base;
  require(log.edits == changes);
  auto &next = log.edits;
  next.parcels[parcel] = e;
  auto line = record(log, changes.base, parcel, e);
  require(log.end + line.size() <= limit);
  require(!ftruncate(file.fd, log.end));
  writeAll(file.fd, log.end, line);
  syncDirectory(path);
  changes = std::move(next);
}
} // namespace omg::city
