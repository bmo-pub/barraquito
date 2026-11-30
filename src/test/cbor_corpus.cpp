#include <bq/doc.hpp>
#include <bq/format/annotation.hpp>
#include <bq/format/cbor.hpp>
#include <bq/format/profile.hpp>
#include <bq/make_tree.hpp>

#include "cbor_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;

constexpr auto interop = bq::profile::interop;

// cbor-wg/cbor-test-vectors, https://github.com/cbor-wg/cbor-test-vectors. BSD-2-Clause.
// Each `.cbor` file is the binary twin of its `.edn` file: a map with `title`, optional `fail` and
// `tests`; each test is a map with `description`, `encoded`, optional `decoded` and optional
// `roundtrip` (absent means true).
std::filesystem::path const tests_root =
    std::filesystem::path(BQ_CORPUS_CBOR_TEST_VECTORS) / "tests";

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The corpus files are split into tests with this walker, not with the Interop reader:
// `rfc8949/good` has array and map Keys, which the Interop reader rejects for the whole file.
struct item_head {
    unsigned major;
    std::uint64_t argument;
    bool indefinite;
    std::size_t end;
};

item_head head_at(std::string_view data, std::size_t at) {
    BOOST_TEST_REQUIRE(at < data.size());
    auto const lead = static_cast<unsigned char>(data[at]);
    item_head head{static_cast<unsigned>(lead >> 5), lead & 0x1Fu, false, at + 1};
    if (head.argument == 31) {
        head.indefinite = true;
        head.argument = 0;
    } else if (head.argument >= 24) {
        auto const width = std::size_t{1} << (head.argument - 24);
        BOOST_TEST_REQUIRE(head.end + width <= data.size());
        head.argument = 0;
        for (std::size_t i = 0; i < width; ++i) {
            head.argument = head.argument << 8 | static_cast<unsigned char>(data[head.end + i]);
        }
        head.end += width;
    }
    return head;
}

bool is_break(std::string_view data, std::size_t at) {
    return at < data.size() && static_cast<unsigned char>(data[at]) == 0xFF;
}

std::size_t item_end(std::string_view data, std::size_t at) {
    auto const head = head_at(data, at);
    auto end = head.end;
    switch (head.major) {
    case 2:
    case 3:
        if (!head.indefinite) {
            return end + head.argument;
        }
        break;
    case 4:
    case 5:
        if (!head.indefinite) {
            auto const items = head.major == 4 ? head.argument : 2 * head.argument;
            for (std::uint64_t i = 0; i < items; ++i) {
                end = item_end(data, end);
            }
            return end;
        }
        break;
    case 6:
        return item_end(data, end);
    default:
        return end;
    }
    while (!is_break(data, end)) {
        end = item_end(data, end);
    }
    return end + 1;
}

std::string_view item_at(std::string_view data, std::size_t at) {
    return data.substr(at, item_end(data, at) - at);
}

std::string_view definite_string(std::string_view item) {
    auto const head = head_at(item, 0);
    BOOST_TEST_REQUIRE(!head.indefinite);
    return item.substr(head.end, head.argument);
}

// The Entries of a definite map with text Keys, in order.
std::vector<std::pair<std::string_view, std::string_view>> map_entries(std::string_view item) {
    auto const head = head_at(item, 0);
    BOOST_TEST_REQUIRE((head.major == 5 && !head.indefinite));
    std::vector<std::pair<std::string_view, std::string_view>> entries;
    auto at = head.end;
    for (std::uint64_t i = 0; i < head.argument; ++i) {
        auto const key = item_at(item, at);
        auto const value = item_at(item, at + key.size());
        entries.emplace_back(definite_string(key), value);
        at += key.size() + value.size();
    }
    return entries;
}

std::vector<std::string_view> array_elements(std::string_view item) {
    auto const head = head_at(item, 0);
    BOOST_TEST_REQUIRE((head.major == 4 && !head.indefinite));
    std::vector<std::string_view> elements;
    auto at = head.end;
    for (std::uint64_t i = 0; i < head.argument; ++i) {
        elements.push_back(item_at(item, at));
        at += elements.back().size();
    }
    return elements;
}

std::optional<std::string_view>
value_of(std::vector<std::pair<std::string_view, std::string_view>> const& entries,
         std::string_view key) {
    for (auto const& [name, value] : entries) {
        if (name == key) {
            return value;
        }
    }
    return std::nullopt;
}

struct corpus_test {
    std::string description;
    std::string_view encoded;
    std::optional<std::string_view> decoded;
    bool roundtrip;
};

struct corpus_file {
    std::string data;
    bool fail;
    std::vector<corpus_test> tests;
};

corpus_file load(std::filesystem::path const& path) {
    corpus_file file{contents(path), false, {}};
    std::string_view const data = file.data;
    BOOST_TEST_REQUIRE(item_end(data, 0) == data.size(), path.string());
    auto const entries = map_entries(data);
    file.fail = value_of(entries, "fail") == "\xF5"sv;
    auto const tests = value_of(entries, "tests");
    BOOST_TEST_REQUIRE(tests.has_value());
    for (auto const element : array_elements(*tests)) {
        auto const test = map_entries(element);
        auto const description = value_of(test, "description");
        auto const encoded = value_of(test, "encoded");
        BOOST_TEST_REQUIRE((description.has_value() && encoded.has_value()));
        file.tests.push_back({std::string(definite_string(*description)), definite_string(*encoded),
                              value_of(test, "decoded"), value_of(test, "roundtrip") != "\xF4"sv});
    }
    return file;
}

// The parser and the Tree recurse once per level (doc/tree.md).
constexpr bq::format::cbor::read_options corpus_options{.max_depth = 1000};

std::expected<bq::doc, bq::format::cbor::read_error> interop_read(std::string_view data) {
    return bq::test::cbor::interop_read<bq::doc>(data, corpus_options);
}

using skip_list = std::map<std::string, std::string_view, std::less<>>;

// Tests by `<folder>/<file> #<position from 1>`, each with its reason. `read_skipped` tests are not
// checked; `write_skipped` tests are read and compared, but not written back.
constexpr std::string_view structured_key = "array and map Keys are `unsupported_key`";
constexpr std::string_view well_formed = "well-formed but invalid input reads (spec, Errors)";
constexpr std::string_view nan_payload =
    "NaN payloads are not kept; the writer writes the quiet NaN of the width";

skip_list const read_skipped = {
    {"rfc8949/good #84", structured_key}, // Map: interesting keys
    {"rfc8949/good #86", structured_key}, // map: deeply-nested key
    {"rfc8949/bad #22", well_formed},     // utf8: invalid utf8
    {"rfc8949/bad #46", well_formed},     // date: unexpected object instead of offset
    {"rfc8949/bad #47", well_formed},     // date: unexpected object instead of string
};

skip_list const write_skipped = {
    {"spike/spike #735", nan_payload},  {"spike/spike #736", nan_payload},
    {"spike/spike #737", nan_payload},  {"spike/spike #755", nan_payload},
    {"spike/spike #756", nan_payload},  {"spike/spike #757", nan_payload},
    {"spike/spike #758", nan_payload},  {"spike/spike #816", nan_payload},
    {"spike/spike #817", nan_payload},  {"spike/spike #818", nan_payload},
    {"spike/spike #859", nan_payload},  {"spike/spike #861", nan_payload},
    {"spike/spike #862", nan_payload},  {"spike/spike #1031", nan_payload},
    {"spike/spike #1034", nan_payload}, {"spike/spike #1037", nan_payload},
    {"spike/spike #1158", nan_payload}, {"spike/spike #1162", nan_payload},
    {"spike/spike #1165", nan_payload},
};

std::string_view text_of(bq::doc const& tree) {
    return {reinterpret_cast<char const*>(tree.payload().data()), tree.payload().size()};
}

bool is_integer_type(std::string_view type) {
    return type == "int" || type == "bignum" || type.starts_with("uint") ||
           type.starts_with("nint");
}

bool is_float_type(std::string_view type) {
    return type.starts_with("float");
}

// The value of a float Typed Value, from the bytes the Interop writer gives for it.
double float_value(std::string_view type, std::string_view text) {
    auto const written =
        bq::test::cbor::interop_write_bytes(bq::make_doc({{bq::self, text}, {"$bq:t", type}}));
    BOOST_TEST_REQUIRE(written.has_value());
    std::uint64_t bits = 0;
    for (auto const byte : std::span(*written).subspan(1)) {
        bits = bits << 8 | std::to_integer<std::uint64_t>(byte);
    }
    if (written->size() == 9) {
        return std::bit_cast<double>(bits);
    }
    if (written->size() == 5) {
        return std::bit_cast<float>(static_cast<std::uint32_t>(bits));
    }
    auto const exponent = static_cast<int>(bits >> 10 & 0x1F);
    auto const fraction = static_cast<double>(bits & 0x3FF);
    auto const magnitude = exponent == 0    ? std::ldexp(fraction, -24)
                           : exponent == 31 ? (fraction == 0 ? INFINITY : NAN)
                                            : std::ldexp(fraction + 1024, exponent - 25);
    return bits >> 15 != 0 ? -magnitude : magnitude;
}

// `type` and `text` with integer and float widths dropped: `int` or `float` and the value.
std::string width_free(std::string_view type, std::string_view text) {
    if (is_integer_type(type)) {
        return "int:" + std::string(text);
    }
    if (is_float_type(type)) {
        auto const value = float_value(type, text);
        if (std::isnan(value)) {
            return "float:nan";
        }
        std::array<char, 32> buffer{};
        auto const end = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value).ptr;
        return "float:" + std::string(buffer.data(), end);
    }
    return std::string(type) + ":" + std::string(text);
}

std::string width_free_key(std::string_view key) {
    if (!key.starts_with("$bq:(")) {
        return std::string(key);
    }
    auto const close = key.find(')');
    return "$bq:(" + width_free(key.substr(5, close - 5), key.substr(close + 1));
}

// The Document as text, with integer and float widths dropped, so that Documents read from
// `encoded` and from `decoded` in another width compare equal.
std::string width_free_text(bq::doc const& tree) {
    std::string text;
    if (bq::annotation::kind(tree) == bq::annotation::node_kind::scalar) {
        auto const type = bq::annotation::qualifier(tree);
        text = "(" + width_free(type, text_of(tree)) + ")";
    } else {
        text = std::string(text_of(tree));
    }
    text += "{";
    for (auto const& [key, child] : tree.children()) {
        if (key == "$bq:t") {
            continue;
        }
        text += width_free_key(key) + ": " + width_free_text(child) + ", ";
    }
    return text + "}";
}

void check_test(corpus_test const& test, bool fail, bool write) {
    if (fail) {
        BOOST_TEST(!bq::cbor.read<bq::doc>(test.encoded, interop, corpus_options).has_value());
        BOOST_TEST(!bq::cbor
                        .read<bq::doc>(bq::test::input_only(std::as_bytes(std::span(test.encoded))),
                                       interop, corpus_options)
                        .has_value());
        return;
    }
    auto const read = interop_read(test.encoded);
    BOOST_TEST(read.has_value());
    BOOST_TEST(test.decoded.has_value());
    if (!read || !test.decoded) {
        return;
    }
    auto const decoded = interop_read(*test.decoded);
    BOOST_TEST(decoded.has_value());
    if (!decoded) {
        return;
    }
    if (test.roundtrip) {
        BOOST_TEST((*read == *decoded));
        if (write) {
            BOOST_TEST(bq::test::cbor::interop_written_hex(*read) ==
                       bq::test::cbor::hex(std::as_bytes(std::span(test.encoded))));
        }
    } else {
        BOOST_TEST(width_free_text(*read) == width_free_text(*decoded));
    }
}

std::size_t skips_in(skip_list const& skipped, std::string_view file) {
    auto const prefix = std::string(file) + " #";
    return static_cast<std::size_t>(std::ranges::count_if(
        skipped, [&](auto const& skip) { return skip.first.starts_with(prefix); }));
}

// Checks the tests of the files and returns their count. Every skipped test of the files must be
// found, so that the count stays exact.
std::size_t check_files(std::initializer_list<std::string_view> names) {
    std::size_t count = 0;
    std::size_t skips_found = 0;
    std::size_t skips_listed = 0;
    for (auto const name : names) {
        skips_listed += skips_in(read_skipped, name) + skips_in(write_skipped, name);
        auto const file = load(tests_root / (std::string(name) + ".cbor"));
        count += file.tests.size();
        for (std::size_t at = 0; at < file.tests.size(); ++at) {
            auto const& test = file.tests[at];
            auto const test_name = std::string(name) + " #" + std::to_string(at + 1);
            auto const read = !read_skipped.contains(test_name);
            auto const write = !write_skipped.contains(test_name);
            skips_found += (read ? 0 : 1) + (write ? 0 : 1);
            if (read) {
                BOOST_TEST_CONTEXT(test_name << ": " << test.description) {
                    check_test(test, file.fail, write);
                }
            }
        }
    }
    BOOST_TEST(skips_found == skips_listed, "every skipped test must be found");
    return count;
}

} // namespace

BOOST_AUTO_TEST_SUITE(cbor_corpus)

BOOST_AUTO_TEST_CASE(rfc8949_appendix_a_tests_read_to_their_decoded_documents_and_write_back) {
    auto const count =
        check_files({"rfc8949-appendixA/mt0", "rfc8949-appendixA/mt1", "rfc8949-appendixA/mt2",
                     "rfc8949-appendixA/mt3", "rfc8949-appendixA/mt4", "rfc8949-appendixA/mt5",
                     "rfc8949-appendixA/mt6", "rfc8949-appendixA/mt7-float",
                     "rfc8949-appendixA/mt7-simple", "rfc8949-appendixA/streaming"});
    BOOST_TEST(count == 81u, "dep/cbor-test-vectors must be at 7e84843");
}

BOOST_AUTO_TEST_CASE(rfc8949_good_tests_read_to_their_decoded_documents_and_write_back) {
    BOOST_TEST(check_files({"rfc8949/good"}) == 88u, "dep/cbor-test-vectors must be at 7e84843");
}

BOOST_AUTO_TEST_CASE(rfc8949_bad_tests_fail_to_read) {
    BOOST_TEST(check_files({"rfc8949/bad"}) == 47u, "dep/cbor-test-vectors must be at 7e84843");
}

BOOST_AUTO_TEST_CASE(spike_tests_read_to_their_decoded_documents_and_write_back) {
    BOOST_TEST(check_files({"spike/spike"}) == 1165u, "dep/cbor-test-vectors must be at 7e84843");
}

BOOST_AUTO_TEST_SUITE_END()
