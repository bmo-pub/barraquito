#include <bq/doc.hpp>
#include <bq/format/json/read.hpp>
#include <bq/format/msgpack/read.hpp>
#include <bq/format/msgpack/write.hpp>
#include <bq/format/profile.hpp>

#include "msgpack_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;

// kawanet/msgpack-test-suite, https://github.com/kawanet/msgpack-test-suite. MIT License.
// `dist/msgpack-test-suite.json` maps each group file name to its values; each value lists its
// encodings in `msgpack` as hex bytes joined by `-`, the first one the shortest.
std::filesystem::path const suite_path =
    std::filesystem::path(BQ_CORPUS_MSGPACK_TEST_SUITE) / "dist" / "msgpack-test-suite.json";

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string_view text_of(bq::doc const& tree) {
    return {reinterpret_cast<char const*>(tree.payload().data()), tree.payload().size()};
}

struct corpus_value {
    std::string name;
    std::vector<std::string> encodings;
};

std::vector<corpus_value> load() {
    auto const suite = bq::json::read<bq::doc>(contents(suite_path));
    BOOST_TEST_REQUIRE(suite.has_value(), suite_path.string());
    std::vector<corpus_value> values;
    for (auto const& [group, cases] : suite->children()) {
        std::size_t position = 0;
        for (auto const& [ignored, value] : cases.children()) {
            auto const msgpack = value.children().find("msgpack"sv);
            BOOST_TEST_REQUIRE((msgpack != value.children().end()));
            corpus_value entry{std::string(group) + " #" + std::to_string(++position), {}};
            for (auto const& [unused, encoding] : msgpack->second.children()) {
                std::string hex(text_of(encoding));
                std::ranges::replace(hex, '-', ' ');
                entry.encodings.push_back(bq::test::msgpack::bytes(hex));
            }
            values.push_back(std::move(entry));
        }
    }
    return values;
}

std::string hex_of(std::string_view data) {
    return bq::test::msgpack::hex(std::as_bytes(std::span(data)));
}

using skip_list = std::map<std::string, std::string_view, std::less<>>;

// Values by `<group> #<position from 1>`, each with its reason. A skipped value's encodings still
// read and round trip, but need not read to one Document.
constexpr std::string_view scientific_float32 =
    "the float32 encoding folds to 2.8147498e+14: the shortest float text is scientific";

skip_list const native_skipped = {
    {"23.number-bignum.yaml #3", scientific_float32}, // 281474976710656
    {"23.number-bignum.yaml #4", scientific_float32}, // -281474976710656
};

// Groups whose Interop round trip keeps the input bytes (integer and float widths are kept); the
// other groups write the first encoding (non-shortest length heads are not kept, ADR 0024).
bool keeps_input(std::string_view name) {
    return name.starts_with("10.") || name.starts_with("11.") || name.starts_with("20.") ||
           name.starts_with("21.") || name.starts_with("22.") || name.starts_with("23.") ||
           name.starts_with("50.");
}

void check_native(corpus_value const& value, bool same_document) {
    auto const first = bq::test::msgpack::read<bq::doc>(value.encodings.front());
    BOOST_TEST_REQUIRE(first.has_value());
    for (auto const& encoding : value.encodings) {
        BOOST_TEST_CONTEXT(hex_of(encoding)) {
            auto const read = bq::test::msgpack::read<bq::doc>(encoding);
            BOOST_TEST(read.has_value());
            if (!read) {
                continue;
            }
            if (same_document) {
                BOOST_TEST((*read == *first));
            }
            auto const written = bq::test::msgpack::write_bytes(*read);
            BOOST_TEST(written.has_value());
            if (!written) {
                continue;
            }
            auto const reread = bq::test::msgpack::read<bq::doc>(
                std::string_view(reinterpret_cast<char const*>(written->data()), written->size()));
            BOOST_TEST((reread.has_value() && *reread == *read));
        }
    }
}

void check_interop(corpus_value const& value) {
    for (auto const& encoding : value.encodings) {
        BOOST_TEST_CONTEXT(hex_of(encoding)) {
            auto const read = bq::test::msgpack::interop_read<bq::doc>(encoding);
            BOOST_TEST(read.has_value());
            if (!read) {
                continue;
            }
            auto const& expected = keeps_input(value.name) ? encoding : value.encodings.front();
            BOOST_TEST(bq::test::msgpack::interop_written_hex(*read) == hex_of(expected));
        }
    }
}

std::size_t encodings_in(std::vector<corpus_value> const& values) {
    std::size_t count = 0;
    for (auto const& value : values) {
        count += value.encodings.size();
    }
    return count;
}

} // namespace

BOOST_AUTO_TEST_SUITE(msgpack_corpus)

BOOST_AUTO_TEST_CASE(native_reads_every_encoding_of_a_value_to_one_document_that_round_trips) {
    auto const values = load();
    BOOST_TEST_REQUIRE(values.size() == 85u, "dep/msgpack-test-suite must be at e04f6ed");
    BOOST_TEST_REQUIRE(encodings_in(values) == 233u, "dep/msgpack-test-suite must be at e04f6ed");
    std::size_t skips_found = 0;
    for (auto const& value : values) {
        auto const same_document = !native_skipped.contains(value.name);
        skips_found += same_document ? 0 : 1;
        BOOST_TEST_CONTEXT(value.name) {
            check_native(value, same_document);
        }
    }
    BOOST_TEST(skips_found == native_skipped.size(), "every skipped value must be found");
}

BOOST_AUTO_TEST_CASE(interop_reads_every_encoding_and_writes_its_expected_bytes) {
    auto const values = load();
    BOOST_TEST_REQUIRE(values.size() == 85u, "dep/msgpack-test-suite must be at e04f6ed");
    for (auto const& value : values) {
        BOOST_TEST_CONTEXT(value.name) {
            check_interop(value);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
