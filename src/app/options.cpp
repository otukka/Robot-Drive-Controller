#include "app/options.h"

#include <cstdio>
#include <cstring>

namespace drive::app {

namespace {

constexpr const char kConfigPrefix[] = "--config=";

} // namespace

bool parse_options(int argc, const char *const *argv, Options &out, char *error,
                   std::size_t error_size) {
    if (error_size > 0) {
        error[0] = '\0';
    }
    Options options;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (std::strcmp(arg, "--config") == 0 || std::strcmp(arg, "-c") == 0) {
            if (i + 1 >= argc) {
                std::snprintf(error, error_size, "%s needs a file name", arg);
                return false;
            }
            options.config_path = argv[++i];
        } else if (std::strncmp(arg, kConfigPrefix, sizeof kConfigPrefix - 1) == 0) {
            options.config_path = arg + sizeof kConfigPrefix - 1;
        } else if (std::strcmp(arg, "--verbose") == 0 || std::strcmp(arg, "-v") == 0) {
            options.verbose = true;
        } else if (std::strcmp(arg, "--version") == 0) {
            options.version = true;
        } else if (std::strcmp(arg, "--help") == 0 || std::strcmp(arg, "-h") == 0) {
            options.help = true;
        } else {
            std::snprintf(error, error_size, "unknown option '%s'", arg);
            return false;
        }
        if (options.config_path != nullptr && options.config_path[0] == '\0') {
            std::snprintf(error, error_size, "empty config file name");
            return false;
        }
    }
    out = options;
    return true;
}

const char *usage() {
    return "Usage: drive-controller [--config FILE] [--verbose] [--version] [--help]\n"
           "  -c, --config FILE  settings (default /etc/drive-controller.yaml)\n"
           "  -v, --verbose      also log dropped packets and late ticks\n"
           "      --version      print the version and exit\n"
           "  -h, --help         print this and exit\n";
}

} // namespace drive::app
