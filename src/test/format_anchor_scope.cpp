#include <bq/format/yaml/detail/anchor_scope.hpp>

#include <boost/test/unit_test.hpp>

#include <string>

namespace {

using bq::format::yaml::detail::anchor_lookup;
using bq::format::yaml::detail::anchor_scope;

} // namespace

BOOST_AUTO_TEST_SUITE(format_anchor_scope)

BOOST_AUTO_TEST_CASE(a_name_without_a_definition_is_unknown) {
    anchor_scope scope;
    BOOST_TEST((scope.resolve("a") == anchor_lookup::unknown));
    BOOST_TEST((scope.resolve("") == anchor_lookup::unknown));
    scope.define("");
    scope.open("");
    BOOST_TEST((scope.resolve("") == anchor_lookup::unknown));
}

BOOST_AUTO_TEST_CASE(a_defined_scalar_anchor_is_found) {
    anchor_scope scope;
    scope.define("a");
    BOOST_TEST((scope.resolve("a") == anchor_lookup::found));
    BOOST_TEST((scope.resolve("b") == anchor_lookup::unknown));
}

BOOST_AUTO_TEST_CASE(an_alias_inside_its_own_open_container_is_recursive) {
    anchor_scope scope;
    scope.open("a");
    BOOST_TEST((scope.resolve("a") == anchor_lookup::recursive));
    scope.open("");
    BOOST_TEST((scope.resolve("a") == anchor_lookup::recursive));
    BOOST_TEST(scope.close().empty());
    BOOST_TEST(scope.close() == "a");
    BOOST_TEST((scope.resolve("a") == anchor_lookup::found));
}

BOOST_AUTO_TEST_CASE(a_redefined_name_replaces_the_earlier_one) {
    anchor_scope scope;
    scope.define("a");
    scope.open("a");
    BOOST_TEST((scope.resolve("a") == anchor_lookup::recursive));
    scope.open("b");
    scope.define("b");
    BOOST_TEST((scope.resolve("b") == anchor_lookup::found));
    BOOST_TEST(scope.close() == "b");
    BOOST_TEST(scope.close() == "a");
}

BOOST_AUTO_TEST_CASE(containers_without_a_name_do_not_change_resolve) {
    anchor_scope scope;
    scope.open("");
    BOOST_TEST((scope.resolve("a") == anchor_lookup::unknown));
    scope.define("a");
    scope.open("");
    BOOST_TEST((scope.resolve("a") == anchor_lookup::found));
    BOOST_TEST(scope.close().empty());
    BOOST_TEST(scope.close().empty());
    BOOST_TEST((scope.resolve("a") == anchor_lookup::found));
}

BOOST_AUTO_TEST_CASE(a_name_redefined_inside_its_own_open_ancestor_is_found) {
    anchor_scope scope;
    scope.open("a");
    scope.open("");
    scope.define("a");
    BOOST_TEST((scope.resolve("a") == anchor_lookup::found));
    BOOST_TEST(scope.close().empty());
    BOOST_TEST(scope.close() == "a");
}

BOOST_AUTO_TEST_CASE(a_closed_name_stays_valid_after_the_input_text_is_gone) {
    anchor_scope scope;
    std::string name = "a";
    scope.open(name);
    name = "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz";
    BOOST_TEST(scope.close() == "a");
}

BOOST_AUTO_TEST_SUITE_END()
