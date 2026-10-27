#include <bq/doc.hpp>
#include <bq/flexarray.hpp>
#include <bq/flexarray_codec.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using bq::test::byte_tree;
using bq::test::counting_from;
using bq::test::counting_resource;
using bq::test::default_resource_scope;
using bq::test::has_reason;
using bq::test::keys_of;
using bq::test::misaligned_allocator;
using bq::test::on_resource;
using bq::test::payload_tags;
using bq::test::pmr_byte_tree;
using bq::test::readable_as;
using bq::test::readable_under_no_policy;
using bq::test::switchable_resource;
using bq::test::writable;

struct position;

template <class T>
class propagating_allocator {
public:
    using value_type = T;
    using propagate_on_container_copy_assignment = std::true_type;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::true_type;

    template <class U>
    struct rebind {
        using other = propagating_allocator<U>;
    };

    explicit propagating_allocator(std::pmr::memory_resource& resource) noexcept
        : resource_(&resource) {}

    template <class U>
    propagating_allocator(propagating_allocator<U> const& other) noexcept
        : resource_(other.resource()) {}

    std::pmr::memory_resource* resource() const noexcept { return resource_; }

    T* allocate(std::size_t n) { return static_cast<T*>(resource_->allocate(n * sizeof(T), 64)); }

    void deallocate(T* p, std::size_t n) noexcept { resource_->deallocate(p, n * sizeof(T), 64); }

    template <class U>
    friend bool operator==(propagating_allocator const& a,
                           propagating_allocator<U> const& b) noexcept {
        return a.resource() == b.resource();
    }

private:
    std::pmr::memory_resource* resource_;
};

class equal_counting_resource : public counting_resource {
    bool do_is_equal(memory_resource const& other) const noexcept override {
        return dynamic_cast<equal_counting_resource const*>(&other) != nullptr;
    }
};

struct reading {
    std::int32_t values[bq::test::heap_count<std::int32_t>];
};

template <class Array>
std::vector<typename Array::value_type> elements(Array const& array) {
    return {array.begin(), array.end()};
}

bq::pmr::aligned_allocator<std::byte> pmr_bytes(std::pmr::memory_resource& resource) {
    return bq::pmr::aligned_allocator<std::byte>(&resource);
}

template <class Tag = void, class T, class Allocator = bq::aligned_allocator<std::byte>>
bq::flexarray<std::byte, Tag, Allocator> parsed(std::vector<T> const& values,
                                                Allocator const& allocator = Allocator()) {
    bq::flexarray<std::byte, Tag, Allocator> bytes(values.size() * sizeof(T), allocator);
    if (!bytes.empty()) {
        std::memcpy(bytes.data(), values.data(), bytes.size());
    }
    return bytes;
}

template <class Tag = void, class T, class Allocator = bq::aligned_allocator<std::byte>>
bq::flexarray<std::byte, Tag, Allocator> parsed(std::initializer_list<T> values,
                                                Allocator const& allocator = Allocator()) {
    return parsed<Tag>(std::vector<T>(values), allocator);
}

constexpr std::size_t heap_ints = bq::test::heap_count<int>;

} // namespace

template <class T>
struct bq::allocator_traits<propagating_allocator<T>>
    : std::allocator_traits<propagating_allocator<T>> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = 64;

    template <class U>
    static U* rebind_pointer(T* p) noexcept {
        return static_cast<U*>(static_cast<void*>(p));
    }
};

namespace {

template <class Tag>
using misaligned_byte_tree =
    bq::tree<bq::flexarray<std::byte, Tag, misaligned_allocator<std::byte>>>;
template <class Tag>
using propagating_bytes = bq::flexarray<std::byte, Tag, propagating_allocator<std::byte>>;
using propagating_ints = bq::flexarray<int, void, propagating_allocator<int>>;
template <class Tag>
using propagating_tree = bq::tree<propagating_bytes<Tag>>;

BOOST_AUTO_TEST_SUITE(flexarray_codec)

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_scalar_write_round_trips_through_a_value_read, Tag,
                              payload_tags) {
    byte_tree<Tag> t;
    t.put(bq::bin(0x01020304));
    BOOST_TEST(t.payload().size() == sizeof(int));
    static_assert(std::same_as<decltype(t.template as<bq::bin<int>>()), int>);
    BOOST_TEST(t.template as<bq::bin<int>>() == 0x01020304);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_value_read_requires_exactly_one_object_of_bytes, Tag,
                              payload_tags) {
    byte_tree<Tag> t;
    t.put(bq::bin(std::int16_t{7}));
    BOOST_CHECK_EXCEPTION(std::ignore = t.template as<bq::bin<int>>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_TEST(!t.template as<bq::bin<int>>(std::nullopt).has_value());
    BOOST_TEST(t.template as<bq::bin<int>>(9) == 9);
    t.put(bq::bin(std::int64_t{7}));
    BOOST_TEST(t.template as<bq::bin<int>>(9) == 9);
    BOOST_TEST(byte_tree<Tag>().template as<bq::bin<int>>(9) == 9);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_reference_reads_borrow_the_written_object, Tag, payload_tags) {
    byte_tree<Tag> t;
    t.put(bq::bin(42));
    static_assert(std::same_as<decltype(t.template as<bq::bin<int&>>()), int&>);
    static_assert(std::same_as<decltype(t.template as<int&>()), int&>);
    int& number = t.template as<int&>();
    BOOST_TEST(static_cast<void*>(&number) == static_cast<void*>(t.payload().data()));
    BOOST_TEST(number == 42);
    number = 43;
    BOOST_TEST(&t.template as<bq::bin<int&>>() == &number);
    BOOST_TEST(t.template as<bq::bin<int>>() == 43);

    auto const& view = std::as_const(t);
    static_assert(std::same_as<decltype(view.template as<int const&>()), int const&>);
    static_assert(std::same_as<decltype(view.template as<bq::bin<int const&>>()), int const&>);
    BOOST_TEST(&view.template as<int const&>() == &number);
    BOOST_TEST(view.template as<int const&>(nullptr) == &number);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_reads_check_reference_alignment_but_not_value_alignment, Tag,
                              payload_tags) {
    misaligned_byte_tree<Tag> t;
    t.put(bq::bin(reading{{42}}));
    BOOST_TEST(t.template as<bq::bin<reading>>().values[0] == 42);
    BOOST_CHECK_EXCEPTION(std::ignore = t.template as<reading&>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::insufficient_alignment));
    BOOST_TEST(t.template as<bq::bin<reading&>>(nullptr) == nullptr);
    BOOST_TEST(!t.template as<reading const&>(std::nullopt).has_value());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_reference_reads_need_exactly_one_object_of_bytes, Tag,
                              payload_tags) {
    byte_tree<Tag> t;
    t.put(bq::bin(std::int64_t{1}));
    BOOST_CHECK_EXCEPTION(std::ignore = t.template as<int&>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    byte_tree<Tag> empty;
    BOOST_TEST(empty.template as<int&>(nullptr) == nullptr);
    int spare = 0;
    BOOST_TEST(&t.template as<bq::bin<int&>>(spare) == &spare);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_reference_reads_keep_constness_and_reject_rvalue_trees, Tag,
                              payload_tags) {
    static_assert(readable_as<byte_tree<Tag>&, int&>);
    static_assert(readable_as<byte_tree<Tag> const&, int const&>);
    static_assert(readable_under_no_policy<byte_tree<Tag> const&, int&>);
    static_assert(readable_under_no_policy<byte_tree<Tag> const&, bq::bin<int&>>);
    static_assert(readable_under_no_policy<byte_tree<Tag>, int&>);
    static_assert(readable_under_no_policy<byte_tree<Tag>, int const&>);
    static_assert(readable_under_no_policy<byte_tree<Tag> const, bq::bin<int const&>>);
    static_assert(readable_as<byte_tree<Tag>, bq::bin<int>>);
    static_assert(!readable_as<byte_tree<Tag>&, bq::bin<std::string>>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(span_reads_borrow_parsed_elements, Tag, payload_tags) {
    byte_tree<Tag> t(parsed<Tag>({1, 2, 3}));
    static_assert(std::same_as<decltype(t.template as<std::span<int>>()), std::span<int>>);
    auto const numbers = t.template as<std::span<int>>();
    BOOST_TEST(static_cast<void*>(numbers.data()) == static_cast<void*>(t.payload().data()));
    BOOST_TEST(numbers.size() == 3u);
    numbers[1] = 20;
    auto const read_only = std::as_const(t).template as<std::span<int const>>();
    BOOST_TEST(elements(read_only) == (std::vector{1, 20, 3}));

    byte_tree<Tag> empty;
    BOOST_TEST(empty.template as<std::span<int>>().empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(span_reads_check_divisibility_and_alignment, Tag, payload_tags) {
    byte_tree<Tag> t(parsed<Tag, std::int16_t>({1, 2, 3}));
    BOOST_CHECK_EXCEPTION(std::ignore = t.template as<std::span<int>>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_TEST(!t.template as<std::span<int>>(std::nullopt).has_value());

    misaligned_byte_tree<Tag> misaligned(
        parsed<Tag>(counting_from(1, heap_ints), misaligned_allocator<std::byte>()));
    BOOST_CHECK_EXCEPTION(std::ignore = misaligned.template as<std::span<int>>(),
                          bq::conversion_error,
                          has_reason(bq::conversion_reason::insufficient_alignment));
    BOOST_TEST(misaligned.template as<std::span<std::byte const>>().size() ==
               heap_ints * sizeof(int));
    misaligned_byte_tree<Tag> misaligned_empty;
    BOOST_TEST(misaligned_empty.template as<std::span<int>>().empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(span_reads_keep_constness_and_reject_rvalue_trees, Tag,
                              payload_tags) {
    static_assert(readable_under_no_policy<byte_tree<Tag> const&, std::span<int>>);
    static_assert(readable_under_no_policy<byte_tree<Tag>, std::span<int const>>);
    static_assert(readable_under_no_policy<byte_tree<Tag> const, std::span<int const>>);
    static_assert(!readable_as<byte_tree<Tag>&, std::span<int>, std::nullptr_t>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(fixed_extent_span_reads_require_exactly_the_extent, Tag,
                              payload_tags) {
    byte_tree<Tag> t(parsed<Tag>({1, 2, 3}));
    static_assert(std::same_as<decltype(t.template as<std::span<int, 3>>()), std::span<int, 3>>);
    auto const numbers = t.template as<std::span<int, 3>>();
    BOOST_TEST(static_cast<void*>(numbers.data()) == static_cast<void*>(t.payload().data()));
    BOOST_TEST((std::as_const(t).template as<std::span<int const, 3>>()[2] == 3));

    BOOST_CHECK_EXCEPTION((std::ignore = t.template as<std::span<int, 2>>()), bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_CHECK_EXCEPTION((std::ignore = t.template as<std::span<int, 4>>()), bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_TEST(!(t.template as<std::span<int, 4>>(std::nullopt).has_value()));
    BOOST_CHECK_EXCEPTION((std::ignore = t.template as<std::span<std::int64_t, 1>>()),
                          bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_CHECK_EXCEPTION((std::ignore = t.template as<std::span<int, 0>>()), bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));

    byte_tree<Tag> empty;
    BOOST_TEST((empty.template as<std::span<int, 0>>().empty()));
    BOOST_TEST(!(empty.template as<std::span<int, 1>>(std::nullopt).has_value()));
}

// Only libstdc++ can form std::span types whose extent overflows the byte size.
#if defined(__GLIBCXX__)
BOOST_AUTO_TEST_CASE_TEMPLATE(fixed_extent_span_reads_reject_extents_whose_byte_size_overflows, Tag,
                              payload_tags) {
    constexpr std::size_t wraps_to_zero = SIZE_MAX / sizeof(int) + 1;
    constexpr std::size_t wraps_to_one_int = SIZE_MAX / sizeof(int) + 2;
    byte_tree<Tag> empty;
    BOOST_CHECK_EXCEPTION((std::ignore = empty.template as<std::span<int, wraps_to_zero>>()),
                          bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_TEST(!(empty.template as<std::span<int, wraps_to_zero>>(std::nullopt).has_value()));

    byte_tree<Tag> one(parsed<Tag>({1}));
    BOOST_CHECK_EXCEPTION((std::ignore = one.template as<std::span<int, wraps_to_one_int>>()),
                          bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_TEST(!(one.template as<std::span<int, wraps_to_one_int>>(std::nullopt).has_value()));

    int spare[2] = {8, 9};
    BOOST_TEST((one.template as<std::span<int, 2>>(std::span<int, 2>(spare)).data() == spare));
}
#endif

BOOST_AUTO_TEST_CASE_TEMPLATE(fixed_extent_span_reads_check_alignment_and_borrowing, Tag,
                              payload_tags) {
    misaligned_byte_tree<Tag> misaligned(
        parsed<Tag>(counting_from(1, heap_ints), misaligned_allocator<std::byte>()));
    BOOST_CHECK_EXCEPTION((std::ignore = misaligned.template as<std::span<int, heap_ints>>()),
                          bq::conversion_error,
                          has_reason(bq::conversion_reason::insufficient_alignment));
    misaligned_byte_tree<Tag> misaligned_empty;
    BOOST_TEST((misaligned_empty.template as<std::span<int, 0>>().empty()));

    static_assert(readable_under_no_policy<byte_tree<Tag> const&, std::span<int, 2>>);
    static_assert(readable_under_no_policy<byte_tree<Tag>, std::span<int const, 2>>);
    static_assert(readable_as<byte_tree<Tag> const&, std::span<int const, 2>>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(view_reads_borrow_elements_with_the_requested_tag, Tag,
                              payload_tags) {
    using positions = bq::flexarray_view<float, position>;
    byte_tree<Tag> t(parsed<Tag>({1.0f, 2.0f}));
    static_assert(std::same_as<decltype(t.template as<positions>()), positions>);
    auto const view = t.template as<positions>();
    BOOST_TEST(static_cast<void*>(view.data()) == static_cast<void*>(t.payload().data()));
    view[0] = 5.0f;
    auto const read_only =
        std::as_const(t).template as<bq::flexarray_view<float const, position>>();
    BOOST_TEST(elements(read_only) == (std::vector{5.0f, 2.0f}));

    t.payload().resize(7);
    BOOST_CHECK_EXCEPTION(std::ignore = t.template as<positions>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    misaligned_byte_tree<Tag> misaligned(parsed<Tag>(
        std::vector<float>(bq::test::heap_count<float>, 1.0f), misaligned_allocator<std::byte>()));
    BOOST_TEST(!misaligned.template as<bq::flexarray_view<float>>(std::nullopt).has_value());

    static_assert(readable_under_no_policy<byte_tree<Tag> const&, positions>);
    static_assert(readable_under_no_policy<byte_tree<Tag>, bq::flexarray_view<float const>>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ref_reads_mutate_and_extract_only_the_selected_payload, Tag,
                              payload_tags) {
    using int_ref = bq::flexarray_ref<int, position>;
    byte_tree<Tag> t(parsed<Tag>({1, 2}), {byte_tree<Tag>(parsed<Tag>({9}))});
    static_assert(std::same_as<decltype(t.template as<int_ref>()), int_ref>);
    auto ref = t.template as<int_ref>();
    BOOST_TEST(ref.size() == 2u);
    ref.resize(3, 7);
    BOOST_TEST(t.payload().size() == 3 * sizeof(int));

    auto const extracted = ref.extract();
    static_assert(std::same_as<decltype(ref.extract()), bq::flexarray<int, position>>);
    BOOST_TEST(elements(extracted) == (std::vector{1, 2, 7}));
    BOOST_TEST(t.payload().empty());
    BOOST_TEST(t.children().size() == 1u);
    BOOST_TEST(t.children()[0].template as<bq::bin<int>>() == 9);

    t.payload().resize(3);
    BOOST_CHECK_EXCEPTION(std::ignore = t.template as<int_ref>(), bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_TEST(std::as_const(t).template as<bq::flexarray_ref<std::byte const>>().size() == 3u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ref_reads_need_the_payload_allocator_family_and_keep_constness, Tag,
                              payload_tags) {
    static_assert(readable_as<byte_tree<Tag>&, bq::flexarray_ref<int>>);
    static_assert(readable_as<byte_tree<Tag> const&, bq::flexarray_ref<int const>>);
    static_assert(readable_as<pmr_byte_tree<Tag>&, bq::pmr::flexarray_ref<int>>);
    static_assert(!readable_as<pmr_byte_tree<Tag>&, bq::flexarray_ref<int>>);
    static_assert(!readable_as<byte_tree<Tag>&, bq::pmr::flexarray_ref<int>>);
    static_assert(!readable_as<byte_tree<Tag>&,
                               bq::flexarray_ref<int, void, bq::aligned_allocator<int, 128>>>);
    static_assert(readable_under_no_policy<byte_tree<Tag> const&, bq::flexarray_ref<int>>);
    static_assert(readable_under_no_policy<byte_tree<Tag>, bq::flexarray_ref<int const>>);
    static_assert(readable_under_no_policy<byte_tree<Tag> const, bq::flexarray_ref<int const>>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lvalue_owning_reads_copy_with_the_source_resource, Tag,
                              payload_tags) {
    counting_resource source;
    counting_resource fallback;
    default_resource_scope scope(&fallback);
    pmr_byte_tree<Tag> t(parsed<Tag>({1, 2}, pmr_bytes(source)));

    auto const copy = t.template as<bq::pmr::flexarray<int, position>>();
    static_assert(std::same_as<decltype(t.template as<bq::pmr::flexarray<int, position>>()),
                               bq::pmr::flexarray<int, position>>);
    BOOST_TEST(elements(copy) == (std::vector{1, 2}));
    BOOST_TEST(copy.get_allocator().resource() == &source);
    BOOST_TEST(static_cast<void const*>(copy.data()) !=
               static_cast<void const*>(t.payload().data()));
    BOOST_TEST(t.template as<std::span<int const>>().size() == 2u);

    auto const const_copy = std::move(std::as_const(t)).template as<bq::pmr::flexarray<int>>();
    BOOST_TEST(const_copy.get_allocator().resource() == &source);
    BOOST_TEST(t.payload().size() == 2 * sizeof(int));

    auto const other_family = t.template as<bq::flexarray<int>>();
    BOOST_TEST(elements(other_family) == (std::vector{1, 2}));
    BOOST_TEST(fallback.allocations.empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rvalue_owning_reads_transfer_compatible_allocations, Tag,
                              payload_tags) {
    counting_resource source;
    pmr_byte_tree<Tag> t(parsed<Tag>(counting_from(1, heap_ints), pmr_bytes(source)));
    auto const* storage = static_cast<void const*>(t.payload().data());

    auto const moved = std::move(t).template as<bq::pmr::flexarray<int>>();
    BOOST_TEST(elements(moved) == counting_from(1, heap_ints));
    BOOST_TEST(static_cast<void const*>(moved.data()) == storage);
    BOOST_TEST(source.allocations.size() == 1u);
    BOOST_TEST(t.payload().empty());
    BOOST_TEST(t.payload().get_allocator().resource() == &source);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rvalue_owning_reads_copy_into_incompatible_families, Tag,
                              payload_tags) {
    counting_resource source;
    pmr_byte_tree<Tag> t(parsed<Tag>({1, 2}, pmr_bytes(source)));
    auto const copy = std::move(t).template as<bq::flexarray<int>>();
    BOOST_TEST(elements(copy) == (std::vector{1, 2}));
    BOOST_TEST(t.payload().get_allocator().resource() == &source);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(owning_reads_report_size_failures_and_keep_the_source, Tag,
                              payload_tags) {
    byte_tree<Tag> t(parsed<Tag, std::int16_t>({1, 2, 3}));
    BOOST_CHECK_EXCEPTION(std::ignore = std::move(t).template as<bq::flexarray<int>>(),
                          bq::conversion_error,
                          has_reason(bq::conversion_reason::incompatible_size));
    BOOST_TEST(t.payload().size() == 3 * sizeof(std::int16_t));
    BOOST_TEST(!t.template as<bq::flexarray<int>>(std::nullopt).has_value());
    static_assert(!readable_as<byte_tree<Tag>, bq::flexarray<int>, std::nullptr_t>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rvalue_path_reads_transfer_only_the_selected_payload, Tag,
                              payload_tags) {
    using keyed = bq::assoc_tree<std::string, bq::flexarray<std::byte, Tag>>;
    keyed root(parsed<Tag>({0}));
    auto& child = root.children().emplace_back("a", keyed(parsed<Tag>({1, 2}))).second;
    child.children().emplace_back("b", keyed(parsed<Tag>({3})));

    auto const moved = std::move(root).template as<bq::flexarray<int>>(bq::any("a"));
    BOOST_TEST(elements(moved) == (std::vector{1, 2}));
    BOOST_TEST(root.at(bq::any("a")).payload().empty());
    BOOST_TEST(root.template as<bq::bin<int>>(bq::any("a") / bq::any("b")) == 3);
    BOOST_TEST(root.template as<bq::bin<int>>() == 0);
    BOOST_TEST(
        !std::move(root).template as<bq::flexarray<int>>(bq::any("x"), std::nullopt).has_value());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(borrowed_handle_writes_copy_bytes_with_the_destination_allocator, Tag,
                              payload_tags) {
    counting_resource destination;
    counting_resource other;
    auto t = on_resource<Tag>(destination);
    bq::pmr::flexarray<int, position> source(heap_ints, 4, bq::pmr::aligned_allocator<int>(&other));
    int const numbers[] = {1, 2, 3};

    BOOST_TEST(&t.put(std::span(numbers)) == &t);
    BOOST_TEST(elements(t.template as<bq::flexarray_view<int const>>()) == (std::vector{1, 2, 3}));
    t.put(bq::flexarray_view<int, position>(source));
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == std::vector<int>(heap_ints, 4));
    t.put(std::span<int const, 1>(numbers + 2, 1));
    BOOST_TEST(t.template as<bq::bin<int>>() == 3);

    bq::pmr::flexarray_ref<int, position> ref = source;
    t.put(std::move(ref));
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == std::vector<int>(heap_ints, 4));
    BOOST_TEST(elements(source) == std::vector<int>(heap_ints, 4));
    BOOST_TEST(ref.size() == heap_ints);
    t.put(bq::flexarray_ref<int const, position, bq::pmr::aligned_allocator<int>>(source));

    BOOST_TEST(t.payload().get_allocator().resource() == &destination);
    BOOST_TEST(other.allocations.size() == 1u);
    BOOST_TEST(destination.live() == 1u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(writes_from_views_of_the_payload_replace_it_safely, Tag,
                              payload_tags) {
    byte_tree<Tag> t(parsed<Tag>({1, 2, 3}));
    t.put(t.template as<std::span<int>>().subspan(1));
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == (std::vector{2, 3}));
    t.put(t.template as<bq::flexarray_view<int>>());
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == (std::vector{2, 3}));
    t.put(t.template as<bq::flexarray_ref<int>>());
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == (std::vector{2, 3}));
    t.put(t.template as<std::span<int>>().first(0));
    BOOST_TEST(t.payload().empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(same_size_binary_writes_reuse_the_payload_storage, Tag,
                              payload_tags) {
    counting_resource resource;
    auto counter = on_resource<Tag>(resource);
    counter.put(bq::bin(reading{}));
    for (int i = 1; i <= 3; ++i) {
        counter.put(bq::bin(reading{{i}}));
    }
    BOOST_TEST(counter.template as<reading&>().values[0] == 3);
    BOOST_TEST(resource.allocations.size() == 1u);
    BOOST_TEST(resource.deallocations.empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(same_size_array_writes_reuse_the_payload_storage, Tag, payload_tags) {
    counting_resource resource;
    pmr_byte_tree<Tag> t(parsed<Tag>(std::vector<int>(heap_ints, 0), pmr_bytes(resource)));
    bq::flexarray<int, position> owner(heap_ints, 4);
    owner[0] = 3;
    auto const numbers = counting_from(1, heap_ints);

    t.put(std::span(numbers));
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == numbers);
    auto owner_values = std::vector<int>(heap_ints, 4);
    owner_values.front() = 3;
    t.put(bq::flexarray_view<int, position>(owner));
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == owner_values);
    t.put(bq::flexarray_ref<int, position>(owner));
    t.put(owner);
    BOOST_TEST(elements(t.template as<std::span<int>>()) == owner_values);
    t.put(t.template as<std::span<std::byte const>>());
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == owner_values);
    BOOST_TEST(resource.allocations.size() == 1u);
    BOOST_TEST(resource.deallocations.empty());

    t.put(std::span(numbers).first(1));
    BOOST_TEST(t.template as<int&>() == 1);
    BOOST_TEST(resource.allocations.size() == 1u);
    BOOST_TEST(resource.deallocations.size() == 1u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(allocation_failures_leave_the_payload_and_allocator_unchanged, Tag,
                              payload_tags) {
    switchable_resource resource;
    pmr_byte_tree<Tag> t(parsed<Tag>(counting_from(1, heap_ints + 1), pmr_bytes(resource)));
    auto const* storage = static_cast<void const*>(t.payload().data());
    auto const numbers = counting_from(5, heap_ints + 2);
    resource.failing = true;

    BOOST_CHECK_THROW(t.put(std::span(numbers)), std::bad_alloc);
    BOOST_CHECK_THROW(t.put(bq::bin(reading{{8}})), std::bad_alloc);
    BOOST_CHECK_THROW(t.put(t.template as<std::span<int>>().first(heap_ints)), std::bad_alloc);
    BOOST_TEST(static_cast<void const*>(t.payload().data()) == storage);
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == counting_from(1, heap_ints + 1));
    BOOST_TEST(t.payload().get_allocator().resource() == &resource);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lvalue_array_writes_copy_bytes_and_keep_the_destination_resource, Tag,
                              payload_tags) {
    counting_resource destination;
    counting_resource other;
    auto t = on_resource<Tag>(destination);
    bq::pmr::flexarray<int, position> same_family(heap_ints, 4,
                                                  bq::pmr::aligned_allocator<int>(&other));
    bq::flexarray<std::int16_t> other_family(3, std::int16_t{5});

    BOOST_TEST(&t.put(same_family) == &t);
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == std::vector<int>(heap_ints, 4));
    BOOST_TEST(elements(same_family) == std::vector<int>(heap_ints, 4));
    t.put(std::as_const(other_family));
    BOOST_TEST(elements(t.template as<std::span<std::int16_t const>>()) ==
               (std::vector<std::int16_t>{5, 5, 5}));
    BOOST_TEST(other_family.size() == 3u);
    BOOST_TEST(t.payload().get_allocator().resource() == &destination);
    BOOST_TEST(other.allocations.size() == 1u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lvalue_array_writes_follow_copy_assignment_propagation, Tag,
                              payload_tags) {
    counting_resource destination;
    counting_resource source_resource;
    propagating_tree<Tag> t(parsed<Tag>({1}, propagating_allocator<std::byte>(destination)));
    propagating_ints source(heap_ints, 4, propagating_allocator<int>(source_resource));

    t.put(source);
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == std::vector<int>(heap_ints, 4));
    BOOST_TEST(t.payload().get_allocator().resource() == &source_resource);
    BOOST_TEST(destination.live() == 0u);
    BOOST_TEST(source_resource.live() == 2u);
    BOOST_TEST(elements(source) == std::vector<int>(heap_ints, 4));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(same_size_writes_stage_only_for_a_different_selected_allocator, Tag,
                              payload_tags) {
    counting_resource destination;
    counting_resource source_resource;
    propagating_tree<Tag> t(
        parsed<Tag>(std::vector<int>(heap_ints, 0), propagating_allocator<std::byte>(destination)));
    propagating_ints shared(heap_ints, 5, propagating_allocator<int>(destination));
    propagating_ints other(heap_ints, 4, propagating_allocator<int>(source_resource));

    t.put(shared);
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == std::vector<int>(heap_ints, 5));
    BOOST_TEST(destination.allocations.size() == 2u);
    BOOST_TEST(destination.live() == 2u);

    t.put(other);
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == std::vector<int>(heap_ints, 4));
    BOOST_TEST(t.payload().get_allocator().resource() == &source_resource);
    BOOST_TEST(destination.live() == 1u);
    BOOST_TEST(source_resource.live() == 2u);

    counting_resource resource;
    pmr_byte_tree<Tag> copied(parsed<Tag>(std::vector<int>(heap_ints, 0), pmr_bytes(resource)));
    copied.put(bq::flexarray<int>(heap_ints, 6));
    BOOST_TEST(elements(copied.template as<std::span<int const>>()) ==
               std::vector<int>(heap_ints, 6));
    BOOST_TEST(resource.allocations.size() == 1u);
    BOOST_TEST(resource.deallocations.empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(array_writes_copy_bytes_left_by_a_retyped_ref, Tag, payload_tags) {
    bq::flexarray<float> owner(2);
    bq::flexarray_cast<bq::flexarray_ref<int>>(owner).assign_range(std::vector{1, 2, 3});

    byte_tree<Tag> copied;
    copied.put(owner);
    BOOST_TEST(elements(copied.template as<std::span<int const>>()) == (std::vector{1, 2, 3}));

    counting_resource destination;
    auto moved = on_resource<Tag>(destination);
    moved.put(std::move(owner));
    BOOST_TEST(elements(moved.template as<std::span<int const>>()) == (std::vector{1, 2, 3}));
    BOOST_TEST(moved.payload().get_allocator().resource() == &destination);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rvalue_array_writes_transfer_to_equal_or_propagating_allocators, Tag,
                              payload_tags) {
    byte_tree<Tag> t(parsed<Tag>({1}));
    bq::flexarray<int, position> source(heap_ints, 4);
    auto const* storage = static_cast<void const*>(source.data());
    BOOST_TEST(&t.put(std::move(source)) == &t);
    BOOST_TEST(static_cast<void const*>(t.payload().data()) == storage);
    BOOST_TEST(source.empty());

    counting_resource shared;
    pmr_byte_tree<Tag> pmr_tree(parsed<Tag>({1}, pmr_bytes(shared)));
    bq::pmr::flexarray<int> pmr_source(heap_ints, 4, bq::pmr::aligned_allocator<int>(&shared));
    pmr_tree.put(std::move(pmr_source));
    BOOST_TEST(elements(pmr_tree.template as<std::span<int const>>()) ==
               std::vector<int>(heap_ints, 4));
    static_assert(sizeof(int) <= bq::test::inline_capacity_bytes);
    BOOST_TEST(shared.allocations.size() == 1u);
    BOOST_TEST(shared.live() == 1u);
    BOOST_TEST(pmr_source.empty());
    BOOST_TEST(pmr_source.get_allocator().resource() == &shared);

    counting_resource destination;
    counting_resource source_resource;
    propagating_tree<Tag> propagating(
        parsed<Tag>({1}, propagating_allocator<std::byte>(destination)));
    propagating_ints moved(heap_ints, 4, propagating_allocator<int>(source_resource));
    propagating.put(std::move(moved));
    BOOST_TEST(elements(propagating.template as<std::span<int const>>()) ==
               std::vector<int>(heap_ints, 4));
    BOOST_TEST(propagating.payload().get_allocator().resource() == &source_resource);
    BOOST_TEST(source_resource.allocations.size() == 1u);
    BOOST_TEST(destination.live() == 0u);
    BOOST_TEST(moved.empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(equal_allocator_transfers_make_no_allocator_calls, Tag,
                              payload_tags) {
    equal_counting_resource destination;
    equal_counting_resource source_resource;
    auto t = on_resource<Tag>(destination);
    bq::pmr::flexarray<int> source(heap_ints, 4, bq::pmr::aligned_allocator<int>(&source_resource));
    auto const* storage = static_cast<void const*>(source.data());
    source_resource.allocations.clear();
    t.put(std::move(source));
    BOOST_TEST(static_cast<void const*>(t.payload().data()) == storage);
    BOOST_TEST(destination.allocations.empty());
    BOOST_TEST(destination.deallocations.empty());
    BOOST_TEST(source_resource.allocations.empty());
    BOOST_TEST(source_resource.deallocations.empty());
    BOOST_TEST(t.payload().get_allocator().resource() == &destination);
    BOOST_TEST(source.empty());

    using payload_type = bq::pmr::flexarray<std::byte, Tag>;
    static_assert(!noexcept(
        std::declval<payload_type&>().assign_storage(std::declval<bq::pmr::flexarray<int>>())));
    static_assert(noexcept(std::declval<bq::flexarray<std::byte, Tag>&>().assign_storage(
        std::declval<bq::flexarray<int>>())));
    static_assert(noexcept(
        std::declval<propagating_bytes<Tag>&>().assign_storage(std::declval<propagating_ints>())));
    static_assert(!noexcept(
        std::declval<payload_type&>().assign_storage(std::declval<bq::flexarray<int>>())));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rvalue_array_writes_copy_into_unequal_or_incompatible_allocators, Tag,
                              payload_tags) {
    counting_resource destination;
    counting_resource other;
    pmr_byte_tree<Tag> t(parsed<Tag>({1}, pmr_bytes(destination)));
    bq::pmr::flexarray<int> unequal(heap_ints, 4, bq::pmr::aligned_allocator<int>(&other));
    t.put(std::move(unequal));
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == std::vector<int>(heap_ints, 4));
    BOOST_TEST(t.payload().get_allocator().resource() == &destination);
    BOOST_TEST(other.live() == 1u);

    bq::flexarray<std::int16_t> incompatible(3, std::int16_t{5});
    t.put(std::move(incompatible));
    BOOST_TEST(t.payload().size() == 3 * sizeof(std::int16_t));
    BOOST_TEST(t.payload().get_allocator().resource() == &destination);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(failed_copying_fallbacks_keep_the_source_and_destination, Tag,
                              payload_tags) {
    switchable_resource destination;
    counting_resource other;
    pmr_byte_tree<Tag> t(parsed<Tag>({1}, pmr_bytes(destination)));
    bq::pmr::flexarray<int> unequal(heap_ints, 4, bq::pmr::aligned_allocator<int>(&other));
    destination.failing = true;
    BOOST_CHECK_THROW(t.put(std::move(unequal)), std::bad_alloc);
    BOOST_TEST(elements(unequal) == std::vector<int>(heap_ints, 4));
    BOOST_TEST(t.template as<bq::bin<int>>() == 1);
    BOOST_TEST(t.payload().get_allocator().resource() == &destination);

    switchable_resource source_resource;
    counting_resource kept;
    propagating_tree<Tag> propagating(parsed<Tag>({1}, propagating_allocator<std::byte>(kept)));
    propagating_ints source(heap_ints, 4, propagating_allocator<int>(source_resource));
    source_resource.failing = true;
    BOOST_CHECK_THROW(propagating.put(source), std::bad_alloc);
    BOOST_TEST(propagating.template as<bq::bin<int>>() == 1);
    BOOST_TEST(propagating.payload().get_allocator().resource() == &kept);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(writing_the_payload_into_itself_keeps_its_bytes, Tag, payload_tags) {
    byte_tree<Tag> t(parsed<Tag>({1, 2}));
    t.put(t.payload());
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == (std::vector{1, 2}));
    t.put(std::move(t.payload()));
    BOOST_TEST(elements(t.template as<std::span<int const>>()) == (std::vector{1, 2}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rvalue_trees_accept_built_in_writes_and_return_rvalues, Tag,
                              payload_tags) {
    using keyed = bq::assoc_tree<std::string, bq::flexarray<std::byte, Tag>>;
    static_assert(std::same_as<decltype(byte_tree<Tag>().put(bq::bin(1))), byte_tree<Tag>&&>);
    static_assert(std::same_as<decltype(keyed().put(bq::append("a"), bq::bin(1))), keyed&&>);
    static_assert(!writable<byte_tree<Tag> const&&, bq::bin<int>>);

    byte_tree<Tag> written = byte_tree<Tag>().put(bq::bin(7));
    BOOST_TEST(written.template as<bq::bin<int>>() == 7);
    keyed selected = keyed().put(bq::append("a"), parsed<Tag>({1, 2}));
    BOOST_TEST(elements(selected.template as<std::span<int const>>()) == (std::vector{1, 2}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(unsupported_binary_writes_are_constrained_out, Tag, payload_tags) {
    static_assert(writable<byte_tree<Tag>&, bq::bin<int>>);
    static_assert(writable<byte_tree<Tag>&, std::span<int const>>);
    static_assert(!writable<byte_tree<Tag> const&, bq::bin<int>>);
    static_assert(!writable<byte_tree<Tag>&, std::vector<int>>);
    static_assert(!writable<byte_tree<Tag>&, bq::bin<std::string>>);
    static_assert(!writable<byte_tree<Tag>&, std::span<std::string>>);

    using float_tree = bq::tree<bq::flexarray<float, Tag>>;
    static_assert(!writable<float_tree&, bq::bin<int>>);
    static_assert(!writable<float_tree&, std::span<int const>>);
    static_assert(!writable<float_tree&, bq::flexarray<int>>);
    static_assert(!readable_as<float_tree&, bq::bin<int>>);
    static_assert(!readable_as<float_tree&, std::span<float>>);
    static_assert(!readable_as<float_tree&, bq::flexarray<float>>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(same_tree_path_writes_use_an_independent_owner_or_extraction, Tag,
                              payload_tags) {
    using keyed = bq::assoc_tree<std::string, bq::flexarray<std::byte, Tag>>;
    keyed root;
    root.children().emplace_back("a",
                                 keyed(parsed<Tag>({1, 2}), {{"leaf", keyed(parsed<Tag>({9}))}}));
    auto const a = bq::any("a");

    auto copy = root.template as<bq::flexarray<int>>(a);
    auto& copied = root.put(bq::append("b"), std::move(copy));
    BOOST_TEST(&copied == &root.at(bq::any("b")));
    BOOST_TEST(elements(root.template as<std::span<int const>>(bq::any("b"))) ==
               (std::vector{1, 2}));
    BOOST_TEST(elements(root.template as<std::span<int const>>(a)) == (std::vector{1, 2}));

    auto extracted = root.template as<bq::flexarray_ref<int>>(a).extract();
    root.put(bq::append("c"), std::move(extracted));
    BOOST_TEST(elements(root.template as<std::span<int const>>(bq::any("c"))) ==
               (std::vector{1, 2}));
    BOOST_TEST(root.at(a).payload().empty());
    BOOST_TEST(root.template as<bq::bin<int>>(a / bq::any("leaf")) == 9);

    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"a", "b", "c"}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(failed_insertion_after_extraction_keeps_the_extraction, Tag,
                              payload_tags) {
    using keyed = bq::assoc_tree<std::string, bq::pmr::flexarray<std::byte, Tag>>;
    counting_resource source;
    switchable_resource fallback;
    default_resource_scope scope(&fallback);
    keyed root;
    root.children().emplace_back(
        "a", keyed(parsed<Tag>(counting_from(1, heap_ints), pmr_bytes(source))));

    auto extracted = root.template as<bq::pmr::flexarray_ref<int>>(bq::any("a")).extract();
    fallback.failing = true;
    BOOST_CHECK_THROW(root.put(bq::append("b"), std::move(extracted)), std::bad_alloc);
    BOOST_TEST(elements(extracted) == counting_from(1, heap_ints));
    BOOST_TEST(root.at(bq::any("a")).payload().empty());
    auto const* created = root.find(bq::any("b"));
    BOOST_TEST_REQUIRE(created != nullptr);
    BOOST_TEST(created->payload().empty());
}

BOOST_AUTO_TEST_SUITE_END()

} // namespace
