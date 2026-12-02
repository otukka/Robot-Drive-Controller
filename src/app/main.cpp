// drive-controller entry point. See docs/controller.md.
//
// Order: catch the exit signals, load the config, bind the UDP port, open
// the hardware, then the controller's start (safe state first, then the
// motor driver's init), then the event loop. Every way out of the loop puts
// the outputs in the safe state before exit.
//
// Options (cxxopts): -c/--config FILE, -v/--verbose, --version, -h/--help.
//
// Exit status: 0 after an exit signal, 1 on a runtime error, 2 on bad
// options or a bad config file. Nothing is moved before the config has
// loaded and the port is bound.

#include "app/controller.h"
#include "app/event_loop.h"
#include "app/hardware.h"
#include "app/udp_socket.h"
#include "app/version.h"
#include "config/drive_config.h"
#include "hal/monotonic_clock.h"

#include <cxxopts.hpp>
#include <spdlog/sinks/stdout_sinks.h>
#include <spdlog/spdlog.h>

#include <cstdio>
#include <exception>
#include <memory>
#include <string>

using namespace drive;

namespace {

constexpr int kExitOk = 0;
constexpr int kExitError = 1;
constexpr int kExitUsage = 2;

void print_version() {
    std::printf("drive-controller %s (%s)\n", drive::version(), drive::git_describe());
}

cxxopts::Options make_parser() {
    cxxopts::Options parser("drive-controller");
    parser.custom_help("[--config FILE] [--verbose] [--version] [--help]");
    cxxopts::OptionAdder add = parser.add_options();
    add("c,config", std::string("settings (default ") + config::kDefaultConfigPath + ")",
        cxxopts::value<std::string>(), "FILE");
    add("v,verbose", "also log dropped packets and late ticks");
    add("version", "print the version and exit");
    add("h,help", "print this and exit");
    return parser;
}

// The default logger: stderr, one line per message, "drive-controller:
// <message>", written and flushed in one go. Single-threaded, like the rest of
// the controller. Under procd, stderr goes to the system log, which adds the
// time.
void start_logging(spdlog::level::level_enum level) {
    auto sink = std::make_shared<spdlog::sinks::stderr_sink_st>();
    spdlog::set_default_logger(std::make_shared<spdlog::logger>("drive-controller", sink));
    spdlog::set_pattern("%n: %v");
    spdlog::set_level(level);
}

int usage_error(const cxxopts::Options &parser, const std::string &reason) {
    std::fprintf(stderr, "drive-controller: %s\n%s", reason.c_str(), parser.help().c_str());
    return kExitUsage;
}

} // namespace

int main(int argc, char **argv) {
    // First, so a SIGTERM during startup waits for the loop (and the safe
    // state) instead of killing the process half-way.
    app::EventLoop loop;
    const hal::Status caught = loop.catch_exit_signals();

    cxxopts::Options parser = make_parser();
    cxxopts::ParseResult args;
    try {
        args = parser.parse(argc, argv);
    } catch (const cxxopts::exceptions::exception &e) {
        return usage_error(parser, e.what());
    }
    // cxxopts keeps positional arguments aside instead of rejecting them.
    if (!args.unmatched().empty()) {
        return usage_error(parser, "unexpected argument '" + args.unmatched().front() + "'");
    }
    if (args.count("help") > 0) {
        std::printf("%s", parser.help().c_str());
        return kExitOk;
    }
    if (args.count("version") > 0) {
        print_version();
        return kExitOk;
    }
    const std::string config_path =
        args.count("config") > 0 ? args["config"].as<std::string>() : config::kDefaultConfigPath;
    if (config_path.empty()) {
        return usage_error(parser, "empty config file name");
    }
    start_logging(args.count("verbose") > 0 ? spdlog::level::debug : spdlog::level::info);
    if (!caught.is_ok()) {
        spdlog::error("can't catch exit signals: {}", hal::to_string(caught));
        return kExitError;
    }

    // A bad or missing config stops here, before any output is touched: the
    // built-in defaults may not fit the robot (servo pulses, motor signs).
    config::DriveConfig config;
    config::ErrorList errors;
    const hal::Status loaded = config::load_config(config_path.c_str(), config, errors);
    if (!loaded.is_ok()) {
        spdlog::error("can't load config {}: {}", config_path.c_str(), hal::to_string(loaded));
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
    app::UdpSocket socket(loop.context());
    const hal::Status bound = socket.open(config.network.port);
    if (!bound.is_ok()) {
        spdlog::error("can't bind UDP port {}: {}", static_cast<unsigned>(config.network.port),
                      hal::to_string(bound));
        return kExitError;
    }
    const hal::Status rate = loop.set_control_rate(config.control_hz);
    if (!rate.is_ok()) {
        spdlog::error("can't set up the event loop: {}", hal::to_string(rate));
        return kExitError;
    }

    spdlog::info("drive-controller {} ({}): config {}, UDP port {}, {} Hz, hardware {}",
                 drive::version(), drive::git_describe(), config_path.c_str(),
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
        spdlog::error("unexpected exception: {}", e.what());
    } catch (...) {
        spdlog::error("unexpected exception");
    }
    controller.shutdown();
    return kExitError;
}
