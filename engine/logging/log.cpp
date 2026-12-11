#include "engine/logging/log.hpp"

#include <iostream>
#include <syncstream>

namespace omg {
void log(LogLevel level, std::string_view message) {
    const char *prefix = "INFO";
    switch (level) {
    case LogLevel::debug:
        prefix = "DEBUG";
        break;
    case LogLevel::info:
        break;
    case LogLevel::warning:
        prefix = "WARN";
        break;
    case LogLevel::error:
        prefix = "ERROR";
        break;
    }
    std::osyncstream(std::clog) << '[' << prefix << "] " << message << '\n';
}
} // namespace omg
