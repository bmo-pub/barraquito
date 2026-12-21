#include <bq/format/json/error.hpp>

std::error_category const& bq::format::json::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.json.read");
    return instance;
}

std::error_category const& bq::format::json::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.json.write");
    return instance;
}
