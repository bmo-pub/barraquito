#include <bq/format/cbor/error.hpp>

std::error_category const& bq::format::cbor::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.cbor.read");
    return instance;
}

std::error_category const& bq::format::cbor::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.cbor.write");
    return instance;
}
