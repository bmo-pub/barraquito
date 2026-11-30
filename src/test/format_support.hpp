#pragma once

#include <bq/doc.hpp>
#include <bq/format/error.hpp>
#include <bq/format/profile.hpp>

#include "support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <array>
#include <concepts>
#include <system_error>
#include <utility>

namespace bq::test {

using documents = boost::mpl::list<bq::doc, pmr_doc>;

inline constexpr std::array all_conditions{
    bq::format::errc::syntax,       bq::format::errc::depth_limit, bq::format::errc::entry_limit,
    bq::format::errc::invalid_text, bq::format::errc::unsupported, bq::format::errc::invalid_value,
    bq::format::errc::sink_full};

inline bool matches_only(std::error_code const& code, bq::format::errc expected) {
    for (auto const other : all_conditions) {
        if ((code == other) != (other == expected)) {
            return false;
        }
    }
    return true;
}

inline bool matches_none(std::error_code const& code) {
    for (auto const other : all_conditions) {
        if (code == other) {
            return false;
        }
    }
    return true;
}

template <class Profile>
constexpr Profile const& profile_value() noexcept {
    if constexpr (std::same_as<Profile, bq::profile::interop_t>) {
        return bq::profile::interop;
    } else {
        return bq::profile::native;
    }
}

template <class Tree, class Format, class Input, class... Args>
auto read_direct_and_streamed(Format const& format, Input const& input, Args const&... args) {
    auto direct = format.template read<Tree>(input, args...);
    if constexpr (requires { format.template read<Tree>(input_only(input), args...); }) {
        auto streamed = format.template read<Tree>(input_only(input), args...);
        BOOST_TEST((direct == streamed));
    }
    return direct;
}

} // namespace bq::test
