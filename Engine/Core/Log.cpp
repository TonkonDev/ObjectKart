#include "Core/Log.h"

#include <cstdio>

namespace ok {
namespace log {

void write(LogLevel level, const std::string& message)
{
    const char* prefix = "INFO";
    FILE* stream = stdout;
    if (level == LogLevel::Warn) {
        prefix = "WARN";
        stream = stdout;
    } else if (level == LogLevel::Error) {
        prefix = "ERROR";
        stream = stderr;
    }
    std::fprintf(stream, "[%s] %s\n", prefix, message.c_str());
    std::fflush(stream);
#ifdef OK_3DS
    // Azahar and hardware do not always expose stdout; keep a small on-SD log
    // so a startup freeze can be diagnosed from the console itself.
    if (FILE* file = std::fopen("sdmc:/objectkart.log", "a")) {
        std::fprintf(file, "[%s] %s\n", prefix, message.c_str());
        std::fflush(file);
        std::fclose(file);
    }
#endif
}

} // namespace log
} // namespace ok
