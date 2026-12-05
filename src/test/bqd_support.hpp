#pragma once

#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>

#include "binary_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::test {

inline constexpr std::size_t KiB = 1024;
inline constexpr std::size_t MiB = 1024 * KiB;

// "^<02>a" -> the bytes 5E 02 61: `<hh hh>` are bytes in hex.
inline std::string bqd(std::string_view text) {
    std::string out;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] == '<') {
            auto const end = text.find('>', at);
            out += binary::bytes(text.substr(at + 1, end - at - 1));
            at = end;
        } else {
            out.push_back(text[at]);
        }
    }
    return out;
}

// The differential check: `bq::bqd.view` gives the same Document, or the same error, as a read.
template <class Tree>
void check_view_matches_read(std::span<std::byte const> input,
                             std::expected<Tree, bq::format::bqd::read_error> const& read,
                             bq::format::bqd::read_options const& options = {}) {
    auto const view = bq::bqd.view(input, options);
    BOOST_TEST_REQUIRE(view.has_value() == read.has_value());
    if (read) {
        BOOST_TEST((Tree(*view) == *read));
    } else {
        BOOST_TEST((view.error().code == read.error().code));
        BOOST_TEST(view.error().offset == read.error().offset);
    }
}

// The Documents of `src/bench/bqd_bench.cpp`'s shapes, for any `document` Tree.
namespace bqd_shapes {

inline std::string random_bytes(std::size_t size, std::uint64_t seed) {
    std::string result(size, '\0');
    std::uint64_t state = seed * 0x9E3779B97F4A7C15u + 1;
    for (std::size_t i = 0; i < size; i += 8) {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        std::memcpy(result.data() + i, &state, std::min<std::size_t>(8, size - i));
    }
    return result;
}

template <class Tree>
Tree& add(Tree& node, std::string_view key, std::string_view payload = {}) {
    auto& child = node.children().emplace_back(key).second;
    child.payload().assign_range(std::as_bytes(std::span(payload)));
    return child;
}

template <class Tree>
Tree blobs(std::size_t count, std::size_t size) {
    Tree root;
    for (std::size_t i = 0; i < count; ++i) {
        add(root, "blob" + std::to_string(i), random_bytes(size, i));
    }
    return root;
}

template <class Tree>
Tree tiny() {
    Tree root;
    add(root, "id", "42");
    return root;
}

template <class Tree>
Tree small() {
    Tree root;
    add(root, "name", "barraquito");
    add(root, "version", "1.4.2");
    auto& server = add(root, "server");
    add(server, "host", "localhost");
    add(server, "port", "8080");
    add(root, "tag", "fast");
    add(root, "tag", "small");
    return root;
}

template <class Tree>
Tree wide(std::size_t count) {
    Tree root;
    for (std::size_t i = 0; i < count; ++i) {
        add(root, "", std::to_string(i * 7919 % 100000));
    }
    return root;
}

template <class Tree>
Tree records(std::size_t count) {
    static constexpr std::array<std::string_view, 8> fields = {"id",   "name",  "email",  "age",
                                                               "city", "score", "active", "joined"};
    Tree root;
    for (std::size_t i = 0; i < count; ++i) {
        auto& record = add(root, "");
        for (std::size_t f = 0; f < fields.size(); ++f) {
            add(record, fields[f], std::to_string(i * 31 + f));
        }
    }
    return root;
}

template <class Tree>
void fill_tree(Tree& node, std::size_t fanout, std::size_t depth, std::size_t& counter) {
    for (std::size_t i = 0; i < fanout; ++i) {
        std::string const key(1, static_cast<char>('a' + i));
        if (depth == 1) {
            add(node, key, std::to_string(counter++));
        } else {
            fill_tree(add(node, key), fanout, depth - 1, counter);
        }
    }
}

template <class Tree>
Tree tree_of(std::size_t fanout, std::size_t depth) {
    Tree root;
    std::size_t counter = 0;
    fill_tree(root, fanout, depth, counter);
    return root;
}

template <class Tree>
Tree chain(std::size_t depth) {
    Tree root;
    Tree* node = &root;
    for (std::size_t level = 0; level < depth; ++level) {
        node = &add(*node, "next", std::to_string(level));
    }
    return root;
}

template <class Tree>
struct shape {
    std::string_view name;
    std::function<Tree()> build;
};

template <class Tree>
std::vector<shape<Tree>> all() {
    return {
        {"blob-1KiB", [] { return blobs<Tree>(1, 1 * KiB); }},
        {"blob-64KiB", [] { return blobs<Tree>(1, 64 * KiB); }},
        {"blob-1MiB", [] { return blobs<Tree>(1, 1 * MiB); }},
        {"blob-16MiB", [] { return blobs<Tree>(1, 16 * MiB); }},
        {"blob-64MiB", [] { return blobs<Tree>(1, 64 * MiB); }},
        {"blobs-8x1MiB", [] { return blobs<Tree>(8, 1 * MiB); }},
        {"tiny", tiny<Tree>},
        {"small", small<Tree>},
        {"wide-64Ki", [] { return wide<Tree>(64 * 1024); }},
        {"records-16Ki", [] { return records<Tree>(16 * 1024); }},
        {"tree-8^6", [] { return tree_of<Tree>(8, 6); }},
        {"chain-60", [] { return chain<Tree>(60); }},
    };
}

} // namespace bqd_shapes

} // namespace bq::test
