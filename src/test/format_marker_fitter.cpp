#include <bq/doc.hpp>
#include <bq/format/detail/marker_fitter.hpp>
#include <bq/make_tree.hpp>

#include "json_support.hpp"

#include <boost/test/unit_test.hpp>

#include <string_view>
#include <utility>

namespace {

using namespace std::string_view_literals;

using bq::format::detail::native::key_mapper;
using bq::format::detail::native::marker_fitter;
using bq::format::detail::native::value_kind;
using bq::test::documents;

// One mapping as a Native reader builds it: each member name goes through the Key mapping and the
// fitter, then the mapping is fitted.
template <class Tree>
class mapping_under_test {
public:
    mapping_under_test& member(std::string_view name, Tree value, value_kind kind) {
        auto const mapped = keys_.map(name);
        fitter_.add_member(mapped, tree_.children().size());
        tree_.children().emplace_back(mapped.key).second = std::move(value);
        fitter_.record(mapped.role, kind);
        return *this;
    }

    mapping_under_test& text(std::string_view name, std::string_view value) {
        return member(name, bq::make_tree<Tree>({{bq::self, value}}), value_kind::string);
    }

    mapping_under_test& number(std::string_view name, std::string_view value) {
        return member(name, bq::make_tree<Tree>({{bq::self, value}}), value_kind::other);
    }

    mapping_under_test& sequence(std::string_view name, Tree value) {
        return member(name, std::move(value), value_kind::sequence);
    }

    mapping_under_test& sequence_of_single_members(std::string_view name, Tree value) {
        return member(name, std::move(value), value_kind::sequence_of_single_members);
    }

    std::pair<value_kind, Tree> fit() {
        auto const kind = fitter_.fit(tree_);
        return {kind, std::move(tree_)};
    }

private:
    Tree tree_;
    key_mapper keys_;
    marker_fitter fitter_;
};

template <class Tree>
Tree fitted(mapping_under_test<Tree>& mapping) {
    return mapping.fit().second;
}

template <class Tree>
Tree items(std::initializer_list<std::string_view> values) {
    Tree sequence;
    for (auto const value : values) {
        sequence.children().emplace_back(""sv).second = bq::make_tree<Tree>({{bq::self, value}});
    }
    return sequence;
}

template <class Tree>
Tree pairs(std::initializer_list<std::pair<std::string_view, std::string_view>> entries) {
    Tree sequence;
    for (auto const& [key, value] : entries) {
        sequence.children().emplace_back(""sv).second = bq::make_tree<Tree>({{key, value}});
    }
    return sequence;
}

} // namespace

BOOST_AUTO_TEST_SUITE(format_marker_fitter)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_mapping_without_candidates_keeps_its_keys, Tree, documents) {
    auto [kind, tree] = mapping_under_test<Tree>().text("a", "1").text("b", "2").fit();
    BOOST_TEST((kind == value_kind::other));
    BOOST_TEST((tree == bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(one_dollar_is_removed_from_a_name_that_starts_with_two, Tree,
                              documents) {
    BOOST_TEST(
        (fitted(mapping_under_test<Tree>().text("$$x", "1").text("$$$", "2").text("a$", "3")) ==
         bq::make_tree<Tree>({{"$x", "1"}, {"$$", "2"}, {"a$", "3"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_key_name_is_decoded_and_a_bad_one_stays_a_key, Tree,
                              documents) {
    BOOST_TEST((fitted(mapping_under_test<Tree>()
                           .text("$b64:AAE", "1")
                           .text("$b64:", "2")
                           .text("$b64:!", "3")
                           .text("$$b64:AAE", "4")) ==
                bq::make_tree<Tree>(
                    {{"\x00\x01"sv, "1"}, {"$b64:", "2"}, {"$b64:!", "3"}, {"$b64:AAE", "4"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_key_is_no_candidate_but_is_seen_as_a_marker, Tree,
                              documents) {
    key_mapper keys;
    marker_fitter plain;
    plain.add_member(keys.map("$x"), 0);
    BOOST_TEST(!plain.saw_marker());
    marker_fitter binary;
    binary.add_member(keys.map("$b64:aGk"), 0);
    BOOST_TEST(binary.saw_marker());
    marker_fitter payload;
    payload.add_member(keys.map("$"), 0);
    BOOST_TEST(payload.saw_marker());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(one_dollar_string_is_the_payload_and_the_mapping_is_no_pair, Tree,
                              documents) {
    auto [kind, tree] = mapping_under_test<Tree>().text("a", "1").text("$", "p").fit();
    BOOST_TEST((kind == value_kind::other));
    BOOST_TEST((tree == bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_dollar_that_does_not_fit_stays_a_key, Tree, documents) {
    BOOST_TEST(
        (fitted(mapping_under_test<Tree>().number("$", "1")) == bq::make_tree<Tree>({{"$", "1"}})));
    BOOST_TEST((fitted(mapping_under_test<Tree>().text("$", "p").text("$", "q")) ==
                bq::make_tree<Tree>({{"$", "p"}, {"$", "q"}})));
    BOOST_TEST((fitted(mapping_under_test<Tree>().sequence("$", items<Tree>({"x"}))) ==
                bq::make_tree<Tree>({{"$", {{bq::append(""sv), "x"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_lone_b64_string_is_a_binary_payload, Tree, documents) {
    auto [kind, tree] = mapping_under_test<Tree>().text("$b64", "AAE").fit();
    BOOST_TEST((kind == value_kind::payload));
    BOOST_TEST((tree == bq::make_tree<Tree>({{bq::self, "\x00\x01"sv}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_b64_that_does_not_fit_stays_a_key, Tree, documents) {
    BOOST_TEST((fitted(mapping_under_test<Tree>().text("$b64", "!")) ==
                bq::make_tree<Tree>({{"$b64", "!"}})));
    BOOST_TEST((fitted(mapping_under_test<Tree>().text("$b64", "AAE").text("a", "1")) ==
                bq::make_tree<Tree>({{"$b64", "AAE"}, {"a", "1"}})));
    BOOST_TEST((fitted(mapping_under_test<Tree>().number("$b64", "1")) ==
                bq::make_tree<Tree>({{"$b64", "1"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(b64_fits_before_dollar, Tree, documents) {
    BOOST_TEST((fitted(mapping_under_test<Tree>().text("$b64", "AAE").text("$", "p")) ==
                bq::make_tree<Tree>({{bq::self, "p"}, {"$b64", "AAE"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(items_with_a_key_and_a_payload_repeat_the_key, Tree, documents) {
    auto [kind, tree] = mapping_under_test<Tree>()
                            .text("$", "p")
                            .sequence("$items", items<Tree>({"1", "2"}))
                            .text("$key", "k")
                            .fit();
    BOOST_TEST((kind == value_kind::other));
    BOOST_TEST(
        (tree == bq::make_tree<Tree>(
                     {{bq::self, "p"}, {bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(items_without_a_key_use_the_empty_key, Tree, documents) {
    BOOST_TEST((fitted(mapping_under_test<Tree>().sequence("$items", items<Tree>({"1", "2"}))) ==
                bq::make_tree<Tree>({{bq::append(""sv), "1"}, {bq::append(""sv), "2"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(items_with_wrong_counts_stay_keys, Tree, documents) {
    auto const one = items<Tree>({"1"});
    auto const two_items =
        fitted(mapping_under_test<Tree>().sequence("$items", one).sequence("$items", one));
    BOOST_TEST((two_items == bq::make_tree<Tree>({{"$items", {{bq::append(""sv), "1"}}},
                                                  {"$items", {{bq::append(""sv), "1"}}}})));
    auto const two_keys = fitted(
        mapping_under_test<Tree>().text("$key", "a").text("$key", "b").sequence("$items", one));
    BOOST_TEST(
        (two_keys == bq::make_tree<Tree>(
                         {{"$key", "a"}, {"$key", "b"}, {"$items", {{bq::append(""sv), "1"}}}})));
    auto const other_key =
        fitted(mapping_under_test<Tree>().text("a", "x").sequence("$items", one));
    BOOST_TEST(
        (other_key == bq::make_tree<Tree>({{"a", "x"}, {"$items", {{bq::append(""sv), "1"}}}})));
    auto const number_key =
        fitted(mapping_under_test<Tree>().number("$key", "1").sequence("$items", one));
    BOOST_TEST((number_key ==
                bq::make_tree<Tree>({{"$key", "1"}, {"$items", {{bq::append(""sv), "1"}}}})));
    BOOST_TEST((fitted(mapping_under_test<Tree>().text("$items", "x")) ==
                bq::make_tree<Tree>({{"$items", "x"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(pairs_with_a_payload_keep_order_and_repeats, Tree, documents) {
    auto [kind, tree] =
        mapping_under_test<Tree>()
            .sequence_of_single_members("$pairs", pairs<Tree>({{"a", "1"}, {"b", "2"}, {"a", "3"}}))
            .text("$", "p")
            .fit();
    BOOST_TEST((kind == value_kind::other));
    BOOST_TEST((tree == bq::make_tree<Tree>({{bq::self, "p"},
                                             {bq::append("a"sv), "1"},
                                             {bq::append("b"sv), "2"},
                                             {bq::append("a"sv), "3"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(pairs_that_do_not_fit_stay_keys, Tree, documents) {
    auto const plain = items<Tree>({"1"});
    BOOST_TEST((fitted(mapping_under_test<Tree>().sequence("$pairs", plain)) ==
                bq::make_tree<Tree>({{"$pairs", {{bq::append(""sv), "1"}}}})));
    auto const with_key =
        fitted(mapping_under_test<Tree>()
                   .sequence_of_single_members("$pairs", pairs<Tree>({{"a", "1"}}))
                   .text("$key", "k"));
    BOOST_TEST((with_key == bq::make_tree<Tree>(
                                {{"$pairs", {{bq::append(""sv), {{"a", "1"}}}}}, {"$key", "k"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_sequence_knows_when_all_its_values_are_single_members, Tree,
                              documents) {
    marker_fitter single;
    single.record(bq::format::detail::native::marker::none, value_kind::single_member);
    BOOST_TEST((single.sequence_value() == value_kind::sequence_of_single_members));
    single.record(bq::format::detail::native::marker::none, value_kind::string);
    BOOST_TEST((single.sequence_value() == value_kind::sequence));
}

BOOST_AUTO_TEST_SUITE_END()
