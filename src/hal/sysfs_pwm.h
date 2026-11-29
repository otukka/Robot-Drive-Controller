#pragma once

// PwmChannel on the Linux PWM sysfs interface
// (/sys/class/pwm/pwmchipN/pwmM/{period,duty_cycle,enable}).

#include "hal/pwm_channel.h"

#include <cstddef>

namespace drive::hal {

constexpr const char *kSysfsPwmRoot = "/sys/class/pwm";

class SysfsPwm final : public PwmChannel {
  public:
    // root is the sysfs PWM class directory; it is copied. Unit tests pass a
    // temporary directory laid out like it. A root longer than
    // kMaxRootSize - 1 makes open() fail with ENAMETOOLONG.
    static constexpr std::size_t kMaxRootSize = 128;
    explicit SysfsPwm(const char *root = kSysfsPwmRoot);
    ~SysfsPwm() override;

    SysfsPwm(const SysfsPwm &) = delete;
    SysfsPwm &operator=(const SysfsPwm &) = delete;

    // Exports pwmchip<chip>/pwm<channel> if it isn't exported yet, then opens
    // its attributes and keeps them open. Exporting doesn't change the output.
    // Doesn't set the pin mux; see docs/wiring.md. Closes any channel opened
    // before. Errors:
    // - ENOENT: no such pwmchip (the PWM kernel module isn't loaded), or the
    //   channel's attributes didn't appear after the export
    // - EINVAL: channel isn't below the chip's npwm
    // - the errno of a failed sysfs read, write or open
    Status open(unsigned chip, unsigned channel);

    // Closes the attribute files. Leaves the channel exported and the output
    // as it is.
    void close();
    bool is_open() const {
        return enable_fd_ >= 0;
    }

    // Each call is one write to the attribute. EBADF if not open; otherwise
    // the kernel's errno (EINVAL for a duty cycle above the period).
    Status set_period_ns(std::uint32_t period_ns) override;
    Status set_duty_ns(std::uint32_t duty_ns) override;
    Status set_enabled(bool enabled) override;

  private:
    char root_[kMaxRootSize] = {};
    bool root_ok_ = false;
    int period_fd_ = -1;
    int duty_fd_ = -1;
    int enable_fd_ = -1;
};

} // namespace drive::hal
