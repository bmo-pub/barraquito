#include <bq/format/yaml/error.hpp>

std::error_category const& bq::format::yaml::category(read_errc) noexcept {
    static format::detail::error_category<read_errc> const instance("bq.yaml.read");
    return instance;
}

std::error_category const& bq::format::yaml::category(write_errc) noexcept {
    static format::detail::error_category<write_errc> const instance("bq.yaml.write");
    return instance;
}
