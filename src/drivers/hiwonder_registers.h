#pragma once

// Register map of the Hiwonder 4-channel encoder motor driver, and the byte
// decoding its registers need. The sources and what is verified are in
// docs/motor-driver.md. Header only and pure, so the read-only hal-probe tool
// can share it without linking the driver.

#include <cstddef>
#include <cstdint>

namespace drive::drivers::hiwonder {

constexpr std::uint8_t kDefaultAddress = 0x34;

constexpr std::uint8_t kRegSupply = 0x00;          // ADC_BAT: u16 LE, mV
constexpr std::uint8_t kRegMotorType = 0x14;       // u8, see the codes below
constexpr std::uint8_t kRegEncoderPolarity = 0x15; // u8, 0 or 1
constexpr std::uint8_t kRegFixedSpeed = 0x33;      // 4 × int8, pulses per 10 ms
constexpr std::uint8_t kRegEncoderTotal = 0x3C;    // 4 × int32 LE, pulses

// Motors M1..M4. The four-value registers hold one value per motor, in order.
constexpr std::size_t kChannels = 4;
constexpr std::size_t kSupplySize = 2;
constexpr std::size_t kSpeedSize = kChannels;
constexpr std::size_t kEncoderTotalSize = 4 * kChannels;

// Motor type codes (register 0x14).
constexpr std::uint8_t kMotorTypeNoEncoder = 0;
constexpr std::uint8_t kMotorTypeTt = 1;
constexpr std::uint8_t kMotorTypeN20 = 2;
constexpr std::uint8_t kMotorTypeJgb37 = 3; // JGB37-520 family

constexpr std::uint16_t decode_u16_le(const std::uint8_t *p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

constexpr std::int32_t decode_i32_le(const std::uint8_t *p) {
    const std::uint32_t raw =
        static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
        (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
    return static_cast<std::int32_t>(raw);
}

} // namespace drive::drivers::hiwonder
