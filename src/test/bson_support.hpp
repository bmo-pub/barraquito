#pragma once

#include <bq/format/bson/read.hpp>
#include <bq/format/bson/write.hpp>
#include <bq/format/profile.hpp>

#include "binary_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::test::bson {

using binary::bytes;
using binary::hex;

// The elements in hex, framed as a BSON document: the int32 size, the elements, 0x00.
inline std::string document(std::string_view elements_hex) {
    auto const elements = bytes(elements_hex);
    auto const size = static_cast<std::uint32_t>(elements.size() + 5);
    std::string out;
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<char>(size >> shift & 0xFF));
    }
    return out + elements + '\0';
}

template <class Tree, class Profile>
std::expected<Tree, bq::bson::read_error> read(std::string_view data,
                                               bq::bson::read_options options, Profile profile) {
    auto direct = bq::bson::read<Tree>(data, profile, options);
    auto streamed =
        bq::bson::read<Tree>(input_only(std::as_bytes(std::span(data))), profile, options);
    BOOST_TEST((direct == streamed));
    if (!direct) {
        BOOST_TEST_MESSAGE("read fails: " << direct.error().code.message() << " at "
                                          << direct.error().offset);
    }
    return direct;
}

template <class Tree>
std::expected<Tree, bq::bson::read_error> read(std::string_view data,
                                               bq::bson::read_options options = {}) {
    return read<Tree>(data, options, bq::format::native);
}

template <class Tree>
bool reads_as(std::string_view data, Tree const& expected, bq::bson::read_options options = {}) {
    auto const result = read<Tree>(data, options);
    return result.has_value() && *result == expected;
}

template <class Tree>
bool fails_at(std::string_view data, bq::bson::read_errc errc, std::size_t offset,
              bq::bson::read_options options = {}) {
    auto const result = read<Tree>(data, options);
    if (result) {
        return false;
    }
    if (result.error() != bq::bson::read_error{{errc, offset}}) {
        BOOST_TEST_MESSAGE("fails with " << result.error().code.message() << " at "
                                         << result.error().offset);
        return false;
    }
    return true;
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
std::expected<std::vector<std::byte>, bq::bson::write_error> write_bytes(Tree const& tree) {
    std::vector<std::byte> out;
    auto const result = bq::bson::write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel),
        profile_value<Profile>());
    if (!result) {
        BOOST_TEST_MESSAGE("write fails: " << result.error().code.message());
        return std::unexpected(result.error());
    }
    return out;
}

template <class Profile = bq::format::native_t, class Tree>
std::string written_hex(Tree const& tree) {
    auto const out = write_bytes<Profile>(tree);
    return out ? hex(*out) : "fails";
}

// The written bytes read back give the same Tree.
template <class Tree>
bool round_trips(Tree const& tree) {
    auto const out = write_bytes(tree);
    if (!out) {
        return false;
    }
    auto const back = read<Tree>(binary::text_of(*out));
    return back.has_value() && *back == tree;
}

template <class Tree>
std::expected<Tree, bq::bson::read_error> interop_read(std::string_view data,
                                                       bq::bson::read_options options = {}) {
    return read<Tree>(data, options, bq::format::interop);
}

template <class Tree>
bool interop_reads_as(std::string_view data, Tree const& expected,
                      bq::bson::read_options options = {}) {
    auto const result = interop_read<Tree>(data, options);
    return result.has_value() && *result == expected;
}

// The bytes read with Interop and written back are the same bytes.
template <class Tree>
bool interop_round_trips(std::string_view data) {
    auto const tree = interop_read<Tree>(data);
    if (!tree) {
        return false;
    }
    auto const written = written_hex<bq::format::interop_t>(*tree);
    auto const expected = hex(std::as_bytes(std::span(data)));
    if (written != expected) {
        BOOST_TEST_MESSAGE("written " << written << ", expected " << expected);
        return false;
    }
    return true;
}

// The failed Tree when the Interop write fails with `errc`, else nullptr.
template <class Tree>
void const*
interop_write_fails_at(Tree const& tree,
                       bq::bson::write_errc errc = bq::bson::write_errc::invalid_value) {
    auto const out = write_bytes<bq::format::interop_t>(tree);
    if (out || out.error().code != errc) {
        return nullptr;
    }
    return out.error().tree;
}

} // namespace bq::test::bson
