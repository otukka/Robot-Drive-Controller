#include "config/error_list.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace drive::config {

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

const char *ErrorList::source() const {
    return source_;
}

std::size_t ErrorList::count() const {
    return count_;
}

bool ErrorList::empty() const {
    return count_ == 0;
}

std::size_t ErrorList::kept() const {
    return count_ < kMaxErrors ? count_ : kMaxErrors;
}

const char *ErrorList::message(std::size_t i) const {
    return messages_[i];
}

void ErrorList::clear() {
    count_ = 0;
}

} // namespace drive::config
