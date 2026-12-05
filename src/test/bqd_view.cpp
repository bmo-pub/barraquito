#include <bq/doc.hpp>
#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/json.hpp>
#include <bq/make_tree.hpp>

#include <bq/flexarray.hpp>
#include <bq/mapped_file.hpp>

#include "arena_support.hpp"
#include "bqd_support.hpp"
#include "file_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <memory_resource>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::test::bqd;

std::string_view payload_text(bq::doc_view_node const& node) {
    auto const payload = node.payload();
    return {reinterpret_cast<char const*>(payload.data()), payload.size()};
}

bool points_into(std::string_view text, std::span<std::byte const> bytes) {
    auto const* const first = reinterpret_cast<char const*>(bytes.data());
    return text.empty() || (std::less_equal<>()(first, text.data()) &&
                            std::less_equal<>()(text.data() + text.size(), first + bytes.size()));
}

// Every Key and Payload of the tree points into `bytes`.
bool borrows_only(bq::doc_view_node const& node, std::span<std::byte const> bytes) {
    if (!points_into(payload_text(node), bytes)) {
        return false;
    }
    return std::ranges::all_of(node.children(), [&](auto const& entry) {
        return points_into(entry.first, bytes) && borrows_only(entry.second, bytes);
    });
}

std::vector<std::byte> byte_vector(std::string_view text) {
    auto const bytes = std::as_bytes(std::span(text));
    return {bytes.begin(), bytes.end()};
}

class tracking_resource : public std::pmr::memory_resource {
public:
    std::size_t allocations = 0;
    std::size_t outstanding = 0;
    std::size_t largest = 0;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        ++allocations;
        outstanding += bytes;
        largest = std::max(largest, bytes);
        return bq::test::global_new()->allocate(bytes, alignment);
    }

    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        outstanding -= bytes;
        bq::test::global_new()->deallocate(p, bytes, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }
};

auto const small = bq::make_tree<bq::doc>({
    {"name", "barraquito"},
    {"version", "1.4.2"},
    {"server", {{"host", "localhost"}, {"port", "8080"}}},
    {bq::append("tag"sv), "fast"},
    {bq::append("tag"sv), "small"},
});

constexpr auto marked_example =
    "{name~barraquito\nversion~1.4.2\nserver{host~localhost\nport~8080}\n"
    "tag~fast\ntag~small}"sv;

// A Sequence of `count` Entries "k0".."k<count-1>" with Payloads "v<i>", in the `{` form.
std::string marked_level(std::size_t count) {
    std::string out = "{";
    for (std::size_t i = 0; i < count; ++i) {
        out += "k" + std::to_string(i) + "~v" + std::to_string(i) + "\n";
    }
    return out + "}";
}

} // namespace

static_assert(std::is_trivially_destructible_v<bq::doc_view_node>);
static_assert(std::is_base_of_v<bq::doc_view_node, bq::doc_view>);
static_assert(!std::is_copy_constructible_v<bq::doc_view> &&
              !std::is_copy_assignable_v<bq::doc_view>);
static_assert(std::is_nothrow_move_constructible_v<bq::doc_view> &&
              std::is_nothrow_move_assignable_v<bq::doc_view>);

template <class Input>
constexpr bool viewable = requires(Input&& input) { bq::bqd.view(std::forward<Input>(input)); };

static_assert(viewable<std::vector<char>&> && !viewable<std::vector<char>>);
static_assert(viewable<std::string const&> && viewable<std::string>);
static_assert(viewable<std::span<unsigned char const>> && viewable<bq::mapped_file>);
static_assert(!viewable<std::vector<int> const&> && !viewable<std::vector<unsigned char>>);
static_assert(!viewable<std::pmr::string>);
template <auto const& Format>
constexpr bool has_view = requires { Format.view(std::string_view()); };

static_assert(has_view<bq::bqd> && !has_view<bq::json>);

BOOST_AUTO_TEST_SUITE(bqd_view)

// Spec "Document View" 1: Keys and Payloads point into the input; nothing is copied.
BOOST_AUTO_TEST_CASE(a_counted_level_points_into_the_input) {
    auto const input = bqd("^<02>a~1<00>b`<02>22");
    auto const bytes = std::as_bytes(std::span(input));
    auto const view = bq::bqd.view(bytes);
    BOOST_TEST_REQUIRE(view.has_value());
    BOOST_TEST(view->bytes().data() == bytes.data());
    BOOST_TEST_REQUIRE(view->children().size() == 2u);
    auto const& [a, a_node] = view->children()[0];
    auto const& [b, b_node] = view->children()[1];
    BOOST_TEST(a == "a");
    BOOST_TEST(a.data() == input.data() + 2);
    BOOST_TEST(payload_text(a_node) == "1");
    BOOST_TEST(payload_text(a_node).data() == input.data() + 4);
    BOOST_TEST(b == "b");
    BOOST_TEST(payload_text(b_node) == "22");
    BOOST_TEST(view->payload().empty());
}

// Spec "Document View" 3: an empty input gives the empty Document View and allocates nothing.
BOOST_AUTO_TEST_CASE(an_empty_input_is_the_empty_document_view) {
    tracking_resource upstream;
    auto const view = bq::bqd.view(std::span<std::byte const>(), {}, &upstream);
    BOOST_TEST_REQUIRE(view.has_value());
    BOOST_TEST(view->bytes().empty());
    BOOST_TEST(view->children().empty());
    BOOST_TEST(view->payload().empty());
    BOOST_TEST(upstream.allocations == 0u);
    BOOST_TEST(bq::bqd.view(std::string()).has_value());
}

// Spec "Examples": both forms build the `small` Document; end-marked levels copy no Keys either.
BOOST_AUTO_TEST_CASE(the_examples_build_the_small_document_without_copies) {
    auto const counted = "^\x05name~barraquito\0version~1.4.2\0server^\x02host~localhost\0"
                         "port~8080\0tag~fast\0tag~small"sv;
    for (auto const input : {marked_example, counted}) {
        auto const bytes = std::as_bytes(std::span(input));
        auto const view = bq::bqd.view(bytes);
        BOOST_TEST_REQUIRE(view.has_value());
        BOOST_TEST((bq::doc(*view) == small));
        BOOST_TEST(borrows_only(*view, bytes));
        BOOST_TEST(view->children().find("server")->second.children().contains("port"));
    }
}

// Spec "Document View" 2: levels of more than 16 Entries get an index at close, in both forms.
BOOST_AUTO_TEST_CASE(large_levels_are_indexed_in_both_forms) {
    auto const marked = marked_level(40);
    auto const counted = "^\x28" + marked.substr(1, marked.size() - 2);
    for (auto const& input : {marked, counted}) {
        auto const view = bq::bqd.view(input);
        BOOST_TEST_REQUIRE(view.has_value());
        BOOST_TEST_REQUIRE(view->children().size() == 40u);
        for (std::size_t i = 0; i < 40; ++i) {
            auto const found = view->children().find("k" + std::to_string(i));
            BOOST_TEST_REQUIRE((found != view->children().end()));
            BOOST_TEST(payload_text(found->second) == "v" + std::to_string(i));
        }
        BOOST_TEST(!view->children().contains("k40"));
    }
}

BOOST_AUTO_TEST_CASE(a_read_error_leaves_nothing_allocated) {
    using errc = bq::format::bqd::read_errc;
    struct malformed {
        std::string input;
        errc expected;
        bq::format::bqd::read_options options;
    };
    std::vector<malformed> const cases{
        {bqd("{a{b~1^<02>c~2<0a>d{e}"), errc::unexpected_end, {}},
        {bqd("^<03>a{b^<01>c~1}<0a>d"), errc::unexpected_end, {}},
        {bqd("{a{b}}~x"), errc::trailing_data, {}},
        {bqd("{a{b<08>}}"), errc::syntax, {}},
        {bqd("{a{b{c}}}"), errc::depth_limit, {.max_depth = 2}},
        {marked_level(40), errc::entry_limit, {.max_entries = 30}},
    };
    for (auto const& [input, expected, options] : cases) {
        BOOST_TEST_INFO("input " << input);
        tracking_resource upstream;
        auto const view = bq::bqd.view(input, options, &upstream);
        BOOST_TEST_REQUIRE(!view.has_value());
        BOOST_TEST((view.error().code == expected));
        BOOST_TEST(upstream.allocations > 0u);
        BOOST_TEST(upstream.outstanding == 0u);
    }
}

// Spec "Document View" 3: the caller's resource sees every allocation, and the arena does not
// take its initial size from the input.
BOOST_AUTO_TEST_CASE(the_callers_resource_sees_every_allocation) {
    std::string const payload(1 << 20, 'x');
    auto const large =
        bq::test::bqd("^<02>big<04 00 00 10 00>") + payload + bqd("<01 00>") + marked_level(100);
    tracking_resource upstream;
    {
        bq::test::default_resource_scope const scope(std::pmr::null_memory_resource());
        bq::test::new_calls_scope const counting;
        auto const view = bq::bqd.view(large, {}, &upstream);
        BOOST_TEST_REQUIRE(view.has_value());
        BOOST_TEST(counting.news() == upstream.allocations);
        BOOST_TEST(view->children()[1].second.children().size() == 100u);
        BOOST_TEST(upstream.allocations > 1u);
        BOOST_TEST(upstream.largest < payload.size() / 4);
    }
    BOOST_TEST(upstream.outstanding == 0u);
}

// Spec "Document View" 3: borrowed inputs keep the caller's bytes.
BOOST_AUTO_TEST_CASE(borrowed_inputs_point_into_the_callers_bytes) {
    std::string const text(marked_example);
    std::vector<char> const chars(text.begin(), text.end());
    std::vector<unsigned char> const uchars(text.begin(), text.end());
    auto const bytes = byte_vector(text);
    auto const check = [](auto const& input) {
        auto const view = bq::bqd.view(input);
        BOOST_TEST_REQUIRE(view.has_value());
        BOOST_TEST(static_cast<void const*>(view->bytes().data()) ==
                   static_cast<void const*>(std::ranges::data(input)));
        BOOST_TEST(borrows_only(*view, view->bytes()));
        BOOST_TEST((bq::doc(*view) == small));
    };
    check(text);
    check(chars);
    check(uchars);
    check(bytes);
    check(std::span(text));
    check(std::as_bytes(std::span(text)));
    check(std::string_view(text));
}

// Spec "Document View" 1: owned bytes move into the view before the parse, so Keys and Payloads
// point into the view's own copy, even for a `std::string` in its short-string buffer.
BOOST_AUTO_TEST_CASE(owned_inputs_move_into_the_view) {
    auto const check = [](auto&& input, bq::doc const& expected) {
        auto view = bq::bqd.view(std::move(input));
        BOOST_TEST_REQUIRE(view.has_value());
        BOOST_TEST(borrows_only(*view, view->bytes()));
        BOOST_TEST((bq::doc(*view) == expected));
        auto const moved = std::move(*view);
        BOOST_TEST(borrows_only(moved, moved.bytes()));
        BOOST_TEST((bq::doc(moved) == expected));
    };
    std::string short_text = bqd("^<01>a~b");
    BOOST_TEST_REQUIRE(short_text.size() < std::string().capacity());
    check(std::move(short_text), bq::make_tree<bq::doc>({{"a", "b"}}));
    std::string const text(marked_example);
    check(std::string(text), small);
    check(byte_vector(text), small);
    bq::flexarray<std::byte> array;
    array.assign_range(std::as_bytes(std::span(text)));
    check(std::move(array), small);
    bq::test::scratch_directory const directory;
    check(bq::mapped_file(directory.write("small.bqd", text)), small);
}

// Spec "Lifetime": moves keep every Key and Payload pointer; a moved-from view is empty.
BOOST_AUTO_TEST_CASE(moves_keep_keys_and_payloads_and_empty_the_source) {
    auto built = bq::bqd.view(std::string(marked_example));
    BOOST_TEST_REQUIRE(built.has_value());
    auto const* const name = built->children().find("name")->first.data();
    auto const* const host =
        built->children().find("server")->second.children()[0].second.payload().data();
    auto const bytes = built->bytes();

    bq::doc_view moved(std::move(*built));
    BOOST_TEST(built->bytes().empty());
    BOOST_TEST(built->children().empty());
    BOOST_TEST(moved.children().find("name")->first.data() == name);
    BOOST_TEST(moved.children().find("server")->second.children()[0].second.payload().data() ==
               host);
    BOOST_TEST(moved.bytes().data() == bytes.data());

    bq::doc_view assigned = std::move(bq::bqd.view(bqd("~x")).value());
    assigned = std::move(moved);
    BOOST_TEST(moved.bytes().empty());
    BOOST_TEST((moved.children().empty() && moved.payload().empty()));
    BOOST_TEST(assigned.children().find("name")->first.data() == name);
    BOOST_TEST((bq::doc(assigned) == small));
    BOOST_TEST((bq::doc(bq::doc_view()) == bq::doc()));
}

BOOST_AUTO_TEST_CASE(a_view_converts_into_a_doc_exactly) {
    auto const view = bq::bqd.view(std::as_bytes(std::span(marked_example)));
    BOOST_TEST_REQUIRE(view.has_value());
    BOOST_TEST((bq::doc(*view) == small));
    bq::doc_view_node const& node = *view;
    BOOST_TEST((bq::doc(node) == small));
    BOOST_TEST((bq::doc(view->at(bq::single("server"sv))) == small.at(bq::single("server"sv))));

    auto const level = marked_level(40);
    auto const wide = bq::bqd.view(std::as_bytes(std::span(level)));
    BOOST_TEST_REQUIRE(wide.has_value());
    auto const read = bq::bqd.read<bq::doc>(std::string_view(level));
    BOOST_TEST_REQUIRE(read.has_value());
    BOOST_TEST((bq::doc(*wide) == *read));
}

BOOST_AUTO_TEST_CASE(a_view_converts_into_a_pmr_doc_in_the_callers_arena) {
    auto const view = bq::bqd.view(std::as_bytes(std::span(marked_example)));
    BOOST_TEST_REQUIRE(view.has_value());
    bq::test::arena arena;
    auto const converted = arena.reach([&] { return bq::pmr::doc(*view, arena.allocator()); });
    bq::test::check_resource(converted, &arena.resource);
    std::pmr::monotonic_buffer_resource expected_arena;
    auto const expected = bq::pmr::make_doc(
        &expected_arena, {
                             {"name", "barraquito"},
                             {"version", "1.4.2"},
                             {"server", {{"host", "localhost"}, {"port", "8080"}}},
                             {bq::append("tag"sv), "fast"},
                             {bq::append("tag"sv), "small"},
                         });
    BOOST_TEST((converted == expected));
    BOOST_TEST((bq::doc(converted) == small));
}

BOOST_AUTO_TEST_CASE(emplacing_a_view_node_into_children_copies_it_deeply) {
    std::string input(marked_example);
    auto const view = bq::bqd.view(std::as_bytes(std::span(input)));
    BOOST_TEST_REQUIRE(view.has_value());
    auto const& server = view->at(bq::single("server"sv));

    bq::doc target;
    target.children().emplace_back("copy", server);
    bq::test::arena arena;
    bq::pmr::doc pmr_target(arena.allocator());
    arena.reach([&] { pmr_target.children().emplace_back("copy", server); });
    bq::test::check_resource(pmr_target, &arena.resource);

    std::ranges::fill(input, '\0');
    BOOST_TEST((target.at(bq::single("copy"sv)) == small.at(bq::single("server"sv))));
    BOOST_TEST((bq::doc(pmr_target.at(bq::single("copy"sv))) == small.at(bq::single("server"sv))));
}

static_assert(!std::constructible_from<bq::doc_view_node, bq::doc const&>);
static_assert(!std::constructible_from<bq::doc_view_node, bq::pmr::doc const&>);
static_assert(!std::convertible_to<bq::doc_view const&, bq::doc>);
static_assert(!std::convertible_to<bq::doc_view_node const&, bq::doc>);

BOOST_AUTO_TEST_SUITE_END()
