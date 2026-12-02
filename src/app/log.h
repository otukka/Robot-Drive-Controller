#pragma once

// Minimal logging to stderr, one line per message. Under procd, stderr goes
// to the system log. No allocation.

namespace drive::app {

enum class LogLevel {
    Quiet,   // nothing (unit tests)
    Normal,  // errors, warnings and events: start, exit, lockout, reset, session
    Verbose, // also drop counts and other detail (--verbose)
};

void set_log_level(LogLevel level);
LogLevel log_level();

// Each prints "drive-controller: <message>\n" when the level allows it.
void log_error(const char *format, ...) __attribute__((format(printf, 1, 2)));
void log_info(const char *format, ...) __attribute__((format(printf, 1, 2)));
void log_verbose(const char *format, ...) __attribute__((format(printf, 1, 2)));

} // namespace drive::app
