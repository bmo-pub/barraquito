#include <bq/format/bson/error.hpp>

std::error_category const& bq::format::bson::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.bson.read");
    return instance;
}

std::error_category const& bq::format::bson::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.bson.write");
    return instance;
}
