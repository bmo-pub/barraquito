#include <bq/format/toml/error.hpp>

std::error_category const& bq::format::toml::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.toml.read");
    return instance;
}

std::error_category const& bq::format::toml::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.toml.write");
    return instance;
}
