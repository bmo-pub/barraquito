#include <bq/format/bqz/error.hpp>

std::error_category const& bq::format::bqz::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.bqz.read");
    return instance;
}

std::error_category const& bq::format::bqz::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.bqz.write");
    return instance;
}
