#include <bq/doc.hpp>
#include <bq/format/detail/events.hpp>
#include <bq/format/detail/walker.hpp>
#include <bq/format/json/detail/text_check.hpp>
#include <bq/make_tree.hpp>

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::detail::object_format::token_kind;

struct recording_sink {
    std::vector<std::string> events;

    bool begin_mapping() { return log("{"); }
    bool end_mapping() { return log("}"); }
    bool begin_sequence() { return log("["); }
    bool end_sequence() { return log("]"); }

    template <class R>
    bool member_name(R&& name) {
        return log("name " + std::ranges::to<std::string>(name));
    }

    bool binary_name(std::span<std::byte const> name) { return log("binary_name " + text(name)); }
    bool scalar(token_kind, std::string_view text) { return log("scalar " + std::string(text)); }
    bool bytes(std::span<std::byte const> data) { return log("bytes " + text(data)); }

private:
    static std::string text(std::span<std::byte const> data) {
        return {reinterpret_cast<char const*>(data.data()), data.size()};
    }

    bool log(std::string event) {
        events.push_back(std::move(event));
        return true;
    }
};

std::vector<std::string> walked(bq::doc const& tree, std::size_t max_payload_text_size) {
    recording_sink sink;
    BOOST_TEST(bq::detail::object_format::walk(tree, sink, bq::detail::json::is_text,
                                               max_payload_text_size));
    return sink.events;
}

} // namespace

BOOST_AUTO_TEST_SUITE(format_walker)

BOOST_AUTO_TEST_CASE(text_up_to_the_size_limit_is_a_scalar_and_longer_text_is_bytes) {
    auto const tree = bq::make_tree<bq::doc>({{"short", "abcd"}, {"long", "abcde"}});
    BOOST_TEST(walked(tree, 4) == (std::vector<std::string>{"{", "name short", "scalar abcd",
                                                            "name long", "bytes abcde", "}"}));
    BOOST_TEST(walked(tree, 5) == (std::vector<std::string>{"{", "name short", "scalar abcd",
                                                            "name long", "scalar abcde", "}"}));
}

BOOST_AUTO_TEST_CASE(the_size_limit_does_not_apply_to_keys) {
    auto const tree = bq::make_tree<bq::doc>({{"abcde", "x"}});
    BOOST_TEST(walked(tree, 1) == (std::vector<std::string>{"{", "name abcde", "scalar x", "}"}));
}

BOOST_AUTO_TEST_SUITE_END()
