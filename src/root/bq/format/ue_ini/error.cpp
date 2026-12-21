#include <bq/format/ue_ini/error.hpp>

std::error_category const& bq::format::ue_ini::category(read_errc) noexcept {
    static format::detail::described_category<read_errc> const instance("bq.ue_ini.read");
    return instance;
}

std::error_category const& bq::format::ue_ini::category(write_errc) noexcept {
    static format::detail::described_category<write_errc> const instance("bq.ue_ini.write");
    return instance;
}
