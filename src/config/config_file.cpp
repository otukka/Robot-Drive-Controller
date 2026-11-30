#include "config/config_file.h"

#include "hal/text.h"

#include <ryml.hpp>

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <new>
#include <unistd.h>
#include <vector>

namespace drive::config {

// ---------------------------------------------------------------- ErrorList

void ErrorList::set_source(const char *source) {
    std::snprintf(source_, sizeof source_, "%s", source != nullptr ? source : "config");
}

void ErrorList::add(unsigned line, const char *format, ...) {
    if (count_ < kMaxErrors) {
        // The source is copied by hand: GCC's -Wrestrict can't tell that
        // source_ and messages_ don't overlap when both go to snprintf.
        char *out = messages_[count_];
        std::size_t n = std::strlen(source_); // < kMaxSourceLength < kMaxLength
        std::memcpy(out, source_, n);
        const int prefix = line != 0 ? std::snprintf(out + n, kMaxLength - n, ":%u: ", line)
                                     : std::snprintf(out + n, kMaxLength - n, ": ");
        n += prefix > 0 ? static_cast<std::size_t>(prefix) : 0;
        if (n < kMaxLength) {
            va_list args;
            va_start(args, format);
            std::vsnprintf(out + n, kMaxLength - n, format, args);
            va_end(args);
        } else {
            out[kMaxLength - 1] = '\0';
        }
    }
    ++count_;
}

// ----------------------------------------------------------- number parsing

bool parse_i32(const char *text, std::int32_t &out) {
    if (text == nullptr) {
        return false;
    }
    const char *p = text;
    const bool negative = *p == '-';
    if (negative) {
        ++p;
    }
    if (*p == '\0') {
        return false;
    }
    std::int64_t value = 0;
    for (; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        value = value * 10 + (*p - '0');
        if (value > static_cast<std::int64_t>(INT32_MAX) + 1) {
            return false;
        }
    }
    if (negative) {
        value = -value;
    }
    if (value > INT32_MAX) {
        return false;
    }
    out = static_cast<std::int32_t>(value);
    return true;
}

bool parse_decimal(const char *text, float &out) {
    if (text == nullptr) {
        return false;
    }
    const char *p = text;
    const bool negative = *p == '-';
    if (negative) {
        ++p;
    }
    std::int64_t mantissa = 0;
    int digits = 0;
    int fraction_digits = 0;
    bool point = false;
    for (; *p != '\0'; ++p) {
        if (*p == '.' && !point) {
            point = true;
            continue;
        }
        if (*p < '0' || *p > '9') {
            return false;
        }
        if (++digits > 15) {
            return false; // more precision than a float holds anyway
        }
        mantissa = mantissa * 10 + (*p - '0');
        if (point) {
            ++fraction_digits;
        }
    }
    if (digits == 0) {
        return false;
    }
    double value = static_cast<double>(mantissa);
    for (int i = 0; i < fraction_digits; ++i) {
        value /= 10.0;
    }
    out = static_cast<float>(negative ? -value : value);
    return true;
}

bool parse_ipv4(const char *text, std::uint32_t &out) {
    if (text == nullptr) {
        return false;
    }
    std::uint32_t address = 0;
    const char *p = text;
    for (int part = 0; part < 4; ++part) {
        unsigned value = 0;
        int digits = 0;
        while (*p >= '0' && *p <= '9') {
            value = value * 10 + static_cast<unsigned>(*p - '0');
            if (++digits > 3) {
                return false;
            }
            ++p;
        }
        if (digits == 0 || value > 255) {
            return false;
        }
        address = (address << 8) | value;
        if (part < 3) {
            if (*p != '.') {
                return false;
            }
            ++p;
        }
    }
    if (*p != '\0') {
        return false;
    }
    out = address;
    return true;
}

// ------------------------------------------------------- rapidyaml plumbing

namespace {

using ryml::id_type;

// Thrown by the error callbacks below and caught in ConfigFile::parse().
// rapidyaml requires its error callbacks not to return; an exception unwinds
// its parser cleanly. Nothing else in the controller throws.
struct YamlFailure {};

// Room for any value a getter parses; longer values are shown cut.
constexpr std::size_t kMaxValueLength = 63;

unsigned human_line(std::size_t zero_based) {
    return zero_based == ryml::npos ? 0 : static_cast<unsigned>(zero_based + 1);
}

// rapidyaml's message up to its first newline.
int first_line_length(ryml::csubstr msg) {
    std::size_t n = 0;
    while (n < msg.len && msg.str[n] != '\n') {
        ++n;
    }
    return static_cast<int>(n);
}

// The callbacks' user data is the ErrorList.
[[noreturn]] void on_error_basic(ryml::csubstr msg, const ryml::ErrorDataBasic &, void *user_data) {
    static_cast<ErrorList *>(user_data)->add(0, "YAML: %.*s", first_line_length(msg), msg.str);
    throw YamlFailure{};
}

[[noreturn]] void on_error_parse(ryml::csubstr msg, const ryml::ErrorDataParse &data,
                                 void *user_data) {
    static_cast<ErrorList *>(user_data)->add(
        human_line(data.ymlloc.line), "YAML syntax error (column %u): %.*s",
        human_line(data.ymlloc.col), first_line_length(msg), msg.str);
    throw YamlFailure{};
}

[[noreturn]] void on_error_visit(ryml::csubstr msg, const ryml::ErrorDataVisit &, void *user_data) {
    static_cast<ErrorList *>(user_data)->add(0, "YAML: %.*s", first_line_length(msg), msg.str);
    throw YamlFailure{};
}

ryml::Callbacks make_callbacks(ErrorList &errors) {
    ryml::Callbacks callbacks;
    callbacks.set_user_data(&errors)
        .set_error_basic(on_error_basic)
        .set_error_parse(on_error_parse)
        .set_error_visit(on_error_visit);
    return callbacks;
}

// Installs callbacks as rapidyaml's global ones for its lifetime, so the
// objects created meanwhile take them, and then restores the previous ones.
class GlobalCallbacks {
  public:
    explicit GlobalCallbacks(const ryml::Callbacks &callbacks) : saved_(ryml::get_callbacks()) {
        ryml::set_callbacks(callbacks);
    }
    ~GlobalCallbacks() {
        ryml::set_callbacks(saved_);
    }
    GlobalCallbacks(const GlobalCallbacks &) = delete;
    GlobalCallbacks &operator=(const GlobalCallbacks &) = delete;

  private:
    ryml::Callbacks saved_;
};

// Copies a scalar into out (NUL-terminated); false if it doesn't fit.
bool copy_scalar(ryml::csubstr value, char *out, std::size_t out_size) {
    if (value.len >= out_size) {
        return false;
    }
    std::memcpy(out, value.str, value.len);
    out[value.len] = '\0';
    return true;
}

// Splits "section.setting" at the first '.'. False if there is none.
bool split_name(const char *name, ryml::csubstr &section, ryml::csubstr &setting) {
    const char *dot = std::strchr(name, '.');
    if (dot == nullptr) {
        return false;
    }
    section = ryml::csubstr(name, static_cast<std::size_t>(dot - name));
    setting = ryml::to_csubstr(dot + 1);
    return true;
}

int shown_length(ryml::csubstr s) {
    return static_cast<int>(s.len < kMaxValueLength ? s.len : kMaxValueLength);
}

} // namespace

// The parsed file. Created while the config's callbacks are installed as the
// global ones, so the parser and tree report errors to the ErrorList.
struct ConfigFile::Impl {
    explicit Impl(ErrorList &errors_in)
        : errors(errors_in), parser(&handler, ryml::ParserOptions().locations(true)),
          tree(make_callbacks(errors_in)) {
        std::snprintf(filename, sizeof filename, "%s", errors_in.source());
    }

    unsigned line(id_type node) const {
        return human_line(tree.location(parser, node).line);
    }
    bool is_used(id_type node) const {
        return node < used.size() && used[node] != 0;
    }

    // The setting's node, marked used along with its section, or NONE if
    // the setting is absent.
    id_type find(const char *name) {
        ryml::csubstr section, setting;
        if (sections == ryml::NONE || !split_name(name, section, setting)) {
            return ryml::NONE;
        }
        const id_type s = tree.find_child(sections, section);
        if (s == ryml::NONE) {
            return ryml::NONE;
        }
        mark(s);
        if (!tree.is_map(s)) {
            return ryml::NONE;
        }
        const id_type k = tree.find_child(s, setting);
        if (k != ryml::NONE) {
            mark(k);
        }
        return k;
    }

    // The value of a single-value setting as text in buffer. nullptr if the
    // setting is absent (ok stays true) or isn't a single value (ok false,
    // error added). Values too long for buffer are cut.
    const char *scalar(const char *name, char (&buffer)[kMaxValueLength + 1], id_type &node,
                       bool &ok) {
        ok = true;
        node = find(name);
        if (node == ryml::NONE) {
            return nullptr;
        }
        if (tree.is_container(node)) {
            errors.add(line(node), "%s: expected a single value, not a list or map", name);
            ok = false;
            return nullptr;
        }
        if (tree.val_is_null(node)) {
            errors.add(line(node), "%s: missing value", name);
            ok = false;
            return nullptr;
        }
        if (!copy_scalar(tree.val(node), buffer, sizeof buffer)) {
            std::memcpy(buffer, tree.val(node).str, kMaxValueLength);
            buffer[kMaxValueLength] = '\0';
        }
        return buffer;
    }

    // Checks the shape: one document, a map of sections, each a map of
    // settings, no name twice. Sets sections.
    bool check_shape();

    ErrorList &errors;
    char filename[ErrorList::kMaxSourceLength] = {};
    char text[kMaxFileSize + 1] = {};
    ryml::EventHandlerTree handler;
    ryml::Parser parser;
    ryml::Tree tree;
    id_type sections = ryml::NONE; // the top-level map, or NONE if none
    std::vector<unsigned char> used;

  private:
    void mark(id_type node) {
        if (node < used.size()) {
            used[node] = 1;
        }
    }
};

bool ConfigFile::Impl::check_shape() {
    const ryml::Tree &t = tree;
    id_type top = t.root_id();
    if (t.is_stream(top)) {
        if (t.num_children(top) == 0) {
            return true; // nothing but comments
        }
        if (t.num_children(top) > 1) {
            errors.add(line(t.child(top, 1)), "only one YAML document is allowed");
            return false;
        }
        top = t.first_child(top);
    }
    if (!t.is_map(top)) {
        if (!t.is_container(top) && (!t.has_val(top) || t.val_is_null(top))) {
            return true; // empty
        }
        errors.add(line(top), "expected sections, like 'network:', at the top level");
        return false;
    }
    sections = top;

    bool ok = true;
    for (id_type s = t.first_child(top); s != ryml::NONE; s = t.next_sibling(s)) {
        const ryml::csubstr name = t.key(s);
        for (id_type b = t.first_child(top); b != s; b = t.next_sibling(b)) {
            if (t.key(b) == name) {
                errors.add(line(s), "section '%.*s' appears again (first on line %u)",
                           shown_length(name), name.str, line(b));
                ok = false;
                // Already reported: keep check_unused() quiet about it.
                mark(s);
                if (t.is_map(s)) {
                    for (id_type k = t.first_child(s); k != ryml::NONE; k = t.next_sibling(k)) {
                        mark(k);
                    }
                }
                break;
            }
        }
        if (!t.is_map(s)) {
            if (t.is_container(s) || !t.val_is_null(s)) {
                errors.add(line(s), "%.*s: expected settings under it, like '  port: 5005'",
                           shown_length(name), name.str);
                ok = false;
            }
            continue;
        }
        for (id_type k = t.first_child(s); k != ryml::NONE; k = t.next_sibling(k)) {
            for (id_type b = t.first_child(s); b != k; b = t.next_sibling(b)) {
                if (t.key(b) == t.key(k)) {
                    errors.add(line(k), "%.*s.%.*s is set again (first on line %u)",
                               shown_length(name), name.str, shown_length(t.key(k)), t.key(k).str,
                               line(b));
                    ok = false;
                    mark(k); // already reported
                    break;
                }
            }
        }
    }
    return ok;
}

// ------------------------------------------------------------- ConfigFile

ConfigFile::ConfigFile(ErrorList &errors) : errors_(errors) {
}

ConfigFile::~ConfigFile() = default;

hal::Status ConfigFile::load_file(const char *path) {
    errors_.set_source(path);
    impl_.reset();
    const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        const int error = errno;
        errors_.add(0, "can't open: %s", std::strerror(error));
        return hal::Status::from_errno(error);
    }
    // One byte more than allowed, to tell a full-size file from a larger one.
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[kMaxFileSize + 1]);
    if (!buffer) {
        ::close(fd);
        errors_.add(0, "out of memory");
        return hal::Status::from_errno(ENOMEM);
    }
    std::size_t size = 0;
    int error = 0;
    while (size <= kMaxFileSize) {
        const ssize_t n = ::read(fd, buffer.get() + size, kMaxFileSize + 1 - size);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            error = errno;
            break;
        }
        if (n == 0) {
            break;
        }
        size += static_cast<std::size_t>(n);
    }
    ::close(fd);
    if (error != 0) {
        errors_.add(0, "can't read: %s", std::strerror(error));
        return hal::Status::from_errno(error);
    }
    return parse(buffer.get(), size);
}

hal::Status ConfigFile::parse(const char *text, std::size_t size) {
    impl_.reset();
    if (size > kMaxFileSize) {
        errors_.add(0, "file is larger than %zu bytes", kMaxFileSize);
        return hal::Status::from_errno(EFBIG);
    }
    GlobalCallbacks installed(make_callbacks(errors_));
    try {
        impl_.reset(new Impl(errors_));
        std::memcpy(impl_->text, text, size);
        impl_->text[size] = '\0';
        ryml::parse_in_place(&impl_->parser, ryml::to_csubstr(impl_->filename),
                             ryml::substr(impl_->text, size), &impl_->tree);
        impl_->used.assign(impl_->tree.capacity(), 0);
    } catch (const YamlFailure &) {
        impl_.reset();
        return hal::Status::from_errno(EINVAL);
    } catch (const std::bad_alloc &) {
        impl_.reset();
        errors_.add(0, "out of memory");
        return hal::Status::from_errno(ENOMEM);
    }
    return impl_->check_shape() ? hal::Status::success() : hal::Status::from_errno(EINVAL);
}

bool ConfigFile::has(const char *name) const {
    ryml::csubstr section, setting;
    if (!impl_ || impl_->sections == ryml::NONE || !split_name(name, section, setting)) {
        return false;
    }
    const ryml::Tree &t = impl_->tree;
    const id_type s = t.find_child(impl_->sections, section);
    return s != ryml::NONE && t.is_map(s) && t.find_child(s, setting) != ryml::NONE;
}

bool ConfigFile::get_u32(const char *name, std::uint32_t min, std::uint32_t max,
                         std::uint32_t &value) {
    if (!impl_) {
        return true;
    }
    bool ok = true;
    id_type node = ryml::NONE;
    char buffer[kMaxValueLength + 1];
    const char *text = impl_->scalar(name, buffer, node, ok);
    if (text == nullptr) {
        return ok;
    }
    std::uint32_t parsed = 0;
    if (std::strchr(text, '\n') != nullptr || !hal::parse_u32(text, parsed)) {
        errors_.add(impl_->line(node), "%s: '%s' is not a whole number >= 0", name, text);
        return false;
    }
    if (parsed < min || parsed > max) {
        errors_.add(impl_->line(node), "%s: %s is out of range %u..%u", name, text,
                    static_cast<unsigned>(min), static_cast<unsigned>(max));
        return false;
    }
    value = parsed;
    return true;
}

bool ConfigFile::get_i32(const char *name, std::int32_t min, std::int32_t max,
                         std::int32_t &value) {
    if (!impl_) {
        return true;
    }
    bool ok = true;
    id_type node = ryml::NONE;
    char buffer[kMaxValueLength + 1];
    const char *text = impl_->scalar(name, buffer, node, ok);
    if (text == nullptr) {
        return ok;
    }
    std::int32_t parsed = 0;
    if (!parse_i32(text, parsed)) {
        errors_.add(impl_->line(node), "%s: '%s' is not a whole number", name, text);
        return false;
    }
    if (parsed < min || parsed > max) {
        errors_.add(impl_->line(node), "%s: %s is out of range %d..%d", name, text,
                    static_cast<int>(min), static_cast<int>(max));
        return false;
    }
    value = parsed;
    return true;
}

bool ConfigFile::get_decimal(const char *name, float min, float max, float &value) {
    if (!impl_) {
        return true;
    }
    bool ok = true;
    id_type node = ryml::NONE;
    char buffer[kMaxValueLength + 1];
    const char *text = impl_->scalar(name, buffer, node, ok);
    if (text == nullptr) {
        return ok;
    }
    float parsed = 0.0f;
    if (!parse_decimal(text, parsed)) {
        errors_.add(impl_->line(node), "%s: '%s' is not a decimal number", name, text);
        return false;
    }
    if (!(parsed >= min && parsed <= max)) {
        errors_.add(impl_->line(node), "%s: %s is out of range %g..%g", name, text,
                    static_cast<double>(min), static_cast<double>(max));
        return false;
    }
    value = parsed;
    return true;
}

bool ConfigFile::get_bool(const char *name, bool &value) {
    if (!impl_) {
        return true;
    }
    bool ok = true;
    id_type node = ryml::NONE;
    char buffer[kMaxValueLength + 1];
    const char *text = impl_->scalar(name, buffer, node, ok);
    if (text == nullptr) {
        return ok;
    }
    // The YAML 1.2 core schema's booleans.
    static const char *const kTrue[] = {"true", "True", "TRUE"};
    static const char *const kFalse[] = {"false", "False", "FALSE"};
    for (const char *word : kTrue) {
        if (std::strcmp(text, word) == 0) {
            value = true;
            return true;
        }
    }
    for (const char *word : kFalse) {
        if (std::strcmp(text, word) == 0) {
            value = false;
            return true;
        }
    }
    errors_.add(impl_->line(node), "%s: '%s' is not true or false", name, text);
    return false;
}

bool ConfigFile::get_string(const char *name, char *out, std::size_t out_size) {
    if (!impl_) {
        return true;
    }
    bool ok = true;
    id_type node = ryml::NONE;
    char buffer[kMaxValueLength + 1];
    if (impl_->scalar(name, buffer, node, ok) == nullptr) {
        return ok;
    }
    if (out_size == 0 || !copy_scalar(impl_->tree.val(node), out, out_size)) {
        errors_.add(impl_->line(node), "%s: longer than %zu characters", name,
                    out_size > 0 ? out_size - 1 : 0);
        return false;
    }
    return true;
}

bool ConfigFile::get_ipv4_list(const char *name, std::uint32_t *out, std::size_t max_count,
                               std::size_t &count) {
    if (!impl_) {
        return true;
    }
    Impl &m = *impl_;
    const id_type node = m.find(name);
    if (node == ryml::NONE) {
        return true;
    }
    const ryml::Tree &t = m.tree;
    if (!t.is_seq(node)) {
        if (!t.is_container(node) && t.val_is_null(node)) {
            count = 0; // "allowlist:" with nothing after it
            return true;
        }
        errors_.add(m.line(node), "%s: expected a list, like [192.168.4.2]", name);
        return false;
    }
    std::uint32_t parsed[kMaxListSize] = {};
    const std::size_t limit = max_count < kMaxListSize ? max_count : kMaxListSize;
    std::size_t n = 0;
    for (id_type item = t.first_child(node); item != ryml::NONE; item = t.next_sibling(item)) {
        char text[kMaxValueLength + 1];
        std::uint32_t address = 0;
        if (t.is_container(item)) {
            errors_.add(m.line(item), "%s: expected addresses, not a nested list or map", name);
            return false;
        }
        if (!copy_scalar(t.val(item), text, sizeof text) || !parse_ipv4(text, address)) {
            errors_.add(m.line(item), "%s: '%.*s' is not an IPv4 address", name,
                        shown_length(t.val(item)), t.val(item).str);
            return false;
        }
        if (n == limit) {
            errors_.add(m.line(node), "%s: more than %zu addresses", name, limit);
            return false;
        }
        parsed[n++] = address;
    }
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = parsed[i];
    }
    count = n;
    return true;
}

bool ConfigFile::check_unused() {
    if (!impl_ || impl_->sections == ryml::NONE) {
        return true;
    }
    const Impl &m = *impl_;
    const ryml::Tree &t = m.tree;
    bool ok = true;
    for (id_type s = t.first_child(m.sections); s != ryml::NONE; s = t.next_sibling(s)) {
        const ryml::csubstr section = t.key(s);
        if (!m.is_used(s)) {
            errors_.add(m.line(s), "unknown section '%.*s'", shown_length(section), section.str);
            ok = false;
            continue;
        }
        if (!t.is_map(s)) {
            continue;
        }
        for (id_type k = t.first_child(s); k != ryml::NONE; k = t.next_sibling(k)) {
            if (!m.is_used(k)) {
                errors_.add(m.line(k), "unknown setting '%.*s.%.*s'", shown_length(section),
                            section.str, shown_length(t.key(k)), t.key(k).str);
                ok = false;
            }
        }
    }
    return ok;
}

} // namespace drive::config
