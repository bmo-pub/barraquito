#pragma once

#include <bq/doc.hpp>
#include <bq/format/ue_ini/read.hpp>
#include <bq/format/ue_ini/write.hpp>

#include "support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace bq::test::ue_ini {

using documents = boost::mpl::list<bq::doc, pmr_doc>;

inline std::vector<char32_t> code_points(std::string_view utf8) {
    std::vector<char32_t> points;
    for (std::size_t at = 0; at < utf8.size();) {
        auto const lead = static_cast<unsigned char>(utf8[at]);
        auto const size = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
        char32_t point = size == 1 ? lead : lead & (0x7F >> size);
        for (int i = 1; i < size; ++i) {
            point = (point << 6) | (static_cast<unsigned char>(utf8[at + i]) & 0x3F);
        }
        points.push_back(point);
        at += size;
    }
    return points;
}

// Adds the BOM.
inline std::string utf16(std::string_view utf8, std::endian order) {
    std::string bytes;
    auto const put = [&](std::uint16_t unit) {
        auto const high = static_cast<char>(unit >> 8);
        auto const low = static_cast<char>(unit & 0xFF);
        bytes += order == std::endian::little ? std::string{low, high} : std::string{high, low};
    };
    put(0xFEFF);
    for (char32_t const point : code_points(utf8)) {
        if (point < 0x10000) {
            put(static_cast<std::uint16_t>(point));
        } else {
            put(static_cast<std::uint16_t>(0xD800 + ((point - 0x10000) >> 10)));
            put(static_cast<std::uint16_t>(0xDC00 + ((point - 0x10000) & 0x3FF)));
        }
    }
    return bytes;
}

template <class Tree>
bool reads_as(std::string_view text, Tree const& expected) {
    auto const result = bq::ue_ini::read<Tree>(text);
    if (!result.has_value()) {
        BOOST_TEST_MESSAGE("read fails: " << result.error().code.message() << " at "
                                          << result.error().offset);
        return false;
    }
    return *result == expected;
}

template <class Tree>
std::expected<std::string, bq::ue_ini::write_error> write_text(Tree const& tree) {
    std::string text;
    auto const result = bq::ue_ini::write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel));
    if (!result) {
        return std::unexpected(result.error());
    }
    return text;
}

} // namespace bq::test::ue_ini
