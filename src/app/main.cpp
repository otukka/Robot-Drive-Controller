// drive-controller entry point.
//
// Step 1 placeholder: prints the version and exits. It opens no hardware, so
// it can't move the servo or turn a motor. The event loop comes in Step 6.

#include "app/version.h"

#include <cstdio>
#include <cstring>

namespace {

void print_version() {
    std::printf("drive-controller %s (%s)\n", drive::version(), drive::git_describe());
}

void print_usage() {
    std::printf("Usage: drive-controller [--version] [--help]\n");
}

} // namespace

int main(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0) {
            print_version();
            return 0;
        }
        if (std::strcmp(argv[i], "--help") == 0) {
            print_usage();
            return 0;
        }
        std::fprintf(stderr, "drive-controller: unknown option '%s'\n", argv[i]);
        print_usage();
        return 2;
    }
    print_version();
    return 0;
}
