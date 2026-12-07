#include <bq/doc.hpp>
#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>
#include <bq/make_tree.hpp>
#include <bq/path.hpp>
#include <bq/segment/locator.hpp>
#include <bq/traversal.hpp>

#include "bqd_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;

auto const sample_tree = bq::make_tree<bq::doc>({
    {"name", "barraquito"},
    {"server", {{"host", "localhost"}, {"port", "8080"}}},
    {bq::append("tag"sv), "fast"},
    {bq::append("tag"sv), "small"},
});

std::string encoded(bq::doc const& document, bq::format::bqd::write_options const& options = {}) {
    std::vector<std::byte> out;
    auto const result = bq::bqd.write(
        document, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel),
        options);
    BOOST_TEST_REQUIRE(result.has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

constexpr float floats[] = {0.5f, -1.25f, 3.0f};

std::size_t floats_offset(std::string const& input) {
    auto const bytes = std::as_bytes(std::span(input));
    auto const found = std::ranges::search(bytes, std::as_bytes(std::span(floats)));
    BOOST_TEST_REQUIRE(!found.empty());
    return static_cast<std::size_t>(found.begin() - bytes.begin());
}

// Copies `input` to `shift` bytes past a `float`-aligned address in `storage`; the alignment of
// `storage` itself does not matter.
std::span<std::byte const> place(std::span<std::byte> storage, std::string const& input,
                                 std::size_t shift) {
    void* base = storage.data();
    std::size_t space = storage.size();
    BOOST_TEST_REQUIRE(std::align(alignof(float), input.size() + shift, base, space) != nullptr);
    auto* const at = static_cast<std::byte*>(base) + shift;
    std::memcpy(at, input.data(), input.size());
    return {at, input.size()};
}

template <class Tree, class Path>
constexpr bool subscriptable =
    requires(Tree&& tree, Path const& p) { std::forward<Tree>(tree)[p]; };

template <class Tree, class Path>
constexpr bool erasable =
    requires(Tree&& tree, Path const& p) { std::forward<Tree>(tree).erase(p); };

template <class Tree, class Path>
constexpr bool puttable =
    requires(Tree&& tree, Path const& p) { std::forward<Tree>(tree).put(p, 1); };

template <class Tree, class Path>
constexpr bool assignable_at =
    requires(Tree&& tree, Path const& p) { std::forward<Tree>(tree)(p, 1); };

template <class Tree, class Path>
constexpr bool creates = subscriptable<Tree, Path> || erasable<Tree, Path> ||
                         puttable<Tree, Path> || assignable_at<Tree, Path>;

using key_segment = bq::single_segment<std::string_view>;
using append_segment = decltype(bq::append("x"sv));
using locator_segment = bq::locator_segment<std::string_view>;

} // namespace

template <class Tree, class T>
constexpr bool readable_as = requires(Tree&& tree) { std::forward<Tree>(tree).template as<T>(); };

// Spec "Document View" 4: the Payload is `const`, so mutable borrows and refs do not compile.
static_assert(readable_as<bq::doc_view_node const&, std::span<float const>> &&
              readable_as<bq::doc_view&, float const&>);
static_assert(!readable_as<bq::doc_view&, std::span<float>> &&
              !readable_as<bq::doc_view_node&, float&> &&
              !readable_as<bq::doc_view&, bq::bin<float&>> &&
              !readable_as<bq::doc_view const&, bq::flexarray_ref<float const>>);

// Spec "Document View" 5.1: a read-only Children type rejects every creating or erasing member.
static_assert(creates<bq::doc&, key_segment> && creates<bq::doc&, bq::nth_segment>);
static_assert(!creates<bq::doc_view&, key_segment> && !creates<bq::doc_view&, bq::nth_segment>);
static_assert(!creates<bq::doc_view&, append_segment> && !creates<bq::doc_view&, locator_segment>);
static_assert(!creates<bq::doc_view_node&, key_segment> &&
              !creates<bq::doc_view_node&, bq::nth_segment>);
template <class Tree, class... Args>
concept children_at =
    requires(Tree&& tree, Args const&... args) { std::forward<Tree>(tree).children(args...); };

template <class Tree, class Path>
concept finds_or_empty =
    requires(Tree&& tree, Path const& p) { std::forward<Tree>(tree).find(p, bq::empty); };

static_assert(children_at<bq::doc_view&, key_segment> &&
              children_at<bq::doc_view&, key_segment, bq::empty_t> &&
              finds_or_empty<bq::doc_view&, key_segment>);
static_assert(!children_at<bq::doc_view&&, key_segment> &&
              !children_at<bq::doc_view&&, key_segment, bq::empty_t> &&
              !finds_or_empty<bq::doc_view&&, key_segment>);
static_assert(!creates<bq::doc_view&&, bq::nth_segment> &&
              !creates<bq::doc_view const&, bq::nth_segment>);

BOOST_AUTO_TEST_SUITE(bqd_view_access)

// Spec "Document View" 5.1: Resolution on a derived, read-only root equals the owning result.
BOOST_AUTO_TEST_CASE(at_resolves_key_paths_on_a_view) {
    auto const input = encoded(sample_tree);
    auto view = bq::bqd.view(input);
    BOOST_TEST_REQUIRE(view.has_value());
    auto const owning = bq::doc(*view);
    auto const port = bq::single("server"sv) / bq::single("port"sv);
    BOOST_TEST((bq::doc(view->at(port)) == owning.at(port)));
}

BOOST_AUTO_TEST_CASE(find_returns_a_const_node_or_the_fallback_on_a_view) {
    auto const input = encoded(sample_tree);
    auto view = bq::bqd.view(input);
    BOOST_TEST_REQUIRE(view.has_value());
    auto const owning = bq::doc(*view);
    static_assert(std::is_same_v<decltype(view->find(bq::nth(0))), bq::doc_view_node const*>);
    auto const* const tag = view->find(bq::nth("tag"sv, -1));
    BOOST_TEST_REQUIRE(tag != nullptr);
    BOOST_TEST((bq::doc(*tag) == owning.at(bq::nth("tag"sv, -1))));
    BOOST_TEST(view->find(bq::single("tag"sv)) == nullptr);
    bq::doc_view_node const fallback;
    BOOST_TEST(view->find(bq::single("missing"sv), &fallback) == &fallback);
}

BOOST_AUTO_TEST_CASE(children_at_a_path_and_empty_fallbacks_work_on_a_view) {
    auto const input = encoded(sample_tree);
    auto view = bq::bqd.view(input);
    BOOST_TEST_REQUIRE(view.has_value());
    using children_type = bq::doc_view_node::children_type;
    auto const server = bq::single("server"sv);
    auto const missing = bq::single("missing"sv);
    static_assert(std::is_same_v<decltype(view->children(server)), children_type const&>);
    static_assert(
        std::is_same_v<decltype(view->find(server, bq::empty)), bq::doc_view_node const*>);
    BOOST_TEST(&view->children(server) == &view->at(server).children());
    BOOST_CHECK_THROW(std::ignore = view->children(missing), bq::resolution_error);
    BOOST_TEST(&view->children(server, bq::empty) == &view->at(server).children());
    BOOST_TEST(view->children(missing, bq::empty).empty());
    children_type const fallback;
    BOOST_TEST(&view->children(missing, fallback) == &fallback);
    BOOST_TEST(view->find(server, bq::empty) == &view->at(server));
    BOOST_TEST(view->find(missing, bq::empty)->children().empty());
    BOOST_TEST(std::ranges::equal(view->children(server) | std::views::keys,
                                  std::vector<std::string_view>{"host", "port"}));
}

BOOST_AUTO_TEST_CASE(locators_resolve_on_a_const_view_and_on_a_node) {
    auto const input = encoded(sample_tree);
    auto const view = bq::bqd.view(input);
    BOOST_TEST_REQUIRE(view.has_value());
    auto const owning = bq::doc(*view);
    for (auto const text : {"server/host"sv, "tag#1"sv, "$1/$-1"sv, "tag"sv, "server/user"sv}) {
        auto const* const found = view->find(bq::locator(text));
        auto const* const expected = owning.find(bq::locator(text));
        BOOST_TEST_REQUIRE((found == nullptr) == (expected == nullptr), text);
        if (found) {
            BOOST_TEST((bq::doc(*found) == *expected), text);
        }
    }
    auto const& server = view->at(bq::locator("server"sv));
    BOOST_TEST(
        (bq::doc(server.at(bq::locator("port"sv))) == owning.at(bq::locator("server/port"sv))));
}

template <class Receiver, class Path>
void check_resolves_like(Receiver&& receiver, bq::doc const& owning, Path const& p) {
    auto const* const found = receiver.find(p);
    auto const* const expected = owning.find(p);
    BOOST_TEST_REQUIRE((found == nullptr) == (expected == nullptr));
    if (!found) {
        BOOST_CHECK_THROW(std::ignore = std::forward<Receiver>(receiver).at(p),
                          bq::resolution_error);
        BOOST_TEST(!receiver.template as<std::string>(p, std::nullopt).has_value());
        return;
    }
    BOOST_TEST((bq::doc(*found) == *expected));
    BOOST_TEST((bq::doc(std::forward<Receiver>(receiver).at(p)) == owning.at(p)));
    BOOST_TEST(receiver.template as<std::string>(p) == owning.as<std::string>(p));
    BOOST_TEST(*receiver.template as<std::string>(p, std::nullopt) == owning.as<std::string>(p));
    BOOST_TEST(found->children().contains("port") == expected->children().contains("port"));
}

template <class Receiver>
void check_every_path_kind(Receiver&& receiver, bq::doc const& owning) {
    auto const each = [&](auto const&... paths) {
        (check_resolves_like(std::forward<Receiver>(receiver), owning, paths), ...);
    };
    each(bq::single("name"sv), bq::single("tag"sv), bq::single("missing"sv), bq::any("tag"sv),
         bq::nth(1), bq::nth(-1), bq::nth(9), bq::nth("tag"sv, 1), bq::nth("tag"sv, -2),
         bq::nth("tag"sv, 2), bq::single("server"sv) / bq::single("port"sv),
         bq::single("server"sv) / bq::nth(0), bq::locator("server/host"sv), bq::locator("tag#0"sv),
         bq::locator("$1/$-1"sv), bq::locator("server/user"sv), bq::self);
}

// Spec "Document View" 9 "Resolution": every Path kind, on every kind of receiver.
BOOST_AUTO_TEST_CASE(resolution_on_a_view_equals_resolution_on_an_owning_copy) {
    auto const input = encoded(sample_tree);
    auto view = bq::bqd.view(input);
    BOOST_TEST_REQUIRE(view.has_value());
    auto const owning = bq::doc(*view);
    check_every_path_kind(*view, owning);
    check_every_path_kind(std::as_const(*view), owning);
    check_every_path_kind(static_cast<bq::doc_view_node const&>(*view), owning);
    auto const& server = view->at(bq::single("server"sv));
    auto const& owning_server = owning.at(bq::single("server"sv));
    check_resolves_like(server, owning_server, bq::single("port"sv));
    check_resolves_like(server, owning_server, bq::locator("$-1"sv));
    check_resolves_like(server, owning_server, bq::nth("host"sv, 0));
}

// Spec "Document View" 5.4-5.5: every decoding Codec on a view node equals the owning result.
BOOST_AUTO_TEST_CASE(every_decoding_codec_on_a_view_node_equals_the_owning_result) {
    bq::doc document;
    document.put(bq::single("number"sv), 42);
    document.put(bq::single("ratio"sv), 2.5);
    document.put(bq::single("flag"sv), true);
    document.put(bq::single("text"sv), "barraquito"sv);
    document.put(bq::single("letter"sv), 'b');
    document.put(bq::single("floats"sv), std::span<float const>(floats));
    document.put(bq::single("one"sv), bq::bin<float>{1.5f});
    auto const input = encoded(document);
    auto const view = bq::bqd.view(input);
    BOOST_TEST_REQUIRE(view.has_value());
    auto const owning = bq::doc(*view);
    auto const& node = view->at(bq::single("number"sv));

    BOOST_TEST(node.as<int>() == owning.as<int>(bq::single("number"sv)));
    BOOST_TEST(view->as<long>(bq::single("number"sv)) == 42);
    BOOST_TEST(view->as<double>(bq::single("ratio"sv)) == owning.as<double>(bq::single("ratio"sv)));
    BOOST_TEST(view->as<bool>(bq::single("flag"sv)) == owning.as<bool>(bq::single("flag"sv)));
    BOOST_TEST(view->as<std::string>(bq::single("text"sv)) ==
               owning.as<std::string>(bq::single("text"sv)));
    BOOST_TEST(view->as<std::string_view>(bq::single("text"sv)) == "barraquito"sv);
    BOOST_TEST(view->as<char>(bq::single("letter"sv)) == owning.as<char>(bq::single("letter"sv)));
    BOOST_TEST(view->as<bq::bin<float>>(bq::single("one"sv)) ==
               owning.as<bq::bin<float>>(bq::single("one"sv)));
    BOOST_TEST(view->as<float const&>(bq::single("one"sv)) == 1.5f);
    BOOST_TEST(view->as<bq::bin<float const&>>(bq::single("one"sv)) == 1.5f);
    BOOST_TEST((view->as<bq::flexarray<float>>(bq::single("floats"sv)) ==
                owning.as<bq::flexarray<float>>(bq::single("floats"sv))));
    BOOST_TEST(
        std::ranges::equal(view->as<std::span<float const>>(bq::single("floats"sv)), floats));
    BOOST_TEST(std::ranges::equal(view->as<bq::flexarray_view<float const>>(bq::single("floats"sv)),
                                  floats));
    BOOST_TEST(view->as<int>(bq::single("missing"sv), 7) == 7);
    BOOST_TEST(!view->as<int>(bq::single("text"sv), std::nullopt).has_value());
    BOOST_TEST(view->as<float const&>(bq::single("missing"sv), nullptr) == nullptr);
}

// Spec "Document View" 4: borrowing a misaligned Payload fails; copying targets copy.
void check_misaligned_floats(bq::doc_view const& view) {
    auto const& node = view.at(bq::single("floats"sv));
    BOOST_TEST_REQUIRE(reinterpret_cast<std::uintptr_t>(node.payload().data()) % alignof(float) !=
                       0);
    BOOST_CHECK_EXCEPTION(std::ignore = node.as<std::span<float const>>(), bq::conversion_error,
                          bq::test::has_reason(bq::conversion_reason::insufficient_alignment));
    BOOST_TEST(std::ranges::equal(node.as<bq::flexarray<float>>(), floats));
    BOOST_TEST(view.as<bq::bin<float>>(bq::single("single"sv)) == 1.5f);
}

BOOST_AUTO_TEST_CASE(a_payload_written_without_alignment_borrows_only_when_aligned) {
    bq::doc document;
    document.put(bq::single("single"sv), bq::bin<float>{1.5f});
    document.put(bq::single("floats"sv), std::span<float const>(floats));
    auto const input = encoded(document, {.max_alignment = 1});
    BOOST_TEST_REQUIRE(floats_offset(input) % alignof(float) != 0);
    std::byte storage[256];
    auto const view = bq::bqd.view(place(storage, input, 0));
    BOOST_TEST_REQUIRE(view.has_value());
    check_misaligned_floats(*view);
}

BOOST_AUTO_TEST_CASE(a_base_offset_by_one_byte_borrows_only_when_aligned) {
    bq::doc document;
    document.put(bq::single("single"sv), bq::bin<float>{1.5f});
    document.put(bq::single("floats"sv), std::span<float const>(floats));
    auto const input = encoded(document);
    BOOST_TEST_REQUIRE(floats_offset(input) % alignof(float) == 0);
    std::byte storage[256];
    auto const view = bq::bqd.view(place(storage, input, 1));
    BOOST_TEST_REQUIRE(view.has_value());
    check_misaligned_floats(*view);
}

BOOST_AUTO_TEST_CASE(traversal_walks_a_view_with_const_nodes) {
    auto const input = encoded(sample_tree);
    auto view = bq::bqd.view(input);
    BOOST_TEST_REQUIRE(view.has_value());
    std::vector<std::string> locators;
    auto const* const hit = bq::traversal::pre(*view, [&](auto const& node) {
        static_assert(std::is_same_v<decltype(node.tree()), bq::doc_view_node const&>);
        static_assert(std::is_same_v<decltype(node.key()), std::string_view const*>);
        BOOST_TEST(&view->at(node.to_path()) == &node.tree());
        locators.push_back(node.to_locator());
    });
    static_assert(std::is_same_v<decltype(hit), bq::doc_view_node const* const>);
    BOOST_TEST(hit == nullptr);
    BOOST_TEST((locators == std::vector<std::string>{"", "name#0", "server#0", "server#0/host#0",
                                                     "server#0/port#0", "tag#0", "tag#1"}));
}

BOOST_AUTO_TEST_SUITE_END()
