#pragma once

// A YAML config file with typed getters, defaults, range checks and error
// messages that name the file, line and key. Parsed with rapidyaml
// (external/rapidyaml); this header keeps rapidyaml out of its users. See
// docs/configuration.md for the format.
//
// The file is a map of sections, each a map of settings:
//
//     network:
//       port: 5005
//       allowlist: [192.168.4.2]
//
// Getters take the dotted name, "network.port".

#include "hal/status.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace drive::config {

// Error messages, in the order they were added. Keeps the first kMaxErrors;
// count() includes the ones that didn't fit.
class ErrorList {
  public:
    static constexpr std::size_t kMaxErrors = 16;
    static constexpr std::size_t kMaxLength = 160;
    static constexpr std::size_t kMaxSourceLength = 96;

    // The file name that starts every message. Copied, and cut if too long.
    void set_source(const char *source);
    const char *source() const {
        return source_;
    }

    // Adds "<source>:<line>: <message>", or "<source>: <message>" if line is
    // 0. printf-style; cut to kMaxLength - 1 characters.
    void add(unsigned line, const char *format, ...) __attribute__((format(printf, 3, 4)));

    std::size_t count() const {
        return count_;
    }
    bool empty() const {
        return count_ == 0;
    }
    // The i-th kept message, i < kept().
    std::size_t kept() const {
        return count_ < kMaxErrors ? count_ : kMaxErrors;
    }
    const char *message(std::size_t i) const {
        return messages_[i];
    }
    void clear() {
        count_ = 0;
    }

  private:
    char source_[kMaxSourceLength] = "config";
    char messages_[kMaxErrors][kMaxLength] = {};
    std::size_t count_ = 0;
};

// A parsed config file.
//
// Each getter leaves `value` unchanged (the default) when the setting is
// absent and returns true. When it is present but malformed or out of range,
// the getter adds an error, leaves `value` unchanged and returns false. A
// getter marks its section and setting as used, so check_unused() can report
// the ones nothing asked for (usually typos).
//
// Allocates while parsing (rapidyaml's tree), so use it at startup only.
class ConfigFile {
  public:
    static constexpr std::size_t kMaxFileSize = 16384;
    static constexpr std::size_t kMaxListSize = 16;

    explicit ConfigFile(ErrorList &errors);
    ~ConfigFile();
    ConfigFile(const ConfigFile &) = delete;
    ConfigFile &operator=(const ConfigFile &) = delete;

    // Reads and parses the file at path; sets path as the error source. On a
    // failed open or read, returns its errno (ENOENT for a missing file) and
    // adds an error. EFBIG for a file over kMaxFileSize. EINVAL for a YAML
    // syntax error, or a file that isn't a map of sections (the errors say
    // where); then no setting is available.
    hal::Status load_file(const char *path);

    // Parses text held in memory, as load_file() does after reading.
    hal::Status parse(const char *text, std::size_t size);

    // True if the setting is in the file.
    bool has(const char *name) const;

    // Whole numbers: decimal, or hex with a 0x prefix (unsigned only). Range
    // inclusive.
    bool get_u32(const char *name, std::uint32_t min, std::uint32_t max, std::uint32_t &value);
    bool get_i32(const char *name, std::int32_t min, std::int32_t max, std::int32_t &value);
    // Decimal number such as 65, 65.5 or -0.25: no exponent. Range inclusive.
    bool get_decimal(const char *name, float min, float max, float &value);
    // true or false (also True, TRUE, False, FALSE).
    bool get_bool(const char *name, bool &value);
    // A text value up to out_size - 1 characters; out is NUL-terminated.
    bool get_string(const char *name, char *out, std::size_t out_size);
    // A list of IPv4 addresses (dotted quad), at most max_count; [] or an
    // empty value is an empty list. Addresses in host byte order.
    bool get_ipv4_list(const char *name, std::uint32_t *out, std::size_t max_count,
                       std::size_t &count);

    // Adds an error for every section and setting no getter asked for.
    // Returns true if there was none.
    bool check_unused();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    ErrorList &errors_;
};

// Number parsing used by the getters. Each returns false for anything but the
// whole of text being one valid number.
bool parse_i32(const char *text, std::int32_t &out);
bool parse_decimal(const char *text, float &out);
bool parse_ipv4(const char *text, std::uint32_t &out);

} // namespace drive::config
