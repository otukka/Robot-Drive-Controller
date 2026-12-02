#pragma once

// Config error messages, each naming the file and line.

#include <cstddef>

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

} // namespace drive::config
