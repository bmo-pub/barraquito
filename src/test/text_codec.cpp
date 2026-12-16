#include <bq/codec/scalar.hpp>
#include <bq/codec/text.hpp>
#include <bq/doc.hpp>
#include <bq/flexarray.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using bq::test::byte_tree;
using bq::test::counting_resource;
using bq::test::has_reason;
using bq::test::misaligned_allocator;
using bq::test::on_resource;
using bq::test::payload_tags;
using bq::test::readable_as;
using bq::test::switchable_resource;
using bq::test::writable;

template <class C = char, class Tree>
std::basic_string<C> stored(Tree const& t) {
    auto const& payload = t.payload();
    std::basic_string<C> units(payload.size() / sizeof(C), C{});
    if (!payload.empty()) {
        std::memcpy(units.data(), payload.data(), payload.size());
    }
    return units;
}

template <class Tag, class C, class Allocator = bq::aligned_allocator<std::byte>>
bq::tree<bq::flexarray<std::byte, Tag, Allocator>> holding(std::basic_string_view<C> units,
                                                           Allocator const& allocator = {}) {
    bq::flexarray<std::byte, Tag, Allocator> bytes(units.size() * sizeof(C), allocator);
    if (!units.empty()) {
        std::memcpy(bytes.data(), units.data(), bytes.size());
    }
    return bq::tree<bq::flexarray<std::byte, Tag, Allocator>>(std::move(bytes));
}

template <class Tag>
byte_tree<Tag> holding(char const* text) {
    return holding<Tag>(std::string_view(text));
}

enum plain_enum { plain_value };
enum class scoped_enum { value };

struct converts_to_int {
    operator int() const { return 1; }
};

struct converts_to_string_view {
    operator std::string_view() const { return "text"; }
};

template <class C>
std::basic_string<C> sample_units() {
    std::basic_string<C> units{C('a'), C{}, C('z')};
    if constexpr (sizeof(C) == 1) {
        units += {static_cast<C>(0xC3), static_cast<C>(0xA9)};
    } else {
        units += static_cast<C>(0xE9);
    }
    units += C{};
    return units;
}

template <class C>
std::basic_string<C> heap_sample_units() {
    std::basic_string<C> units;
    while (units.size() * sizeof(C) <= bq::test::inline_capacity_bytes) {
        units += sample_units<C>();
    }
    return units;
}

} // namespace

BOOST_AUTO_TEST_SUITE(text_codec)

BOOST_AUTO_TEST_CASE_TEMPLATE(integer_write_stores_decimal_text_that_reads_back, Tag,
                              payload_tags) {
    byte_tree<Tag> t;
    t.put(-1234);
    BOOST_TEST(stored(t) == "-1234");
    static_assert(std::same_as<decltype(t.template as<int>()), int>);
    BOOST_TEST(t.template as<int>() == -1234);
    BOOST_TEST(holding<Tag>("42").template as<int>() == 42);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(integer_reads_reject_anything_but_complete_decimal_text, Tag,
                              payload_tags) {
    for (char const* text : {"", " 42", "42 ", "\t42", "42\n", "4 2", "42x", "+42", "0x2A", "--1",
                             "-", "4.0", "1e3"}) {
        auto const t = holding<Tag>(text);
        BOOST_CHECK_EXCEPTION(std::ignore = t.template as<int>(), bq::conversion_error,
                              has_reason(bq::conversion_reason::invalid_text));
        BOOST_TEST(!t.template as<int>(std::nullopt).has_value());
        BOOST_TEST(t.template as<int>(7) == 7);
    }
    BOOST_TEST(holding<Tag>("007").template as<int>() == 7);
    BOOST_TEST(holding<Tag>("-0").template as<int>() == 0);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(integer_reads_report_values_outside_the_type_range, Tag,
                              payload_tags) {
    for (char const* text : {"2147483648", "-2147483649", "99999999999999999999999"}) {
        auto const t = holding<Tag>(text);
        BOOST_CHECK_EXCEPTION(std::ignore = t.template as<int>(), bq::conversion_error,
                              has_reason(bq::conversion_reason::out_of_range));
        BOOST_TEST(t.template as<int>(7) == 7);
    }
    BOOST_TEST(holding<Tag>("2147483647").template as<int>() == 2147483647);
    BOOST_TEST(holding<Tag>("-2147483648").template as<int>() == -2147483647 - 1);
}

using integer_types =
    boost::mpl::list<signed char, unsigned char, short, unsigned short, int, unsigned int, long,
                     unsigned long, long long, unsigned long long>;

BOOST_AUTO_TEST_CASE_TEMPLATE(every_integer_type_round_trips_its_limits_as_decimal_text, T,
                              integer_types) {
    using limits = std::numeric_limits<T>;
    byte_tree<void> t;
    t.put(limits::max());
    BOOST_TEST(stored(t) == std::to_string(limits::max()));
    static_assert(std::same_as<decltype(t.as<T>()), T>);
    BOOST_TEST(t.as<T>() == limits::max());
    t.put(limits::min());
    BOOST_TEST(stored(t) == std::to_string(limits::min()));
    BOOST_TEST(t.as<T>() == limits::min());
}

BOOST_AUTO_TEST_CASE(small_character_sized_integers_use_numeric_text_and_ranges) {
    byte_tree<void> t;
    t.put(static_cast<signed char>(42));
    BOOST_TEST(stored(t) == "42");
    t.put(static_cast<unsigned char>(200));
    BOOST_TEST(stored(t) == "200");
    BOOST_TEST(t.as<unsigned char>() == 200);
    BOOST_TEST(holding<void>("-128").as<signed char>() == -128);
    BOOST_TEST(holding<void>("std::int8_t").as<std::int8_t>(std::int8_t{5}) == 5);
    BOOST_CHECK_EXCEPTION(std::ignore = holding<void>("128").as<signed char>(),
                          bq::conversion_error, has_reason(bq::conversion_reason::out_of_range));
    BOOST_CHECK_EXCEPTION(std::ignore = holding<void>("256").as<std::uint8_t>(),
                          bq::conversion_error, has_reason(bq::conversion_reason::out_of_range));
    BOOST_CHECK_EXCEPTION(std::ignore = holding<void>("-1").as<unsigned char>(),
                          bq::conversion_error, has_reason(bq::conversion_reason::invalid_text));
    BOOST_CHECK_EXCEPTION(std::ignore =
                              holding<void>("18446744073709551616").as<unsigned long long>(),
                          bq::conversion_error, has_reason(bq::conversion_reason::out_of_range));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(booleans_use_exactly_lowercase_true_and_false, Tag, payload_tags) {
    byte_tree<Tag> t;
    t.put(true);
    BOOST_TEST(stored(t) == "true");
    static_assert(std::same_as<decltype(t.template as<bool>()), bool>);
    BOOST_TEST(t.template as<bool>() == true);
    t.put(false);
    BOOST_TEST(stored(t) == "false");
    BOOST_TEST(t.template as<bool>() == false);

    for (char const* text :
         {"", "True", "TRUE", "1", "0", "yes", " true", "true ", "falsey", "t"}) {
        auto const invalid = holding<Tag>(text);
        BOOST_CHECK_EXCEPTION(std::ignore = invalid.template as<bool>(), bq::conversion_error,
                              has_reason(bq::conversion_reason::invalid_text));
        BOOST_TEST(!invalid.template as<bool>(std::nullopt).has_value());
    }
}

using floating_types = boost::mpl::list<float, double, long double>;

std::size_t significant_digits(std::string_view text) {
    auto const mantissa = text.substr(0, text.find_first_of("eE"));
    auto const first = mantissa.find_first_of("123456789");
    if (first == std::string_view::npos) {
        return 0;
    }
    return std::ranges::count_if(mantissa.substr(first),
                                 [](char c) { return c >= '0' && c <= '9'; });
}

BOOST_AUTO_TEST_CASE(floating_point_writes_use_shortest_general_format) {
    byte_tree<void> t;
    t.put(0.1);
    BOOST_TEST(stored(t) == "0.1");
    t.put(-2.5f);
    BOOST_TEST(stored(t) == "-2.5");
    t.put(1e300);
    BOOST_TEST(stored(t) == "1e+300");
    t.put(100.0);
    BOOST_TEST(stored(t) == "100");
}

BOOST_AUTO_TEST_CASE(long_double_writes_are_shortest_or_read_back_exactly) {
    byte_tree<void> t;
    t.put(1.25e-7L);
    if constexpr (bq::detail::scalar_codec::writes_shortest_text<long double>) {
        BOOST_TEST(stored(t) == "1.25e-07");
    } else {
        BOOST_TEST(significant_digits(stored(t)) ==
                   std::size_t(std::numeric_limits<long double>::max_digits10));
        BOOST_TEST(t.as<long double>() == 1.25e-7L);
        if constexpr (std::numeric_limits<long double>::digits == 64) {
            t.put(0.1L);
            BOOST_TEST(stored(t) == "0.100000000000000000001");
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floating_point_values_round_trip_exactly, T, floating_types) {
    using limits = std::numeric_limits<T>;
    byte_tree<void> t;
    for (T value : {T(0.1), T(1) / T(3), limits::max(), limits::lowest(), limits::min(),
                    limits::denorm_min(), limits::epsilon(), T(-0.0)}) {
        t.put(value);
        static_assert(std::same_as<decltype(t.as<T>()), T>);
        BOOST_TEST(t.as<T>() == value);
        BOOST_TEST(std::signbit(t.as<T>()) == std::signbit(value));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floating_point_supports_nonfinite_values, T, floating_types) {
    using limits = std::numeric_limits<T>;
    byte_tree<void> t;
    t.put(limits::infinity());
    BOOST_TEST(stored(t) == "inf");
    BOOST_TEST(t.as<T>() == limits::infinity());
    t.put(-limits::infinity());
    BOOST_TEST(stored(t) == "-inf");
    BOOST_TEST(t.as<T>() == -limits::infinity());
    t.put(limits::quiet_NaN());
    BOOST_TEST(std::isnan(t.as<T>()));

    for (char const* text : {"inf", "INF", "infinity", "-Infinity"}) {
        BOOST_TEST(std::isinf(holding<void>(text).as<T>()));
    }
    for (char const* text : {"nan", "NaN", "-nan", "nan(123)"}) {
        BOOST_TEST(std::isnan(holding<void>(text).as<T>()));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floating_point_reads_are_strict_decimal_text, T, floating_types) {
    BOOST_TEST(holding<void>("1.5e3").as<T>() == T(1500));
    BOOST_TEST(holding<void>("-.5").as<T>() == T(-0.5));
    BOOST_TEST(holding<void>("7").as<T>() == T(7));
    for (char const* text : {"", " 1.5", "1.5 ", "+1.5", "1.5f", "0x1p3", "1,5", "e3", "infx",
                             "infin", "nan(", "nan(a b)", "nanx", "-", "--inf"}) {
        auto const t = holding<void>(text);
        BOOST_CHECK_EXCEPTION(std::ignore = t.as<T>(), bq::conversion_error,
                              has_reason(bq::conversion_reason::invalid_text));
        BOOST_TEST(t.as<T>(T(9)) == T(9));
    }
    BOOST_CHECK_EXCEPTION(std::ignore = holding<void>("1e99999").as<T>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::out_of_range));
}

template <class T>
std::vector<char const*> out_of_range_texts() {
    if constexpr (std::same_as<T, long double>) {
        return {"1e5000", "-1e5000", "1e-5000"};
    } else {
        return {"1e400", "-1e400", "1e-400"};
    }
}

template <class T>
std::string written_text(T value) {
    byte_tree<void> t;
    t.put(value);
    return stored(t);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floating_point_reads_report_the_same_reason_on_every_library, T,
                              floating_types) {
    for (char const* text : out_of_range_texts<T>()) {
        BOOST_TEST_CONTEXT(text) {
            BOOST_CHECK_EXCEPTION(std::ignore = holding<void>(text).as<T>(), bq::conversion_error,
                                  has_reason(bq::conversion_reason::out_of_range));
        }
    }
    for (char const* text : bq::test::non_decimal_number_texts) {
        BOOST_TEST_CONTEXT(text) {
            BOOST_CHECK_EXCEPTION(std::ignore = holding<void>(text).as<T>(), bq::conversion_error,
                                  has_reason(bq::conversion_reason::invalid_text));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floating_point_reads_accept_the_same_text_on_every_library, T,
                              floating_types) {
    using limits = std::numeric_limits<T>;
    BOOST_TEST(holding<void>("inf").as<T>() == limits::infinity());
    BOOST_TEST(holding<void>("-inf").as<T>() == -limits::infinity());
    BOOST_TEST(std::isnan(holding<void>("nan(abc)").as<T>()));
    BOOST_TEST(holding<void>(".5").as<T>() == T(0.5));
    BOOST_TEST(holding<void>("5.").as<T>() == T(5));
    auto const subnormal =
        holding<void>(written_text(limits::denorm_min()).c_str()).template as<T>();
    BOOST_TEST(std::fpclassify(subnormal) == FP_SUBNORMAL);
    BOOST_TEST(subnormal == limits::denorm_min());
    BOOST_TEST(holding<void>(written_text(limits::max()).c_str()).template as<T>() ==
               limits::max());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(strings_store_exactly_their_explicit_length, Tag, payload_tags) {
    using namespace std::string_literals;
    byte_tree<Tag> t;
    t.put("a\0b\0"s);
    BOOST_TEST(stored(t) == "a\0b\0"s);
    t.put(std::string_view("xyz\0\0", 5));
    BOOST_TEST(stored(t) == "xyz\0\0"s);
    std::string const named = "named";
    t.put(named);
    BOOST_TEST(stored(t) == "named");
    t.put(std::string());
    BOOST_TEST(t.payload().empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(string_reads_copy_and_view_reads_borrow, Tag, payload_tags) {
    using namespace std::string_literals;
    auto t = holding<Tag>(std::string_view("a\0b\0", 4));
    static_assert(std::same_as<decltype(t.template as<std::string>()), std::string>);
    BOOST_TEST(t.template as<std::string>() == "a\0b\0"s);
    static_assert(std::same_as<decltype(t.template as<std::string_view>()), std::string_view>);
    auto const view = t.template as<std::string_view>();
    BOOST_TEST(static_cast<void const*>(view.data()) ==
               static_cast<void const*>(t.payload().data()));
    BOOST_TEST(view == "a\0b\0"s);
    BOOST_TEST(std::as_const(t).template as<std::string_view>().size() == 4u);

    byte_tree<Tag> empty;
    BOOST_TEST(empty.template as<std::string>().empty());
    BOOST_TEST(empty.template as<std::string_view>().empty());
    BOOST_TEST(empty.template as<std::string_view>(std::nullopt).has_value());
}

using character_types = boost::mpl::list<char, wchar_t, char8_t, char16_t, char32_t>;

BOOST_AUTO_TEST_CASE_TEMPLATE(every_character_family_stores_native_code_units, C, character_types) {
    auto const units = sample_units<C>();
    byte_tree<void> t;
    t.put(units);
    BOOST_TEST(t.payload().size() == units.size() * sizeof(C));
    BOOST_TEST((stored<C>(t) == units));
    t.put(std::basic_string<C>());
    BOOST_TEST(t.payload().empty());
    t.put(std::basic_string_view<C>(units).substr(1));
    BOOST_TEST((stored<C>(t) == units.substr(1)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_character_family_reads_owning_strings_and_views, C,
                              character_types) {
    auto const units = sample_units<C>();
    auto t = holding<void>(std::basic_string_view<C>(units));
    static_assert(
        std::same_as<decltype(t.template as<std::basic_string<C>>()), std::basic_string<C>>);
    BOOST_TEST((t.template as<std::basic_string<C>>() == units));
    auto const view = t.template as<std::basic_string_view<C>>();
    BOOST_TEST(static_cast<void const*>(view.data()) ==
               static_cast<void const*>(t.payload().data()));
    BOOST_TEST((view == units));
    BOOST_TEST((std::as_const(t).template as<std::basic_string_view<C>>() == units));

    byte_tree<void> empty;
    BOOST_TEST(empty.template as<std::basic_string<C>>().empty());
    BOOST_TEST(empty.template as<std::basic_string_view<C>>().empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(string_reads_check_divisibility_and_views_check_alignment, C,
                              character_types) {
    auto const units = heap_sample_units<C>();
    auto misaligned =
        holding<void>(std::basic_string_view<C>(units), misaligned_allocator<std::byte>());
    BOOST_TEST((misaligned.template as<std::basic_string<C>>() == units));
    if constexpr (alignof(C) > 1) {
        BOOST_CHECK_EXCEPTION(std::ignore = misaligned.template as<std::basic_string_view<C>>(),
                              bq::conversion_error,
                              has_reason(bq::conversion_reason::insufficient_alignment));
        BOOST_TEST(!misaligned.template as<std::basic_string_view<C>>(std::nullopt).has_value());
    }
    if constexpr (sizeof(C) > 1) {
        auto ragged = holding<void>(std::string_view("abc"));
        BOOST_CHECK_EXCEPTION(std::ignore = ragged.template as<std::basic_string<C>>(),
                              bq::conversion_error,
                              has_reason(bq::conversion_reason::incompatible_size));
        BOOST_CHECK_EXCEPTION(std::ignore = ragged.template as<std::basic_string_view<C>>(),
                              bq::conversion_error,
                              has_reason(bq::conversion_reason::incompatible_size));
    }
}

BOOST_AUTO_TEST_CASE(wide_strings_are_not_transcoded_or_parsed_as_numbers) {
    byte_tree<void> t;
    t.put(std::u16string_view(u"42"));
    BOOST_TEST(t.payload().size() == 2 * sizeof(char16_t));
    BOOST_TEST(!t.as<int>(std::nullopt).has_value());
    BOOST_TEST(t.as<std::string>().size() == 4u);
    t.put(std::u8string_view(u8"\u00e9"));
    BOOST_TEST(stored(t) == "\xC3\xA9");
    BOOST_TEST((t.as<std::u8string>() == u8"\u00e9"));
}

BOOST_AUTO_TEST_CASE(literals_and_arrays_omit_exactly_one_final_nul) {
    using namespace std::string_literals;
    byte_tree<void> t;
    t.put("a\0b");
    BOOST_TEST(stored(t) == "a\0b"s);
    char const terminated[] = {'a', '\0', 'b', '\0'};
    char const unterminated[] = {'a', 'b'};
    t.put(terminated);
    BOOST_TEST(stored(t) == "a\0b"s);
    t.put(unterminated);
    BOOST_TEST(stored(t) == "ab");
    t.put("");
    BOOST_TEST(t.payload().empty());
    t.put("a\0");
    BOOST_TEST(stored(t) == "a\0"s);
    t.put("a\0\0");
    BOOST_TEST(stored(t) == "a\0\0"s);
    t.put(std::string_view{terminated, 4});
    BOOST_TEST(stored(t) == "a\0b\0"s);
    char mutable_array[] = {'x', 'y', '\0'};
    t.put(mutable_array);
    BOOST_TEST(stored(t) == "xy");
}

BOOST_AUTO_TEST_CASE(raw_pointers_stop_at_the_first_nul) {
    char const terminated[] = {'a', '\0', 'b', '\0'};
    byte_tree<void> t;
    char const* pointer = terminated;
    t.put(pointer);
    BOOST_TEST(stored(t) == "a");
    char text[] = "xyz";
    char* mutable_pointer = text;
    t.put(mutable_pointer);
    BOOST_TEST(stored(t) == "xyz");
    t.put(static_cast<char const*>(""));
    BOOST_TEST(t.payload().empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_character_family_applies_the_array_and_pointer_rules, C,
                              character_types) {
    C const terminated[] = {C('a'), C{}, C('b'), C{}, C{}};
    C unterminated[] = {C('a'), C('b')};
    C const empty[] = {C{}};
    byte_tree<void> t;
    t.put(terminated);
    BOOST_TEST((stored<C>(t) == std::basic_string<C>{C('a'), C{}, C('b'), C{}}));
    t.put(unterminated);
    BOOST_TEST((stored<C>(t) == std::basic_string<C>{C('a'), C('b')}));
    t.put(empty);
    BOOST_TEST(t.payload().empty());
    C const* pointer = terminated;
    t.put(pointer);
    BOOST_TEST((stored<C>(t) == std::basic_string<C>{C('a')}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(character_scalars_round_trip_one_native_code_unit, C,
                              character_types) {
    byte_tree<void> t;
    t.put(C('A'));
    BOOST_TEST((stored<C>(t) == std::basic_string<C>{C('A')}));
    static_assert(std::same_as<decltype(t.template as<C>()), C>);
    BOOST_TEST((t.template as<C>() == C('A')));
    t.put(C{});
    BOOST_TEST(t.payload().size() == sizeof(C));
    BOOST_TEST((t.template as<C>() == C{}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(character_scalar_reads_need_exactly_one_unit_but_no_alignment, C,
                              character_types) {
    auto const two = std::basic_string<C>{C('a'), C('b')};
    auto const t = holding<void>(std::basic_string_view<C>(two));
    BOOST_CHECK_EXCEPTION(std::ignore = t.template as<C>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_TEST((t.template as<C>(C('z')) == C('z')));
    BOOST_TEST(!byte_tree<void>().template as<C>(std::nullopt).has_value());

    auto const one = std::basic_string<C>{C('q')};
    auto const misaligned =
        holding<void>(std::basic_string_view<C>(one), misaligned_allocator<std::byte>());
    BOOST_TEST((misaligned.template as<C>() == C('q')));
}

BOOST_AUTO_TEST_CASE(classification_follows_the_exact_type) {
    byte_tree<void> t;
    t.put('A');
    BOOST_TEST(stored(t) == "A");
    t.put(static_cast<int>('A'));
    BOOST_TEST(stored(t) == "65");
    t.put(static_cast<signed char>('A'));
    BOOST_TEST(stored(t) == "65");
    t.put(static_cast<unsigned char>('A'));
    BOOST_TEST(stored(t) == "65");
    BOOST_TEST(!t.as<char>(std::nullopt).has_value());
    BOOST_TEST(t.as<signed char>() == 65);
}

BOOST_AUTO_TEST_CASE(binary_requests_and_writes_override_text_interpretation) {
    byte_tree<void> t;
    t.put(bq::bin(static_cast<signed char>(42)));
    BOOST_TEST(stored(t) == "*");
    BOOST_TEST(t.as<bq::bin<signed char>>() == 42);
    BOOST_CHECK_EXCEPTION(std::ignore = t.as<signed char>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::invalid_text));
    BOOST_TEST(t.as<unsigned char&>() == 42);
    BOOST_TEST(&t.as<signed char&>() == static_cast<void*>(t.payload().data()));

    t.put(bq::bin(true));
    BOOST_TEST(t.payload().size() == sizeof(bool));
    BOOST_TEST(t.as<bq::bin<bool>>() == true);
    t.put(bq::bin(7));
    BOOST_TEST(t.payload().size() == sizeof(int));
    BOOST_TEST(t.as<int&>() == 7);

    t.put(bq::bin(u'\u00e9'));
    BOOST_TEST((t.as<bq::bin<char16_t>>() == u'\u00e9'));
    BOOST_TEST(static_cast<void*>(&t.as<char16_t&>()) == static_cast<void*>(t.payload().data()));
    BOOST_TEST((t.as<char16_t>() == u'\u00e9'));
}

BOOST_AUTO_TEST_CASE(unsupported_types_are_not_admitted_through_implicit_conversions) {
    static_assert(!writable<byte_tree<void>&, plain_enum>);
    static_assert(!writable<byte_tree<void>&, scoped_enum>);
    static_assert(!writable<byte_tree<void>&, std::byte>);
    static_assert(!writable<byte_tree<void>&, converts_to_int>);
    static_assert(!writable<byte_tree<void>&, converts_to_string_view>);
    static_assert(!writable<byte_tree<void>&, int*>);
    static_assert(!writable<byte_tree<void>&, std::nullptr_t>);
    static_assert(!writable<byte_tree<void>&, int const(&)[2]>);
    static_assert(!writable<byte_tree<void>&, std::byte const*>);

    static_assert(!readable_as<byte_tree<void>&, plain_enum>);
    static_assert(!readable_as<byte_tree<void>&, scoped_enum>);
    static_assert(!readable_as<byte_tree<void>&, std::byte>);
    static_assert(!readable_as<byte_tree<void>&, converts_to_int>);
    static_assert(!readable_as<byte_tree<void>&, char const*>);
    static_assert(!readable_as<byte_tree<void>&, converts_to_string_view>);

    using float_tree = bq::tree<bq::flexarray<float>>;
    static_assert(!writable<float_tree&, int>);
    static_assert(!writable<float_tree&, std::string>);
    static_assert(!writable<float_tree&, char>);
    static_assert(!writable<float_tree&, char const(&)[3]>);
    static_assert(!readable_as<float_tree&, int>);
    static_assert(!readable_as<float_tree&, std::string_view>);
    static_assert(!readable_as<float_tree&, char>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(string_views_borrow_only_from_lvalue_trees, Tag, payload_tags) {
    using keyed = bq::assoc_tree<std::string, bq::flexarray<std::byte, Tag>>;
    using any_path = decltype(bq::any("a"));
    static_assert(readable_as<byte_tree<Tag>&, std::string_view>);
    static_assert(readable_as<byte_tree<Tag> const&, std::u16string_view>);
    static_assert(readable_as<byte_tree<Tag> const&, std::string_view, std::string_view>);
    static_assert(!readable_as<byte_tree<Tag>, std::string_view>);
    static_assert(!readable_as<byte_tree<Tag>, std::string_view, std::nullopt_t>);
    static_assert(!readable_as<byte_tree<Tag>, std::string_view, std::string_view>);
    static_assert(!readable_as<byte_tree<Tag> const, std::u32string_view>);
    static_assert(!readable_as<byte_tree<Tag>&, std::string_view, std::nullptr_t>);
    static_assert(!readable_as<keyed, std::string_view, any_path>);
    static_assert(readable_as<keyed const&, std::string_view, any_path>);
    static_assert(readable_as<byte_tree<Tag>, std::string>);
    static_assert(readable_as<byte_tree<Tag>, int>);
    static_assert(readable_as<byte_tree<Tag>, char32_t>);
    static_assert(readable_as<keyed, std::u8string, any_path, std::nullopt_t>);

    byte_tree<Tag> t;
    t.put("owned");
    BOOST_TEST(std::move(t).template as<std::string>() == "owned");
    BOOST_TEST(stored(t) == "owned");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_conversions_compose_with_paths_and_policies, Tag, payload_tags) {
    using keyed = bq::assoc_tree<std::string, bq::flexarray<std::byte, Tag>>;
    keyed root;
    auto& name = root.put(bq::append("name"), "value");
    BOOST_TEST(&name == &root.at(bq::any("name")));
    root.put(bq::append("count"), 12u).put(bq::append("ratio"), true);
    BOOST_TEST(root.template as<std::string>(bq::any("name")) == "value");
    BOOST_TEST(root.template as<std::string_view>(bq::any("name")) == "value");
    BOOST_TEST(root.template as<unsigned>(bq::any("count")) == 12u);
    BOOST_TEST(root.template as<bool>(bq::any("count") / bq::any("ratio")) == true);

    BOOST_TEST(root.template as<std::string>(bq::any("missing"), "fallback") == "fallback");
    BOOST_TEST(root.template as<std::string_view>(bq::any("missing"), "spare") == "spare");
    BOOST_TEST(!root.template as<int>(bq::any("missing"), std::nullopt).has_value());
    BOOST_TEST(root.template as<int>(bq::any("name"), 5) == 5);
    BOOST_CHECK_THROW(std::ignore = root.template as<int>(bq::any("missing")),
                      bq::resolution_error);
    BOOST_CHECK_EXCEPTION(std::ignore = root.template as<int>(bq::any("name")),
                          bq::conversion_error, has_reason(bq::conversion_reason::invalid_text));
    BOOST_TEST(root.template as<std::string>("bare") == "");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(string_inputs_may_alias_the_replaced_payload, Tag, payload_tags) {
    byte_tree<Tag> t;
    t.put("hello");
    auto const text = t.template as<std::string_view>();
    t.put(text.substr(1));
    BOOST_TEST(stored(t) == "ello");
    auto const same = t.template as<std::string_view>();
    t.put(same);
    BOOST_TEST(stored(t) == "ello");
    t.put(std::string_view("ab\0cd", 5));
    t.put(t.template as<std::string_view>().data());
    BOOST_TEST(stored(t) == "ab");

    t.put(std::u32string_view(U"wide text"));
    auto const wide = t.template as<std::u32string_view>();
    t.put(wide.substr(5));
    BOOST_TEST((t.template as<std::u32string>() == U"text"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_writes_keep_the_payload_allocator, Tag, payload_tags) {
    counting_resource resource;
    auto t = on_resource<Tag>(resource);
    t.put("text");
    t.put(-42);
    t.put(std::u32string(U"wide"));
    t.put(u'x');
    t.put(false);
    BOOST_TEST(t.payload().get_allocator().resource() == &resource);
    constexpr auto wide_bytes = 4 * sizeof(char32_t);
    static_assert(wide_bytes > bq::test::inline_capacity_bytes);
    BOOST_TEST((resource.allocations ==
                std::vector<bq::test::resource_call>{bq::test::block_call(wide_bytes)}));
    BOOST_TEST(resource.live() == 0u);
    BOOST_TEST(stored(t) == "false");
    t.put(bq::test::long_text('t'));
    BOOST_TEST(resource.allocations.size() == 2u);
    BOOST_TEST(resource.live() == 1u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(failed_text_writes_leave_the_payload_unchanged, Tag, payload_tags) {
    switchable_resource resource;
    auto t = on_resource<Tag>(resource);
    t.put("old");
    resource.failing = true;
    BOOST_CHECK_THROW(t.put(bq::test::long_text('l')), std::bad_alloc);
    BOOST_CHECK_THROW(t.put(std::numeric_limits<std::int64_t>::min()), std::bad_alloc);
    BOOST_CHECK_THROW(t.put(std::u16string(bq::test::inline_capacity_bytes, u'x')), std::bad_alloc);
    BOOST_CHECK_THROW(t.put(std::u32string(U"wide")), std::bad_alloc);
    BOOST_TEST(stored(t) == "old");
    BOOST_TEST(t.payload().get_allocator().resource() == &resource);
    t.put("new");
    BOOST_TEST(stored(t) == "new");
}

BOOST_AUTO_TEST_SUITE_END()
