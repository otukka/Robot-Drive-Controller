#include "hal/text.h"

namespace drive::hal {

namespace {

int digit_value(char c, unsigned base) {
    int v = -1;
    if (c >= '0' && c <= '9') {
        v = c - '0';
    } else if (c >= 'a' && c <= 'f') {
        v = c - 'a' + 10;
    } else if (c >= 'A' && c <= 'F') {
        v = c - 'A' + 10;
    }
    return v >= 0 && static_cast<unsigned>(v) < base ? v : -1;
}

} // namespace

bool parse_u32(const char *text, std::uint32_t &out) {
    if (text == nullptr) {
        return false;
    }
    const char *p = text;
    unsigned base = 10;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    }

    std::uint64_t value = 0;
    std::size_t digits = 0;
    for (; *p != '\0' && *p != '\n'; ++p) {
        const int d = digit_value(*p, base);
        if (d < 0) {
            return false;
        }
        value = value * base + static_cast<unsigned>(d);
        if (value > UINT32_MAX) {
            return false;
        }
        ++digits;
    }
    if (digits == 0) {
        return false;
    }
    if (*p == '\n' && p[1] != '\0') {
        return false; // something after the newline
    }
    out = static_cast<std::uint32_t>(value);
    return true;
}

std::size_t format_u32_line(std::uint32_t value, char *out, std::size_t out_size) {
    char digits[10];
    std::size_t n = 0;
    do {
        digits[n++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value != 0);

    if (out == nullptr || out_size < n + 1) {
        return 0;
    }
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = digits[n - 1 - i];
    }
    out[n] = '\n';
    return n + 1;
}

} // namespace drive::hal
