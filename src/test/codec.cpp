#include <bq/doc.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <any>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <expected>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace bq {

template <class Tree>
    requires std::same_as<typename Tree::payload_type, std::vector<std::byte>>
auto encode_tree(Tree& target, int value) -> std::expected<void, conversion_failure> {
    target.payload().assign(sizeof value, std::byte{});
    std::memcpy(target.payload().data(), &value, sizeof value);
    return {};
}

} // namespace bq

namespace app {

inline constexpr auto invalid_text =
    std::unexpected(bq::conversion_failure{bq::conversion_reason::invalid_text});

inline constexpr auto out_of_range =
    std::unexpected(bq::conversion_failure{bq::conversion_reason::out_of_range});

using bq::test::tree_of;

struct cell {
    std::optional<int> number;

    friend bool operator==(cell const&, cell const&) = default;
};

template <tree_of<cell> Tree>
auto decode_tree(Tree const& source, bq::type_tag<int>)
    -> std::expected<int, bq::conversion_failure> {
    if (!source.payload().number) {
        return invalid_text;
    }
    return *source.payload().number;
}

template <class Tree>
    requires tree_of<Tree, cell> && std::is_lvalue_reference_v<Tree&&>
auto decode_tree(Tree&& source, bq::type_tag<int&>) -> std::expected<
    std::reference_wrapper<std::remove_reference_t<decltype(*source.payload().number)>>,
    bq::conversion_failure> {
    if (!source.payload().number) {
        return invalid_text;
    }
    return std::ref(*source.payload().number);
}

template <tree_of<cell> Tree>
auto decode_tree(Tree const& source, bq::type_tag<std::any>)
    -> std::expected<std::any, bq::conversion_failure> {
    if (!source.payload().number) {
        return invalid_text;
    }
    return std::any(*source.payload().number);
}

template <tree_of<cell> Tree>
auto encode_tree(Tree& target, int value) -> std::expected<void, bq::conversion_failure> {
    if (value < 0) {
        return out_of_range;
    }
    target.payload().number = value;
    return {};
}

struct child_count {
    std::size_t value;
};

template <tree_of<cell> Tree>
auto decode_tree(Tree const& source, bq::type_tag<child_count>)
    -> std::expected<child_count, bq::conversion_failure> {
    return child_count{bq::test::count(source.children())};
}

struct journal {
    std::vector<std::string> calls;
};

struct wrongly_decoded {};
struct wrongly_encoded {};
struct throwing {};
struct unsupported {};

template <tree_of<journal> Tree>
auto decode_tree(Tree const&, bq::type_tag<throwing>)
    -> std::expected<throwing, bq::conversion_failure> {
    throw std::runtime_error("throwing");
}

template <class Tree>
    requires tree_of<Tree, journal> && std::is_lvalue_reference_v<Tree&&>
auto decode_tree(Tree&&, bq::type_tag<throwing&>)
    -> std::expected<std::reference_wrapper<throwing const>, bq::conversion_failure> {
    throw std::runtime_error("throwing");
}

template <tree_of<journal> Tree>
wrongly_decoded decode_tree(Tree const&, bq::type_tag<wrongly_decoded>) {
    return {};
}

template <tree_of<journal> Tree>
auto encode_tree(Tree& target, int value) -> std::expected<void, bq::conversion_failure> {
    target.payload().calls.push_back("encoded");
    if (value < 0) {
        return out_of_range;
    }
    return {};
}

template <tree_of<journal> Tree>
auto encode_tree(Tree& target, throwing) -> std::expected<void, bq::conversion_failure> {
    target.payload().calls.push_back("encoded");
    throw std::runtime_error("throwing");
}

template <tree_of<journal> Tree>
std::expected<void, int> encode_tree(Tree&, wrongly_encoded) {
    return {};
}

template <tree_of<journal> Tree>
auto encode_tree(Tree& target, std::string const& value)
    -> std::expected<void, bq::conversion_failure> {
    target.payload().calls.push_back("copied " + value);
    return {};
}

template <tree_of<journal> Tree>
auto encode_tree(Tree& target, std::string&& value) -> std::expected<void, bq::conversion_failure> {
    target.payload().calls.push_back("moved " + std::move(value));
    return {};
}

struct fixed {
    explicit fixed(int) {}
};

template <tree_of<fixed> Tree>
auto encode_tree(Tree&, int) -> std::expected<void, bq::conversion_failure> {
    return {};
}

struct copy_counter {
    int value = 0;
    static inline int copies = 0;

    copy_counter() = default;
    copy_counter(copy_counter const& other) : value(other.value) { ++copies; }
    copy_counter(copy_counter&&) noexcept = default;
    copy_counter& operator=(copy_counter const&) = default;
    copy_counter& operator=(copy_counter&&) noexcept = default;
};

template <tree_of<copy_counter> Tree>
auto encode_tree(Tree& target, int value) -> std::expected<void, bq::conversion_failure> {
    target.payload().value = value;
    return {};
}

struct payload {
    std::string text;
};

struct text_view {
    std::string_view text;
};

template <class Tree>
    requires tree_of<Tree, payload> && std::is_lvalue_reference_v<Tree&&>
auto decode_tree(Tree&& source, bq::type_tag<text_view>)
    -> std::expected<text_view, bq::conversion_failure> {
    return text_view{source.payload().text};
}

template <class Tree>
    requires tree_of<Tree, payload> && (!std::is_reference_v<Tree>) && (!std::is_const_v<Tree>)
auto decode_tree(Tree&& source, bq::type_tag<std::string>)
    -> std::expected<std::string, bq::conversion_failure> {
    return std::move(source.payload().text);
}

} // namespace app

namespace {

using bq::test::fails_with;
using bq::test::has_reason;
using bq::test::keys_of;
using bq::test::readable_as;
using bq::test::readable_under_no_policy;
using bq::test::writable;

using cell_tree = bq::assoc_tree<std::string, app::cell>;

cell_tree make_cell_sample() {
    cell_tree root(app::cell{.number = 0});
    auto& net = root.children().emplace_back("net", cell_tree(app::cell{.number = 1})).second;
    net.children().emplace_back("timeout", cell_tree(app::cell{.number = 30}));
    root.children().emplace_back("blank", cell_tree());
    root.children().emplace_back("item", cell_tree(app::cell{.number = 10}));
    root.children().emplace_back("item", cell_tree(app::cell{.number = 11}));
    return root;
}

using text_tree = bq::assoc_tree<std::string, app::payload>;

text_tree make_text_sample() {
    text_tree root(app::payload{"root"});
    root.children().emplace_back("child", text_tree(app::payload{"child"}));
    return root;
}

using child_segment = bq::any_segment<std::string_view>;

template <class Tree, class T, class... Path>
constexpr bool readable_under_every_policy =
    readable_as<Tree, T, Path...> && readable_as<Tree, T, Path..., std::nullopt_t> &&
    readable_as<Tree, T, Path..., T>;

using journal_tree = bq::tree<app::journal>;

BOOST_AUTO_TEST_SUITE(codec)

BOOST_AUTO_TEST_CASE(required_root_read_returns_decoded_value) {
    cell_tree const t(app::cell{.number = 42});
    BOOST_TEST(t.as<int>() == 42);
}

BOOST_AUTO_TEST_CASE(required_read_throws_conversion_error_with_reason) {
    cell_tree const t;
    BOOST_CHECK_EXCEPTION(std::ignore = t.as<int>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::invalid_text));
    BOOST_CHECK_THROW(std::ignore = t.as<int>(), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(conversion_error_retains_its_reason_and_names_it) {
    std::pair<bq::conversion_reason, std::string> const named[] = {
        {bq::conversion_reason::incompatible_size, "incompatible_size"},
        {bq::conversion_reason::insufficient_alignment, "insufficient_alignment"},
        {bq::conversion_reason::invalid_text, "invalid_text"},
        {bq::conversion_reason::out_of_range, "out_of_range"},
        {bq::conversion_reason::missing_field, "missing_field"},
        {bq::conversion_reason::invalid_structure, "invalid_structure"},
        {static_cast<bq::conversion_reason>(9), "unknown"},
        {static_cast<bq::conversion_reason>(-1), "unknown"},
    };
    for (auto const& [reason, name] : named) {
        bq::conversion_error error(reason);
        BOOST_TEST((error.reason() == reason));
        BOOST_TEST(std::string(error.what()) == "bq::conversion_error: " + name);
        BOOST_TEST((bq::conversion_error(bq::conversion_failure{reason}).reason() == reason));
    }
}

BOOST_AUTO_TEST_CASE(reference_read_returns_the_payload_object) {
    cell_tree t(app::cell{.number = 1});
    int& number = t.as<int&>();
    number = 2;
    BOOST_TEST(&number == &*t.payload().number);
    BOOST_TEST(*t.payload().number == 2);
    static_assert(std::same_as<decltype(t.as<int&>()), int&>);
    static_assert(std::same_as<decltype(std::as_const(t).as<int&>()), int const&>);
}

BOOST_AUTO_TEST_CASE(optional_read_is_empty_on_conversion_failure) {
    cell_tree const present(app::cell{.number = 42});
    cell_tree const absent;
    static_assert(std::same_as<decltype(present.as<int>(std::nullopt)), std::optional<int>>);
    BOOST_TEST(present.as<int>(std::nullopt).value() == 42);
    BOOST_TEST(!absent.as<int>(std::nullopt).has_value());
}

BOOST_AUTO_TEST_CASE(fallback_read_returns_fallback_on_conversion_failure) {
    cell_tree const present(app::cell{.number = 42});
    cell_tree const absent;
    static_assert(std::same_as<decltype(present.as<int>(7)), int>);
    BOOST_TEST(present.as<int>(7) == 42);
    BOOST_TEST(absent.as<int>(7) == 7);
}

BOOST_AUTO_TEST_CASE(pointer_read_addresses_the_payload_object_or_is_null) {
    cell_tree t(app::cell{.number = 1});
    cell_tree const absent;
    static_assert(std::same_as<decltype(t.as<int&>(nullptr)), int*>);
    static_assert(std::same_as<decltype(absent.as<int&>(nullptr)), int const*>);
    BOOST_TEST(t.as<int&>(nullptr) == &*t.payload().number);
    BOOST_TEST(absent.as<int&>(nullptr) == nullptr);
    static_assert(!readable_as<cell_tree&, int, std::nullptr_t>);
}

BOOST_AUTO_TEST_CASE(reference_fallback_binds_only_lvalues) {
    cell_tree absent;
    int spare = 9;
    int& selected = absent.as<int&>(spare);
    BOOST_TEST(&selected == &spare);
    BOOST_TEST(&std::as_const(absent).as<int&>(std::as_const(spare)) == &spare);
    static_assert(!readable_as<cell_tree&, int&, int>);
    static_assert(!readable_as<cell_tree const&, int&, int>);
    static_assert(!readable_as<cell_tree&, int&, int const&>);
    static_assert(!readable_as<cell_tree const&, int&, long&>);

    auto root = make_cell_sample();
    BOOST_TEST(&root.as<int&>(bq::any("blank"), spare) == &spare);
    BOOST_TEST(&root.as<int&>(bq::any("missing"), spare) == &spare);
    static_assert(!readable_as<cell_tree&, int&, child_segment, int>);
    static_assert(!readable_as<cell_tree const&, int&, child_segment, int>);
    static_assert(!readable_as<cell_tree&, int&, child_segment, int const&>);
    static_assert(!readable_as<cell_tree const&, int&, child_segment, long&>);
}

BOOST_AUTO_TEST_CASE(optional_reference_read_wraps_the_payload_object) {
    cell_tree t(app::cell{.number = 1});
    static_assert(std::same_as<decltype(t.as<int&>(std::nullopt)),
                               std::optional<std::reference_wrapper<int>>>);
    BOOST_TEST(&t.as<int&>(std::nullopt)->get() == &*t.payload().number);
    cell_tree absent;
    BOOST_TEST(!absent.as<int&>(std::nullopt).has_value());
}

BOOST_AUTO_TEST_CASE(required_path_read_separates_resolution_and_conversion_errors) {
    auto const root = make_cell_sample();
    BOOST_TEST(root.as<int>(bq::any("net") / bq::any("timeout")) == 30);
    BOOST_TEST(fails_with([&] { std::ignore = root.as<int>(bq::any("net") / bq::any("port")); }, 1,
                          bq::resolution_errc::missing));
    BOOST_TEST(fails_with([&] { std::ignore = root.as<int>(bq::single("item")); }, 0,
                          bq::resolution_errc::ambiguous));
    BOOST_CHECK_THROW(std::ignore = root.as<int>(bq::any("blank")), bq::conversion_error);
}

BOOST_AUTO_TEST_CASE(optional_path_read_absorbs_resolution_and_conversion_failures) {
    auto const root = make_cell_sample();
    BOOST_TEST(root.as<int>(bq::any("net") / bq::any("timeout"), std::nullopt).value() == 30);
    BOOST_TEST(!root.as<int>(bq::any("net") / bq::any("port"), std::nullopt).has_value());
    BOOST_TEST(!root.as<int>(bq::single("item"), std::nullopt).has_value());
    BOOST_TEST(!root.as<int>(bq::any("blank"), std::nullopt).has_value());
    BOOST_CHECK_THROW(std::ignore = root.as<int>(bq::locator("$"), std::nullopt),
                      bq::locator_syntax_error);
}

BOOST_AUTO_TEST_CASE(fallback_and_pointer_path_reads_absorb_expected_failures) {
    auto root = make_cell_sample();
    auto const timeout = bq::any("net") / bq::any("timeout");
    BOOST_TEST(root.as<int>(timeout, 7) == 30);
    BOOST_TEST(root.as<int>(bq::any("missing"), 7) == 7);
    BOOST_TEST(root.as<int>(bq::single("item"), 7) == 7);
    BOOST_TEST(root.as<int>(bq::any("blank"), 7) == 7);
    BOOST_TEST(root.as<int&>(timeout, nullptr) == &*root.at(timeout).payload().number);
    BOOST_TEST(root.as<int&>(bq::any("missing"), nullptr) == nullptr);
    BOOST_TEST(root.as<int&>(bq::any("blank"), nullptr) == nullptr);
    BOOST_CHECK_THROW(std::ignore = root.as<int>(bq::locator("$"), 7), bq::locator_syntax_error);
    BOOST_CHECK_THROW(std::ignore = root.as<int&>(bq::locator("$"), nullptr),
                      bq::locator_syntax_error);
}

BOOST_AUTO_TEST_CASE(policy_arguments_are_not_fallbacks_for_permissive_results) {
    auto const root = make_cell_sample();
    BOOST_TEST(std::any_cast<int>(root.as<std::any>(bq::any("net"))) == 1);
    static_assert(std::same_as<decltype(root.as<std::any>(std::nullopt)), std::optional<std::any>>);
    static_assert(std::same_as<decltype(root.as<std::any>(bq::any("net"), std::nullopt)),
                               std::optional<std::any>>);
    static_assert(!readable_as<cell_tree const&, std::any, std::nullptr_t>);
    static_assert(!readable_as<cell_tree const&, std::any, bq::any_segment<std::string_view>,
                               std::nullptr_t>);
    BOOST_TEST(std::any_cast<char const*>(root.as<std::any>(bq::any("blank"), "none")) ==
               std::string_view("none"));
}

BOOST_AUTO_TEST_CASE(borrowed_handles_are_read_only_from_lvalue_trees) {
    auto root = make_text_sample();
    BOOST_TEST(root.as<app::text_view>().text.data() == root.payload().text.data());
    BOOST_TEST(std::as_const(root).as<app::text_view>(bq::any("child")).text == "child");
    static_assert(std::same_as<decltype(root.as<app::text_view>(std::nullopt)),
                               std::optional<app::text_view>>);
    static_assert(
        std::same_as<decltype(root.as<app::text_view>(app::text_view{})), app::text_view>);

    static_assert(readable_under_every_policy<text_tree&, app::text_view>);
    static_assert(readable_under_every_policy<text_tree const&, app::text_view>);
    static_assert(readable_under_every_policy<text_tree&, app::text_view, child_segment>);
    static_assert(readable_under_every_policy<text_tree const&, app::text_view, child_segment>);
    static_assert(readable_under_no_policy<text_tree, app::text_view>);
    static_assert(readable_under_no_policy<text_tree const, app::text_view>);
    static_assert(readable_under_no_policy<text_tree, app::text_view, child_segment>);
    static_assert(!readable_as<text_tree&, app::text_view, std::nullptr_t>);
    static_assert(!readable_as<text_tree&, app::text_view, child_segment, std::nullptr_t>);
}

BOOST_AUTO_TEST_CASE(owning_results_forward_rvalue_trees_to_the_codec) {
    BOOST_TEST(make_text_sample().as<std::string>() == "root");
    BOOST_TEST(make_text_sample().as<std::string>(bq::any("child")) == "child");
    BOOST_TEST(!make_text_sample().as<std::string>(bq::any("missing"), std::nullopt).has_value());
    BOOST_TEST(make_text_sample().as<std::string>(bq::any("child"), "none") == "child");

    static_assert(readable_under_every_policy<text_tree, std::string>);
    static_assert(readable_under_every_policy<text_tree, std::string, child_segment>);
    static_assert(readable_under_no_policy<text_tree&, std::string>);
    static_assert(readable_under_no_policy<text_tree const, std::string, child_segment>);
}

BOOST_AUTO_TEST_CASE(root_write_encodes_only_the_payload_and_returns_the_tree) {
    auto root = make_cell_sample();
    auto const children = root.children();
    auto& written = root.put(5);
    BOOST_TEST(&written == &root);
    BOOST_TEST(*root.payload().number == 5);
    BOOST_TEST((root.children() == children));
}

BOOST_AUTO_TEST_CASE(rvalue_root_write_moves_the_written_tree_out) {
    using counter_tree = bq::tree<app::copy_counter>;
    app::copy_counter::copies = 0;
    counter_tree written = counter_tree().put(5);
    BOOST_TEST(written.payload().value == 5);
    BOOST_TEST(app::copy_counter::copies == 0);
    static_assert(std::same_as<decltype(written.put(1)), counter_tree&>);
    static_assert(std::same_as<decltype(std::move(written).put(1)), counter_tree&&>);
}

BOOST_AUTO_TEST_CASE(rvalue_path_write_moves_the_selected_descendant_out) {
    using counter_tree = bq::tree<app::copy_counter, bq::test::string_map>;
    counter_tree root;
    root.children()["a"].payload().value = 1;
    app::copy_counter::copies = 0;
    counter_tree written = std::move(root).put(bq::any("a"), 5);
    BOOST_TEST(written.payload().value == 5);
    BOOST_TEST(app::copy_counter::copies == 0);
    auto const a = bq::any("a");
    static_assert(std::same_as<decltype(root.put(a, 1)), counter_tree&>);
    static_assert(std::same_as<decltype(std::move(root).put(a, 1)), counter_tree&&>);
}

BOOST_AUTO_TEST_CASE(encoder_in_bq_serves_a_standard_library_payload) {
    bq::tree<std::vector<std::byte>> t;
    t.put(0x01020304);
    int stored = 0;
    BOOST_TEST_REQUIRE(t.payload().size() == sizeof stored);
    std::memcpy(&stored, t.payload().data(), sizeof stored);
    BOOST_TEST(stored == 0x01020304);
}

BOOST_AUTO_TEST_CASE(encoder_failures_and_exceptions_reach_the_writer_once) {
    using calls = std::vector<std::string>;
    journal_tree t;
    t.put(1);
    BOOST_TEST(t.payload().calls == calls{"encoded"});

    t.payload().calls.clear();
    BOOST_CHECK_EXCEPTION(t.put(-1), bq::conversion_error,
                          has_reason(bq::conversion_reason::out_of_range));
    BOOST_TEST(t.payload().calls == calls{"encoded"});

    t.payload().calls.clear();
    BOOST_CHECK_THROW(t.put(app::throwing{}), std::runtime_error);
    BOOST_TEST(t.payload().calls == calls{"encoded"});
}

BOOST_AUTO_TEST_CASE(codecs_must_return_the_exact_expected_types) {
    static_assert(!writable<journal_tree&, app::wrongly_encoded>);
    static_assert(!writable<journal_tree&, app::unsupported>);
    static_assert(!writable<journal_tree const&, int>);
    static_assert(readable_under_no_policy<journal_tree&, app::wrongly_decoded>);
    static_assert(readable_under_no_policy<journal_tree&, app::unsupported>);
}

BOOST_AUTO_TEST_CASE(decoders_receive_the_whole_tree) {
    auto const root = make_cell_sample();
    BOOST_TEST(root.as<app::child_count>().value == 4u);
    BOOST_TEST(root.as<app::child_count>(bq::any("net")).value == 1u);
    BOOST_TEST(root.as<app::child_count>(bq::any("net"), std::nullopt)->value == 1u);
    BOOST_TEST(root.as<app::child_count>(bq::any("missing"), app::child_count{9}).value == 9u);
}

BOOST_AUTO_TEST_CASE(write_values_are_forwarded_once_with_their_category) {
    journal_tree t;
    std::string text = bq::test::long_text('x');
    t.put(text);
    t.put(std::move(text));
    BOOST_TEST(t.payload().calls ==
               (std::vector<std::string>{"copied " + bq::test::long_text('x'),
                                         "moved " + bq::test::long_text('x')}));
}

BOOST_AUTO_TEST_CASE(path_write_returns_the_selected_descendant) {
    auto root = make_cell_sample();
    auto const net = bq::any("net");
    auto const timeout_children = root.at(net / bq::any("timeout")).children();
    auto& existing = root.put(net / bq::any("timeout"), 60);
    BOOST_TEST(&existing == &root.at(net / bq::any("timeout")));
    BOOST_TEST(*existing.payload().number == 60);
    BOOST_TEST((existing.children() == timeout_children));
    BOOST_TEST(*root.at(net).payload().number == 1);

    auto& created = root.put(net / bq::append("retries"), 3);
    BOOST_TEST(&created == &root.at(net / bq::any("retries")));
    BOOST_TEST(*created.payload().number == 3);
    BOOST_TEST(bq::test::count(root.at(net).children()) == 2);
}

BOOST_AUTO_TEST_CASE(empty_path_reads_and_writes_the_receiving_payload) {
    auto root = make_cell_sample();
    auto const children = root.children();
    auto& written = root.put(bq::self, 5);
    BOOST_TEST(&written == &root);
    BOOST_TEST(root.as<int>(bq::self) == 5);
    BOOST_TEST(root.as<int>(bq::any("net") / bq::self) == 1);
    BOOST_TEST((root.children() == children));

    using fixed_tree = bq::assoc_tree<std::string, app::fixed>;
    static_assert(writable<fixed_tree&, bq::path<>, int>);
    static_assert(!writable<fixed_tree&, bq::path<child_segment>, int>);
    static_assert(!writable<cell_tree const&, bq::path<>, int>);
}

BOOST_AUTO_TEST_CASE(path_write_failures_keep_resolution_errors_and_created_entries) {
    auto root = make_cell_sample();
    auto const original_keys = keys_of(root.children());

    BOOST_TEST(fails_with([&] { root.put(bq::single("item") / bq::append("x"), 1); }, 0,
                          bq::resolution_errc::ambiguous));
    BOOST_CHECK_THROW(root.put(bq::locator("$"), 1), bq::locator_syntax_error);
    BOOST_TEST(keys_of(root.children()) == original_keys);

    BOOST_CHECK_THROW(root.put(bq::any("net") / bq::append("fresh"), -1), bq::conversion_error);
    auto const* fresh = root.find(bq::any("net") / bq::any("fresh"));
    BOOST_TEST_REQUIRE(fresh != nullptr);
    BOOST_TEST(!fresh->payload().number.has_value());
    BOOST_TEST(keys_of(root.children()) == original_keys);
}

BOOST_AUTO_TEST_CASE(path_writes_forward_values_and_find_encoders_in_bq) {
    bq::tree<app::journal, bq::test::string_map> journals;
    std::string text = bq::test::long_text('y');
    journals.put(bq::any("a"), text);
    journals.put(bq::any("a"), std::move(text));
    BOOST_TEST(journals.at(bq::any("a")).payload().calls ==
               (std::vector<std::string>{"copied " + bq::test::long_text('y'),
                                         "moved " + bq::test::long_text('y')}));

    bq::assoc_tree<std::string, std::vector<std::byte>> bytes;
    auto& stored = bytes.put(bq::append("n"), 7);
    BOOST_TEST(&stored == &bytes.at(bq::any("n")));
    BOOST_TEST(stored.payload().size() == sizeof(int));
}

BOOST_AUTO_TEST_CASE(path_writes_need_a_mutable_tree_and_a_default_payload) {
    using fixed_tree = bq::assoc_tree<std::string, app::fixed>;
    static_assert(writable<fixed_tree&, int>);
    static_assert(!writable<fixed_tree&, child_segment, int>);
    static_assert(!writable<cell_tree const&, child_segment, int>);
    static_assert(!writable<cell_tree&, child_segment, app::unsupported>);
}

BOOST_AUTO_TEST_CASE(read_policies_propagate_unrelated_exceptions) {
    bq::tree<app::journal, bq::test::string_map> root;
    root.children()["a"];
    auto const a = bq::any("a");
    app::throwing const spare;
    BOOST_CHECK_THROW(std::ignore = root.as<app::throwing>(), std::runtime_error);
    BOOST_CHECK_THROW(std::ignore = root.as<app::throwing>(std::nullopt), std::runtime_error);
    BOOST_CHECK_THROW(std::ignore = root.as<app::throwing>(spare), std::runtime_error);
    BOOST_CHECK_THROW(std::ignore = root.as<app::throwing&>(nullptr), std::runtime_error);
    BOOST_CHECK_THROW(std::ignore = root.as<app::throwing>(a, std::nullopt), std::runtime_error);
    BOOST_CHECK_THROW(std::ignore = root.as<app::throwing>(a, spare), std::runtime_error);
    BOOST_CHECK_THROW(std::ignore = root.as<app::throwing&>(a, nullptr), std::runtime_error);
}

BOOST_AUTO_TEST_SUITE_END()

} // namespace
