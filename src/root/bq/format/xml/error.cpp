#include <bq/format/xml/error.hpp>

std::error_category const& bq::format::xml::category(read_errc) noexcept {
    static format::detail::error_category<read_errc> const instance("bq.xml.read");
    return instance;
}

std::error_category const& bq::format::xml::category(write_errc) noexcept {
    static format::detail::error_category<write_errc> const instance("bq.xml.write");
    return instance;
}
