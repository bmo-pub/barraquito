#include <bq/functional.hpp>

#include <boost/test/unit_test.hpp>

#include <memory>
#include <string>
#include <type_traits>

namespace {

struct move_only {
    std::unique_ptr<int> value;
};

consteval bool noop_runs_in_constant_expression() {
    int counter = 1;
    bq::noop();
    bq::noop(counter, 2, "text", nullptr);
    return counter == 1;
}

static_assert(noop_runs_in_constant_expression());
static_assert(std::is_same_v<decltype(bq::noop()), void>);
static_assert(std::is_same_v<decltype(bq::noop(1, 2.0, "x")), void>);
static_assert(noexcept(bq::noop()));
static_assert(noexcept(bq::noop(1, 2.0, "x")));
static_assert(std::is_invocable_v<decltype(bq::noop) const&>);
static_assert(std::is_invocable_v<decltype(bq::noop) const&, move_only>);
static_assert(std::is_invocable_v<decltype(bq::noop) const&, move_only&, move_only const&>);
static_assert(std::is_nothrow_invocable_r_v<void, decltype(bq::noop) const&, int&, std::string&&>);

} // namespace

BOOST_AUTO_TEST_SUITE(functional)

BOOST_AUTO_TEST_CASE(noop_accepts_no_arguments) {
    bq::noop();
}

BOOST_AUTO_TEST_CASE(noop_leaves_its_arguments_unchanged) {
    int number = 7;
    std::string text = "kept";
    move_only owner{std::make_unique<int>(3)};

    bq::noop(number, text, owner, std::move(owner), 1, "literal");

    BOOST_TEST(number == 7);
    BOOST_TEST(text == "kept");
    BOOST_REQUIRE(owner.value);
    BOOST_TEST(*owner.value == 3);
}

BOOST_AUTO_TEST_CASE(noop_is_usable_as_a_callback_object) {
    auto copy = bq::noop;
    auto call = [](auto const& callback, int& value) { callback(value); };
    int value = 5;

    call(copy, value);
    call(bq::noop, value);

    BOOST_TEST(value == 5);
}

BOOST_AUTO_TEST_SUITE_END()
