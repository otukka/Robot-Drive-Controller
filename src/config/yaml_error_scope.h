#pragma once

// rapidyaml error handling for ConfigFile. rapidyaml requires its error
// callbacks not to return; these add the error to an ErrorList and throw
// Failure, which unwinds its parser cleanly and is caught in ConfigFile.
// Nothing else in the controller throws. Only config_file.cpp includes this,
// which keeps rapidyaml out of every other file.

#include "config/error_list.h"

#include <ryml.hpp>

#include <cstddef>

namespace drive::config {

// Installs the error callbacks as rapidyaml's global ones for its lifetime,
// so the objects rapidyaml creates meanwhile take them, and then restores the
// previous ones.
class YamlErrorScope {
  public:
    // Thrown by the callbacks after the error is added.
    struct Failure {};

    // Callbacks that add to errors and throw Failure. Also for rapidyaml
    // objects that take callbacks directly.
    static ryml::Callbacks callbacks(ErrorList &errors);

    explicit YamlErrorScope(ErrorList &errors);
    ~YamlErrorScope();
    YamlErrorScope(const YamlErrorScope &) = delete;
    YamlErrorScope &operator=(const YamlErrorScope &) = delete;

  private:
    ryml::Callbacks saved_;
};

// A rapidyaml 0-based line or column as a 1-based one, 0 if unknown.
unsigned yaml_line(std::size_t zero_based);

} // namespace drive::config
