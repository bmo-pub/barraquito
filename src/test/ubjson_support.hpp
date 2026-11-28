#pragma once

#include <bq/format/profile.hpp>
#include <bq/format/ubjson/read.hpp>
#include <bq/format/ubjson/write.hpp>

#include "binary_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::test::ubjson {

using binary::bytes;
using binary::hex;

// "Si<03>abc" -> the bytes 53 69 03 61 62 63: `<hh hh>` are bytes in hex.
inline std::string ub(std::string_view text) {
    std::string out;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] == '<') {
            auto const end = text.find('>', at);
            out += bytes(text.substr(at + 1, end - at - 1));
            at = end;
        } else {
            out.push_back(text[at]);
        }
    }
    return out;
}

template <class Tree, class Profile>
std::expected<Tree, bq::ubjson::read_error>
read(std::string_view data, bq::ubjson::read_options options, Profile profile) {
    auto direct = bq::ubjson::read<Tree>(data, profile, options);
    auto streamed =
        bq::ubjson::read<Tree>(input_only(std::as_bytes(std::span(data))), profile, options);
    BOOST_TEST((direct == streamed));
    if (!direct) {
        BOOST_TEST_MESSAGE("read fails: " << direct.error().code.message() << " at "
                                          << direct.error().offset);
    }
    return direct;
}

template <class Tree>
std::expected<Tree, bq::ubjson::read_error> read(std::string_view data,
                                                 bq::ubjson::read_options options = {}) {
    return read<Tree>(data, options, bq::format::native);
}

template <class Tree>
bool reads_as(std::string_view data, Tree const& expected, bq::ubjson::read_options options = {}) {
    auto const result = read<Tree>(data, options);
    return result.has_value() && *result == expected;
}

template <class Tree>
bool fails_at(std::string_view data, bq::ubjson::read_errc errc, std::size_t offset,
              bq::ubjson::read_options options = {}) {
    auto const result = read<Tree>(data, options);
    return !result.has_value() && result.error() == bq::ubjson::read_error{{errc, offset}};
}

template <class Profile>
constexpr Profile const& profile_value() noexcept {
    if constexpr (std::same_as<Profile, bq::format::interop_t>) {
        return bq::format::interop;
    } else {
        return bq::format::native;
    }
}

template <class Profile = bq::format::native_t, class Tree>
std::expected<std::vector<std::byte>, bq::ubjson::write_error>
write_bytes(Tree const& tree, bq::ubjson::optimization style = bq::ubjson::optimization::count) {
    std::vector<std::byte> out;
    auto const result = bq::ubjson::write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel),
        profile_value<Profile>(), {.optimization = style});
    if (!result) {
        BOOST_TEST_MESSAGE("write fails: " << result.error().code.message());
        return std::unexpected(result.error());
    }
    return out;
}

template <class Profile = bq::format::native_t, class Tree>
std::string written_hex(Tree const& tree,
                        bq::ubjson::optimization style = bq::ubjson::optimization::count) {
    auto const out = write_bytes<Profile>(tree, style);
    return out ? hex(*out) : "fails";
}

// The written bytes as a string, for cases with ASCII markers.
template <class Profile = bq::format::native_t, class Tree>
std::string written(Tree const& tree,
                    bq::ubjson::optimization style = bq::ubjson::optimization::count) {
    auto const out = write_bytes<Profile>(tree, style);
    return out ? std::string(binary::text_of(*out)) : "fails";
}

template <class Tree>
std::expected<Tree, bq::ubjson::read_error> interop_read(std::string_view data,
                                                         bq::ubjson::read_options options = {}) {
    return read<Tree>(data, options, bq::format::interop);
}

template <class Tree>
bool interop_reads_as(std::string_view data, Tree const& expected,
                      bq::ubjson::read_options options = {}) {
    auto const result = interop_read<Tree>(data, options);
    return result.has_value() && *result == expected;
}

// The bytes read with Interop and written back are the same bytes.
template <class Tree>
bool interop_round_trips(std::string_view data,
                         bq::ubjson::optimization style = bq::ubjson::optimization::count) {
    auto const tree = interop_read<Tree>(data);
    if (!tree) {
        return false;
    }
    auto const written = written_hex<bq::format::interop_t>(*tree, style);
    auto const expected = hex(std::as_bytes(std::span(data)));
    if (written != expected) {
        BOOST_TEST_MESSAGE("written " << written << ", expected " << expected);
        return false;
    }
    return true;
}

template <class Tree>
void const* interop_write_fails_at(Tree const& tree) {
    auto const out = write_bytes<bq::format::interop_t>(tree);
    if (out || out.error().code != bq::ubjson::write_errc::invalid_value) {
        return nullptr;
    }
    return out.error().tree;
}

} // namespace bq::test::ubjson
