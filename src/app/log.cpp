#include "app/log.h"

#include <cstdarg>
#include <cstdio>

namespace drive::app {

namespace {

LogLevel g_level = LogLevel::Normal;

void vlog(const char *format, va_list args) {
    // One buffer and one write, so lines from a crash path don't interleave.
    char line[512];
    int n = std::snprintf(line, sizeof line, "drive-controller: ");
    if (n < 0) {
        return;
    }
    std::vsnprintf(line + n, sizeof line - static_cast<std::size_t>(n), format, args);
    std::fprintf(stderr, "%s\n", line);
}

} // namespace

void set_log_level(LogLevel level) {
    g_level = level;
}

LogLevel log_level() {
    return g_level;
}

void log_error(const char *format, ...) {
    if (g_level == LogLevel::Quiet) {
        return;
    }
    va_list args;
    va_start(args, format);
    vlog(format, args);
    va_end(args);
}

void log_info(const char *format, ...) {
    if (g_level == LogLevel::Quiet) {
        return;
    }
    va_list args;
    va_start(args, format);
    vlog(format, args);
    va_end(args);
}

void log_verbose(const char *format, ...) {
    if (g_level != LogLevel::Verbose) {
        return;
    }
    va_list args;
    va_start(args, format);
    vlog(format, args);
    va_end(args);
}

} // namespace drive::app
