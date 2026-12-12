#pragma once

#include <bq/format/msgpack.hpp>
#include <bq/format/profile.hpp>

#include "binary_support.hpp"
#include "format_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <expected>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::test::msgpack {

using binary::bytes;
using binary::hex;

template <class Tree, class Profile>
std::expected<Tree, bq::format::msgpack::read_error>
read(std::string_view data, bq::format::msgpack::read_options options, Profile profile) {
    auto direct = read_direct_and_streamed<Tree>(bq::msgpack, std::as_bytes(std::span(data)),
                                                 profile, options);
    if (!direct) {
        BOOST_TEST_MESSAGE("read fails: " << direct.error().code.message() << " at "
                                          << direct.error().offset);
    }
    return direct;
}

template <class Tree>
std::expected<Tree, bq::format::msgpack::read_error>
read(std::string_view data, bq::format::msgpack::read_options options = {}) {
    return read<Tree>(data, options, bq::profile::native);
}

template <class Tree>
bool reads_as(std::string_view data, Tree const& expected,
              bq::format::msgpack::read_options options = {}) {
    auto const result = read<Tree>(data, options);
    return result.has_value() && *result == expected;
}

template <class Tree>
bool fails_at(std::string_view data, bq::format::msgpack::read_errc errc, std::size_t offset,
              bq::format::msgpack::read_options options = {}) {
    auto const result = read<Tree>(data, options);
    return !result.has_value() && result.error() == bq::format::msgpack::read_error{errc, offset};
}

template <class Tree>
std::expected<std::vector<std::byte>, bq::format::msgpack::write_error>
write_bytes(Tree const& tree, bq::format::msgpack::write_options const& options = {}) {
    std::vector<std::byte> out;
    auto const result = bq::msgpack.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel), options);
    if (!result) {
        return std::unexpected(result.error());
    }
    return out;
}

template <class Tree>
std::string written_hex(Tree const& tree, bq::format::msgpack::write_options const& options = {}) {
    auto const out = write_bytes(tree, options);
    BOOST_TEST_REQUIRE(out.has_value());
    return hex(*out);
}

template <class Tree>
std::expected<Tree, bq::format::msgpack::read_error>
interop_read(std::string_view data, bq::format::msgpack::read_options options = {}) {
    return read<Tree>(data, options, bq::profile::interop);
}

template <class Tree>
bool interop_reads_as(std::string_view data, Tree const& expected,
                      bq::format::msgpack::read_options options = {}) {
    auto const result = interop_read<Tree>(data, options);
    return result.has_value() && *result == expected;
}

template <class Tree>
std::expected<std::vector<std::byte>, bq::format::msgpack::write_error>
interop_write_bytes(Tree const& tree) {
    std::vector<std::byte> out;
    auto const result = bq::msgpack.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel),
        bq::profile::interop);
    if (!result) {
        return std::unexpected(result.error());
    }
    return out;
}

template <class Tree>
std::string interop_written_hex(Tree const& tree) {
    auto const out = interop_write_bytes(tree);
    if (!out) {
        BOOST_TEST_MESSAGE("write fails: " << out.error().code.message());
        return "fails";
    }
    return hex(*out);
}

// The bytes read with Interop and written back are the same bytes.
template <class Tree>
bool interop_round_trips(std::string_view data) {
    auto const tree = interop_read<Tree>(data);
    if (!tree) {
        return false;
    }
    auto const written = interop_written_hex(*tree);
    auto const expected = hex(std::as_bytes(std::span(data)));
    if (written != expected) {
        BOOST_TEST_MESSAGE("written " << written << ", expected " << expected);
        return false;
    }
    return true;
}

template <class Tree>
void const* interop_write_fails_at(Tree const& tree) {
    auto const out = interop_write_bytes(tree);
    if (out || out.error().code != bq::format::msgpack::write_errc::invalid_value) {
        return nullptr;
    }
    return out.error().tree;
}

} // namespace bq::test::msgpack
