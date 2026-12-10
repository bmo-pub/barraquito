#include <ryml_private.hpp>

#include <boost/test/unit_test.hpp>

#include <string>
#include <string_view>

namespace {

std::string_view view(c4::csubstr text) {
    return {text.str, text.len};
}

} // namespace

BOOST_AUTO_TEST_SUITE(yaml_rapidyaml)

BOOST_AUTO_TEST_CASE(rapidyaml_parses_a_small_yaml_text) {
    std::string text = "name: barraquito\nitems: [1, &x two, *x]\n";
    ryml::Tree tree = ryml::parse_in_place(ryml::substr(text.data(), text.size()));
    ryml::ConstNodeRef root = tree.crootref();

    BOOST_TEST(root.is_map());
    BOOST_TEST(root.num_children() == 2u);
    BOOST_TEST(view(root["name"].val()) == "barraquito");

    ryml::ConstNodeRef items = root["items"];
    BOOST_TEST(items.is_seq());
    BOOST_TEST(items.num_children() == 3u);
    BOOST_TEST(view(items[0].val()) == "1");
    BOOST_TEST(view(items[1].val()) == "two");
    BOOST_TEST(view(items[1].val_anchor()) == "x");
    BOOST_TEST(items[2].is_val_ref());
    BOOST_TEST(view(items[2].val_ref()) == "x");
}

BOOST_AUTO_TEST_CASE(rapidyaml_assertions_are_off_in_every_variant) {
    BOOST_TEST(RYML_USE_ASSERT == 0);
}

BOOST_AUTO_TEST_SUITE_END()
