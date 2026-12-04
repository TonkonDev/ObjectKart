#pragma once

#include <string>

namespace ok {

enum class LogLevel { Info, Warn, Error };

namespace log {

void write(LogLevel level, const std::string& message);
inline void info(const std::string& message) { write(LogLevel::Info, message); }
inline void warn(const std::string& message) { write(LogLevel::Warn, message); }
inline void error(const std::string& message) { write(LogLevel::Error, message); }

} // namespace log
} // namespace ok
