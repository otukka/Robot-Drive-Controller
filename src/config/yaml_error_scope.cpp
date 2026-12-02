#include "config/yaml_error_scope.h"

namespace drive::config {

namespace {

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
    throw YamlErrorScope::Failure{};
}

[[noreturn]] void on_error_parse(ryml::csubstr msg, const ryml::ErrorDataParse &data,
                                 void *user_data) {
    static_cast<ErrorList *>(user_data)->add(
        yaml_line(data.ymlloc.line), "YAML syntax error (column %u): %.*s",
        yaml_line(data.ymlloc.col), first_line_length(msg), msg.str);
    throw YamlErrorScope::Failure{};
}

[[noreturn]] void on_error_visit(ryml::csubstr msg, const ryml::ErrorDataVisit &, void *user_data) {
    static_cast<ErrorList *>(user_data)->add(0, "YAML: %.*s", first_line_length(msg), msg.str);
    throw YamlErrorScope::Failure{};
}

} // namespace

unsigned yaml_line(std::size_t zero_based) {
    return zero_based == ryml::npos ? 0 : static_cast<unsigned>(zero_based + 1);
}

ryml::Callbacks YamlErrorScope::callbacks(ErrorList &errors) {
    ryml::Callbacks callbacks;
    callbacks.set_user_data(&errors)
        .set_error_basic(on_error_basic)
        .set_error_parse(on_error_parse)
        .set_error_visit(on_error_visit);
    return callbacks;
}

YamlErrorScope::YamlErrorScope(ErrorList &errors) : saved_(ryml::get_callbacks()) {
    ryml::set_callbacks(callbacks(errors));
}

YamlErrorScope::~YamlErrorScope() {
    ryml::set_callbacks(saved_);
}

} // namespace drive::config
