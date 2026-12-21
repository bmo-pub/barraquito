#include <bq/format/ubjson/error.hpp>

std::error_category const& bq::format::ubjson::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.ubjson.read");
    return instance;
}

std::error_category const& bq::format::ubjson::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.ubjson.write");
    return instance;
}
