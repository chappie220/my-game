#pragma once

#include <string_view>

namespace omg {
enum class LogLevel { debug, info, warning, error };
void log(LogLevel level, std::string_view message);
} // namespace omg
