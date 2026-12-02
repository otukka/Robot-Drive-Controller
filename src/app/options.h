#pragma once

// Command-line options of drive-controller.

#include <cstddef>

namespace drive::app {

struct Options {
    const char *config_path = nullptr; // nullptr: config::kDefaultConfigPath
    bool verbose = false;
    bool version = false;
    bool help = false;
};

// Parses argv into out. Accepts --config PATH, --config=PATH, -c PATH,
// -v/--verbose, --version and -h/--help. Returns false for an unknown option
// or a missing value, with the reason in error (always NUL-terminated).
bool parse_options(int argc, const char *const *argv, Options &out, char *error,
                   std::size_t error_size);

// The usage text, ending with a newline.
const char *usage();

} // namespace drive::app
