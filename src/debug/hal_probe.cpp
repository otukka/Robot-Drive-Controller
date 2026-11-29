// hal-probe: read-only check of the I²C path on the board, through
// LinuxI2cBus. A debug tool, not part of a release.
//
// It only reads registers. It has no command that writes to the bus, and it
// doesn't use PWM, so it can't turn a motor or move the servo.

#include "app/version.h"
#include "hal/linux_i2c_bus.h"
#include "hal/text.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

using drive::hal::LinuxI2cBus;
using drive::hal::Status;

constexpr const char *kDefaultDevice = "/dev/i2c-0";
constexpr std::uint8_t kDefaultAddress = 0x34;  // Hiwonder motor driver
constexpr std::uint8_t kRegSupply = 0x00;       // ADC_BAT, u16 LE, mV
constexpr std::uint8_t kRegEncoderTotal = 0x3C; // 4 × int32 LE

void print_usage(std::FILE *out) {
    std::fprintf(out,
                 "Usage: hal-probe [--device PATH] [--address ADDR] COMMAND\n"
                 "\n"
                 "Read-only I2C checks of the motor driver. Nothing is written.\n"
                 "\n"
                 "Commands:\n"
                 "  supply           read the supply-voltage register (0x00), mV\n"
                 "  encoders         read the encoder totals (0x3C), 4 x int32\n"
                 "  read REG COUNT   read COUNT bytes (1..%u) from register REG\n"
                 "\n"
                 "Options:\n"
                 "  --device PATH    I2C device node (default %s)\n"
                 "  --address ADDR   7-bit device address (default 0x%02x)\n"
                 "  --version        print the version and exit\n"
                 "  --help           print this help and exit\n"
                 "\n"
                 "Numbers are decimal, or hex with a 0x prefix.\n",
                 static_cast<unsigned>(drive::hal::kMaxI2cTransferSize), kDefaultDevice,
                 kDefaultAddress);
}

bool parse_byte(const char *text, std::uint8_t &out) {
    std::uint32_t v = 0;
    if (!drive::hal::parse_u32(text, v) || v > 0xFF) {
        return false;
    }
    out = static_cast<std::uint8_t>(v);
    return true;
}

int report_error(const char *what, std::uint8_t address, std::uint8_t reg, Status status) {
    std::fprintf(stderr, "hal-probe: %s at 0x%02x reg 0x%02x failed: %s (errno %d)\n", what,
                 address, reg, drive::hal::to_string(status), status.error());
    return 1;
}

int cmd_supply(LinuxI2cBus &bus, std::uint8_t address) {
    std::uint8_t buf[2];
    const Status status = bus.read_register(address, kRegSupply, buf, sizeof buf);
    if (!status.is_ok()) {
        return report_error("read", address, kRegSupply, status);
    }
    const unsigned mv = static_cast<unsigned>(buf[0] | (buf[1] << 8));
    std::printf("supply_mv %u (bytes %02x %02x)\n", mv, buf[0], buf[1]);
    if (mv == 0) {
        // A held-low SDA looks like ACK plus all-zero data.
        std::fprintf(stderr, "hal-probe: 0 mV is not a valid reading: suspect a bus fault "
                             "(SDA held low)\n");
        return 1;
    }
    return 0;
}

int cmd_encoders(LinuxI2cBus &bus, std::uint8_t address) {
    std::uint8_t buf[16];
    const Status status = bus.read_register(address, kRegEncoderTotal, buf, sizeof buf);
    if (!status.is_ok()) {
        return report_error("read", address, kRegEncoderTotal, status);
    }
    for (unsigned m = 0; m < 4; ++m) {
        const std::uint8_t *p = buf + 4 * m;
        const auto raw =
            static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
            (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
        std::printf("M%u %ld\n", m + 1, static_cast<long>(static_cast<std::int32_t>(raw)));
    }
    return 0;
}

int cmd_read(LinuxI2cBus &bus, std::uint8_t address, std::uint8_t reg, std::size_t count) {
    std::uint8_t buf[drive::hal::kMaxI2cTransferSize];
    const Status status = bus.read_register(address, reg, buf, count);
    if (!status.is_ok()) {
        return report_error("read", address, reg, status);
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::printf(i == 0 ? "%02x" : " %02x", buf[i]);
    }
    std::printf("\n");
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    const char *device = kDefaultDevice;
    std::uint8_t address = kDefaultAddress;

    int i = 1;
    for (; i < argc && argv[i][0] == '-'; ++i) {
        const char *arg = argv[i];
        if (std::strcmp(arg, "--help") == 0) {
            print_usage(stdout);
            return 0;
        }
        if (std::strcmp(arg, "--version") == 0) {
            std::printf("hal-probe %s (%s)\n", drive::version(), drive::git_describe());
            return 0;
        }
        if (std::strcmp(arg, "--device") == 0 && i + 1 < argc) {
            device = argv[++i];
            continue;
        }
        if (std::strcmp(arg, "--address") == 0 && i + 1 < argc) {
            if (!parse_byte(argv[++i], address) || address > drive::hal::kMaxI2cAddress) {
                std::fprintf(stderr, "hal-probe: bad address '%s'\n", argv[i]);
                return 2;
            }
            continue;
        }
        std::fprintf(stderr, "hal-probe: unknown or incomplete option '%s'\n", arg);
        print_usage(stderr);
        return 2;
    }
    if (i >= argc) {
        print_usage(stderr);
        return 2;
    }

    const char *command = argv[i++];
    const int rest = argc - i;
    std::uint8_t reg = 0;
    std::uint32_t count = 0;
    if (std::strcmp(command, "supply") == 0 || std::strcmp(command, "encoders") == 0) {
        if (rest != 0) {
            print_usage(stderr);
            return 2;
        }
    } else if (std::strcmp(command, "read") == 0) {
        if (rest != 2 || !parse_byte(argv[i], reg) || !drive::hal::parse_u32(argv[i + 1], count) ||
            count == 0 || count > drive::hal::kMaxI2cTransferSize) {
            std::fprintf(stderr, "hal-probe: read needs REG (0..0xff) and COUNT (1..%u)\n",
                         static_cast<unsigned>(drive::hal::kMaxI2cTransferSize));
            return 2;
        }
    } else {
        std::fprintf(stderr, "hal-probe: unknown command '%s'\n", command);
        print_usage(stderr);
        return 2;
    }

    LinuxI2cBus bus;
    const Status opened = bus.open(device);
    if (!opened.is_ok()) {
        std::fprintf(stderr, "hal-probe: can't open %s: %s\n", device,
                     drive::hal::to_string(opened));
        return 1;
    }

    if (std::strcmp(command, "supply") == 0) {
        return cmd_supply(bus, address);
    }
    if (std::strcmp(command, "encoders") == 0) {
        return cmd_encoders(bus, address);
    }
    return cmd_read(bus, address, reg, count);
}
