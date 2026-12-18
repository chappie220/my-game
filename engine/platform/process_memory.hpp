#pragma once
#include <cstddef>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <cerrno>
#include <sys/resource.h>
#endif

namespace omg {
inline std::size_t peakKiB() {
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS info{};
  if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info)))
    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                            "query process memory");
  return info.PeakWorkingSetSize / 1024;
#else
  rusage info{};
  if (getrusage(RUSAGE_SELF, &info) != 0)
    throw std::system_error(errno, std::generic_category(), "query process memory");
  return info.ru_maxrss;
#endif
}
} // namespace omg
