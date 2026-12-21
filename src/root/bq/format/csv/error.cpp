#include <bq/format/csv/error.hpp>

std::error_category const& bq::format::csv::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.csv.read");
    return instance;
}

std::error_category const& bq::format::csv::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.csv.write");
    return instance;
}
