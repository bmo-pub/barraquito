#include <bq/format/msgpack/error.hpp>

std::error_category const& bq::format::msgpack::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.msgpack.read");
    return instance;
}

std::error_category const& bq::format::msgpack::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.msgpack.write");
    return instance;
}
