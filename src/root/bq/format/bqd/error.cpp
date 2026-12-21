#include <bq/format/bqd/error.hpp>

std::error_category const& bq::format::bqd::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.bqd.read");
    return instance;
}

std::error_category const& bq::format::bqd::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.bqd.write");
    return instance;
}
