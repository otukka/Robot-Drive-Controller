// drive-controller entry point. See docs/controller.md.
//
// Order: block the exit signals, load the config, bind the UDP port, open
// the hardware, then the controller's start (safe state first, then the
// motor driver's init), then the event loop. Every way out of the loop puts
// the outputs in the safe state before exit.
//
// Exit status: 0 after an exit signal, 1 on a runtime error, 2 on bad
// options or a bad config file. Nothing is moved before the config has
// loaded and the port is bound.

#include "app/controller.h"
#include "app/event_loop.h"
#include "app/hardware.h"
#include "app/log.h"
#include "app/options.h"
#include "app/udp_socket.h"
#include "app/version.h"
#include "config/drive_config.h"
#include "hal/monotonic_clock.h"

#include <cstdio>
#include <exception>

using namespace drive;

namespace {

constexpr int kExitOk = 0;
constexpr int kExitError = 1;
constexpr int kExitUsage = 2;

void print_version() {
    std::printf("drive-controller %s (%s)\n", drive::version(), drive::git_describe());
}

} // namespace

int main(int argc, char **argv) {
    // First, so a SIGTERM during startup waits for the loop (and the safe
    // state) instead of killing the process half-way.
    const hal::Status blocked = app::block_exit_signals();

    app::Options options;
    char error[128];
    if (!app::parse_options(argc, argv, options, error, sizeof error)) {
        std::fprintf(stderr, "drive-controller: %s\n%s", error, app::usage());
        return kExitUsage;
    }
    if (options.help) {
        std::printf("%s", app::usage());
        return kExitOk;
    }
    if (options.version) {
        print_version();
        return kExitOk;
    }
    app::set_log_level(options.verbose ? app::LogLevel::Verbose : app::LogLevel::Normal);
    if (!blocked.is_ok()) {
        app::log_error("can't block exit signals: %s", hal::to_string(blocked));
        return kExitError;
    }

    // A bad or missing config stops here, before any output is touched: the
    // built-in defaults may not fit the robot (servo pulses, motor signs).
    const char *config_path =
        options.config_path != nullptr ? options.config_path : config::kDefaultConfigPath;
    config::DriveConfig config;
    config::ErrorList errors;
    const hal::Status loaded = config::load_config(config_path, config, errors);
    if (!loaded.is_ok()) {
        app::log_error("can't load config %s: %s", config_path, hal::to_string(loaded));
        for (std::size_t i = 0; i < errors.kept(); ++i) {
            std::fprintf(stderr, "%s\n", errors.message(i));
        }
        if (errors.count() > errors.kept()) {
            std::fprintf(stderr, "... and %u more\n",
                         static_cast<unsigned>(errors.count() - errors.kept()));
        }
        return kExitUsage;
    }

    // Bind before touching the hardware, so a second instance stops here
    // instead of re-centring the servo under the running one.
    app::UdpSocket socket;
    const hal::Status bound = socket.open(config.network.port);
    if (!bound.is_ok()) {
        app::log_error("can't bind UDP port %u: %s", static_cast<unsigned>(config.network.port),
                       hal::to_string(bound));
        return kExitError;
    }
    app::EventLoop loop;
    const hal::Status opened = loop.open(config.control_hz);
    if (!opened.is_ok()) {
        app::log_error("can't set up the event loop: %s", hal::to_string(opened));
        return kExitError;
    }

    app::log_info("drive-controller %s (%s): config %s, UDP port %u, %u Hz, hardware %s",
                  drive::version(), drive::git_describe(), config_path,
                  static_cast<unsigned>(config.network.port),
                  static_cast<unsigned>(config.control_hz), app::hardware_name());

    const app::Hardware hardware = app::open_hardware(config);
    hal::MonotonicClock clock;
    app::Controller controller(config, *hardware.bus, *hardware.pwm, clock, socket);
    try {
        controller.start();
        const app::LoopResult result = loop.run(controller, socket);
        return result.reason == app::LoopResult::Reason::Signal ? kExitOk : kExitError;
    } catch (const std::exception &e) {
        app::log_error("unexpected exception: %s", e.what());
    } catch (...) {
        app::log_error("unexpected exception");
    }
    controller.shutdown();
    return kExitError;
}
