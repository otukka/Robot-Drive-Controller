#pragma once

// Number parsing and formatting for sysfs attributes and command-line
// arguments. No allocation, no locale.

#include <cstddef>
#include <cstdint>

namespace drive::hal {

// Parses an unsigned 32-bit number: decimal, or hex with a "0x" or "0X"
// prefix. A leading 0 doesn't mean octal. One trailing '\n' is allowed, as
// sysfs attributes end with one. Returns false, leaving out unchanged, for an
// empty string, a sign, spaces, other trailing characters or overflow.
bool parse_u32(const char *text, std::uint32_t &out);

// Writes value in decimal followed by '\n', the form sysfs attributes take,
// with no terminating NUL. Returns the number of characters written, or 0 if
// out_size is too small (11 characters is always enough).
std::size_t format_u32_line(std::uint32_t value, char *out, std::size_t out_size);

} // namespace drive::hal
