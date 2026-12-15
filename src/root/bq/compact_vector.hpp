#pragma once

#include <bq/allocator.hpp>
#include <bq/detail/boost_prologue.hpp>
#include <bq/detail/config.hpp>

#include <boost/container/options.hpp>
// Defines the growth_factor_50, _60 and _100 policies that options.hpp only declares.
#include <boost/container/vector.hpp>
#include <boost/intrusive/pack_options.hpp>

#include <algorithm>
#include <compare>
#include <concepts>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace bq {

namespace detail::compact {

struct default_options {
    using growth_factor_type = boost::container::growth_factor_50;
    using stored_size_type = void;
};

} // namespace detail::compact

template <class... Options>
using compact_vector_options_t =
    typename boost::intrusive::pack_options<detail::compact::default_options, Options...>::type;

namespace detail::compact {

template <class Options>
struct resolve_options {
    using type = Options;
};

template <>
struct resolve_options<void> {
    using type = compact_vector_options_t<>;
};

template <class T>
struct storage_unit {
    static constexpr std::size_t alignment = std::max(alignof(T), alignof(std::size_t));

    alignas(alignment) std::byte bytes[alignment];
};

template <class It>
concept legacy_input_iterator =
    std::derived_from<typename std::iterator_traits<It>::iterator_category, std::input_iterator_tag>;

template <class R, class T>
concept compatible_range =
    std::ranges::input_range<R> && std::convertible_to<std::ranges::range_reference_t<R>, T>;

struct synth_three_way {
    template <class T>
    auto operator()(T const& a, T const& b) const
        requires requires {
            { a < b } -> std::convertible_to<bool>;
            { b < a } -> std::convertible_to<bool>;
        }
    {
        if constexpr (std::three_way_comparable<T>) {
            return a <=> b;
        } else {
            if (a < b) {
                return std::weak_ordering::less;
            }
            if (b < a) {
                return std::weak_ordering::greater;
            }
            return std::weak_ordering::equivalent;
        }
    }
};

template <class T>
using synth_three_way_result =
    decltype(synth_three_way()(std::declval<T const&>(), std::declval<T const&>()));

template <class T>
class repeat_iterator {
public:
    using value_type = T;
    using difference_type = std::ptrdiff_t;
    using reference = T const&;
    using pointer = T const*;
    using iterator_category = std::forward_iterator_tag;

    repeat_iterator() = default;

    explicit repeat_iterator(T const& value) noexcept : value_(std::addressof(value)) {}

    reference operator*() const noexcept { return *value_; }

    repeat_iterator& operator++() noexcept {
        ++index_;
        return *this;
    }

    repeat_iterator operator++(int) noexcept {
        repeat_iterator const copy = *this;
        ++index_;
        return copy;
    }

    friend bool operator==(repeat_iterator const&, repeat_iterator const&) = default;

private:
    T const* value_ = nullptr;
    difference_type index_ = 0;
};

} // namespace detail::compact

template <class T, class Allocator = std::allocator<T>, class Options = void>
class compact_vector {
    using alloc_traits = std::allocator_traits<Allocator>;
    using unit = detail::compact::storage_unit<T>;
    using unit_allocator = typename alloc_traits::template rebind_alloc<unit>;
    using unit_traits = std::allocator_traits<unit_allocator>;

    using options = typename detail::compact::resolve_options<Options>::type;
    using growth_policy = typename options::growth_factor_type;

    static_assert(std::same_as<typename alloc_traits::pointer, T*>,
                  "bq::compact_vector does not support fancy pointers");
    static_assert(std::is_void_v<typename options::stored_size_type>,
                  "bq::compact_vector does not support boost::container::stored_size");

public:
    using value_type = T;
    using allocator_type = Allocator;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using reference = T&;
    using const_reference = T const&;
    using pointer = T*;
    using const_pointer = T const*;
    using iterator = T*;
    using const_iterator = T const*;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    compact_vector() noexcept(noexcept(Allocator())) = default;

    explicit compact_vector(Allocator const& allocator) noexcept : allocator_(allocator) {}

    explicit compact_vector(size_type count, Allocator const& allocator = Allocator())
        : compact_vector(allocator) {
        resize(count);
    }

    compact_vector(size_type count, T const& value, Allocator const& allocator = Allocator())
        : compact_vector(allocator) {
        resize(count, value);
    }

    template <detail::compact::legacy_input_iterator It>
    compact_vector(It first, It last, Allocator const& allocator = Allocator())
        : compact_vector(allocator) {
        initialize(std::ranges::subrange(std::move(first), std::move(last)));
    }

    template <detail::compact::compatible_range<T> R>
    compact_vector(std::from_range_t, R&& range, Allocator const& allocator = Allocator())
        : compact_vector(allocator) {
        initialize(std::forward<R>(range));
    }

    compact_vector(std::initializer_list<T> values, Allocator const& allocator = Allocator())
        : compact_vector(allocator) {
        initialize(values);
    }

    compact_vector(compact_vector&& other) noexcept
        : begin_(std::exchange(other.begin_, nullptr)), end_(std::exchange(other.end_, nullptr)),
          allocator_(std::move(other.allocator_)) {}

    compact_vector(compact_vector&& other, std::type_identity_t<Allocator> const& allocator)
        : compact_vector(allocator) {
        if (allocator_ == other.allocator_) {
            begin_ = std::exchange(other.begin_, nullptr);
            end_ = std::exchange(other.end_, nullptr);
        } else {
            assign_forward(std::make_move_iterator(other.begin_), other.size());
        }
    }

    compact_vector(compact_vector const& other)
        : compact_vector(other, alloc_traits::select_on_container_copy_construction(other.allocator_)) {}

    compact_vector(compact_vector const& other, std::type_identity_t<Allocator> const& allocator)
        : compact_vector(allocator) {
        assign_forward(other.begin_, other.size());
    }

    compact_vector& operator=(compact_vector const& other) {
        if (this != &other) {
            if constexpr (alloc_traits::propagate_on_container_copy_assignment::value) {
                if (allocator_ != other.allocator_) {
                    reset();
                }
                allocator_ = other.allocator_;
            }
            assign_forward(other.begin_, other.size());
        }
        return *this;
    }

    compact_vector& operator=(compact_vector&& other) noexcept(
        alloc_traits::propagate_on_container_move_assignment::value ||
        alloc_traits::is_always_equal::value) {
        if (this == &other) {
            return *this;
        }
        if constexpr (alloc_traits::propagate_on_container_move_assignment::value) {
            reset();
            allocator_ = std::move(other.allocator_);
        } else if (!alloc_traits::is_always_equal::value && allocator_ != other.allocator_) {
            assign_forward(std::make_move_iterator(other.begin_), other.size());
            return *this;
        } else {
            reset();
        }
        begin_ = std::exchange(other.begin_, nullptr);
        end_ = std::exchange(other.end_, nullptr);
        return *this;
    }

    ~compact_vector() { release(); }

    compact_vector& operator=(std::initializer_list<T> values) {
        assign_forward(values.begin(), values.size());
        return *this;
    }

    void assign(size_type count, T const& value) {
        assign_forward(detail::compact::repeat_iterator<T>(value), count);
    }

    template <detail::compact::legacy_input_iterator It>
    void assign(It first, It last) {
        assign_iterators(std::move(first), std::move(last));
    }

    void assign(std::initializer_list<T> values) { assign_forward(values.begin(), values.size()); }

    template <detail::compact::compatible_range<T> R>
    void assign_range(R&& range) {
        if constexpr (std::ranges::forward_range<R>) {
            assign_forward(std::ranges::begin(range),
                           static_cast<size_type>(std::ranges::distance(range)));
        } else {
            assign_input(std::ranges::begin(range), std::ranges::end(range));
        }
    }

    [[nodiscard]] allocator_type get_allocator() const noexcept { return allocator_; }

    [[nodiscard]] reference at(size_type index) {
        check_index(index);
        return begin_[index];
    }
    [[nodiscard]] const_reference at(size_type index) const {
        check_index(index);
        return begin_[index];
    }

    [[nodiscard]] reference operator[](size_type index) noexcept { return begin_[index]; }
    [[nodiscard]] const_reference operator[](size_type index) const noexcept {
        return begin_[index];
    }

    [[nodiscard]] reference front() noexcept { return *begin_; }
    [[nodiscard]] const_reference front() const noexcept { return *begin_; }
    [[nodiscard]] reference back() noexcept { return end_[-1]; }
    [[nodiscard]] const_reference back() const noexcept { return end_[-1]; }

    [[nodiscard]] T* data() noexcept { return begin_; }
    [[nodiscard]] T const* data() const noexcept { return begin_; }

    [[nodiscard]] iterator begin() noexcept { return begin_; }
    [[nodiscard]] const_iterator begin() const noexcept { return begin_; }
    [[nodiscard]] iterator end() noexcept { return end_; }
    [[nodiscard]] const_iterator end() const noexcept { return end_; }
    [[nodiscard]] reverse_iterator rbegin() noexcept { return reverse_iterator(end_); }
    [[nodiscard]] const_reverse_iterator rbegin() const noexcept {
        return const_reverse_iterator(end_);
    }
    [[nodiscard]] reverse_iterator rend() noexcept { return reverse_iterator(begin_); }
    [[nodiscard]] const_reverse_iterator rend() const noexcept {
        return const_reverse_iterator(begin_);
    }
    [[nodiscard]] const_iterator cbegin() const noexcept { return begin_; }
    [[nodiscard]] const_iterator cend() const noexcept { return end_; }
    [[nodiscard]] const_reverse_iterator crbegin() const noexcept { return rbegin(); }
    [[nodiscard]] const_reverse_iterator crend() const noexcept { return rend(); }

    [[nodiscard]] bool empty() const noexcept { return begin_ == end_; }

    [[nodiscard]] size_type size() const noexcept { return static_cast<size_type>(end_ - begin_); }

    [[nodiscard]] size_type max_size() const noexcept {
        unit_allocator units(allocator_);
        size_type const available = unit_traits::max_size(units);
        if (available <= header_units()) {
            return 0;
        }
        size_type const element_units =
            std::min(available - header_units(), std::numeric_limits<size_type>::max() / sizeof(unit));
        return std::min(element_units * sizeof(unit) / sizeof(T),
                        static_cast<size_type>(std::numeric_limits<difference_type>::max()) /
                            sizeof(T));
    }

    [[nodiscard]] size_type capacity() const noexcept {
        return begin_ ? *std::launder(reinterpret_cast<size_type const*>(block_of(begin_))) : 0;
    }

    void reserve(size_type count) {
        if (count > capacity()) {
            if (count > max_size()) {
                throw std::length_error("bq::compact_vector::reserve");
            }
            reallocate(count, size(), 0, [](T*) {});
        }
    }

    void shrink_to_fit() {
        if (empty()) {
            reset();
        } else if (size() < capacity()) {
            reallocate(size(), size(), 0, [](T*) {});
        }
    }

    void clear() noexcept {
        truncate(begin_);
    }

    iterator insert(const_iterator position, T const& value) { return emplace(position, value); }

    iterator insert(const_iterator position, T&& value) {
        return emplace(position, std::move(value));
    }

    iterator insert(const_iterator position, size_type count, T const& value) {
        T* const pos = mutable_position(position);
        if (count == 0) {
            return pos;
        }
        if (count <= spare()) {
            temporary const copy(allocator_, value);
            insert_in_place(pos, detail::compact::repeat_iterator<T>(copy.value), count);
            return pos;
        }
        return insert_forward(pos, detail::compact::repeat_iterator<T>(value), count);
    }

    template <detail::compact::legacy_input_iterator It>
    iterator insert(const_iterator position, It first, It last) {
        return insert_iterators(mutable_position(position), std::move(first), std::move(last));
    }

    iterator insert(const_iterator position, std::initializer_list<T> values) {
        return insert_forward(mutable_position(position), values.begin(), values.size());
    }

    template <detail::compact::compatible_range<T> R>
    iterator insert_range(const_iterator position, R&& range) {
        T* const pos = mutable_position(position);
        if constexpr (std::ranges::forward_range<R>) {
            return insert_forward(pos, std::ranges::begin(range),
                                  static_cast<size_type>(std::ranges::distance(range)));
        } else {
            if constexpr (std::ranges::sized_range<R>) {
                size_type const offset = static_cast<size_type>(pos - begin_);
                size_type const count = static_cast<size_type>(std::ranges::size(range));
                if (count > max_size() - size()) {
                    throw std::length_error("bq::compact_vector::insert_range");
                }
                reserve(size() + count);
                return insert_input(begin_ + offset, std::ranges::begin(range),
                                    std::ranges::end(range));
            } else {
                return insert_input(pos, std::ranges::begin(range), std::ranges::end(range));
            }
        }
    }

    template <class... Args>
    iterator emplace(const_iterator position, Args&&... args) {
        T* const pos = mutable_position(position);
        if (end_ == storage_end()) {
            return reallocate(grown_capacity(1), static_cast<size_type>(pos - begin_), 1,
                              [&](T* gap) {
                                  alloc_traits::construct(allocator_, gap,
                                                          std::forward<Args>(args)...);
                              });
        }
        if (pos == end_) {
            alloc_traits::construct(allocator_, end_, std::forward<Args>(args)...);
            ++end_;
        } else {
            temporary element(allocator_, std::forward<Args>(args)...);
            alloc_traits::construct(allocator_, end_, std::move(end_[-1]));
            ++end_;
            std::move_backward(pos, end_ - 2, end_ - 1);
            *pos = std::move(element.value);
        }
        return pos;
    }

    template <detail::compact::compatible_range<T> R>
    void append_range(R&& range) {
        insert_range(end(), std::forward<R>(range));
    }

    iterator erase(const_iterator position) {
        T* const pos = mutable_position(position);
        std::move(pos + 1, end_, pos);
        alloc_traits::destroy(allocator_, --end_);
        return pos;
    }

    iterator erase(const_iterator first, const_iterator last) {
        T* const pos = mutable_position(first);
        if (first != last) {
            truncate(std::move(mutable_position(last), end_, pos));
        }
        return pos;
    }

    void pop_back() noexcept { alloc_traits::destroy(allocator_, --end_); }

    void push_back(T const& value) { emplace_back(value); }
    void push_back(T&& value) { emplace_back(std::move(value)); }

    template <class... Args>
    reference emplace_back(Args&&... args) {
        if (end_ != storage_end()) {
            alloc_traits::construct(allocator_, end_, std::forward<Args>(args)...);
            return *end_++;
        }
        return *reallocate(grown_capacity(1), size(), 1, [&](T* gap) {
            alloc_traits::construct(allocator_, gap, std::forward<Args>(args)...);
        });
    }

    void resize(size_type count) {
        resize_with(count, [this](T* p) { alloc_traits::construct(allocator_, p); });
    }

    void resize(size_type count, T const& value) {
        resize_with(count, [this, &value](T* p) { alloc_traits::construct(allocator_, p, value); });
    }

    void swap(compact_vector& other) noexcept(alloc_traits::propagate_on_container_swap::value ||
                                              alloc_traits::is_always_equal::value) {
        using std::swap;
        swap(begin_, other.begin_);
        swap(end_, other.end_);
        if constexpr (alloc_traits::propagate_on_container_swap::value) {
            swap(allocator_, other.allocator_);
        }
    }

private:
    struct temporary {
        template <class... Args>
        explicit temporary(Allocator& allocator, Args&&... args) : allocator(allocator) {
            alloc_traits::construct(allocator, std::addressof(value), std::forward<Args>(args)...);
        }

        temporary(temporary const&) = delete;
        temporary& operator=(temporary const&) = delete;

        ~temporary() { alloc_traits::destroy(allocator, std::addressof(value)); }

        Allocator& allocator;
        union {
            T value;
        };
    };

    void check_index(size_type index) const {
        if (index >= size()) {
            throw std::out_of_range("bq::compact_vector::at");
        }
    }

    static constexpr size_type header_units() noexcept {
        return (sizeof(size_type) + sizeof(unit) - 1) / sizeof(unit);
    }

    static constexpr size_type units_for(size_type capacity) noexcept {
        return header_units() + (capacity * sizeof(T) + sizeof(unit) - 1) / sizeof(unit);
    }

    static unit* block_of(T const* elements) noexcept {
        return reinterpret_cast<unit*>(const_cast<T*>(elements)) - header_units();
    }

    T* storage_end() const noexcept { return begin_ + capacity(); }

    size_type spare() const noexcept { return static_cast<size_type>(storage_end() - end_); }

    T* mutable_position(const_iterator position) const noexcept {
        return begin_ + (position - begin_);
    }

    T* allocate_block(size_type capacity) {
        unit_allocator units(allocator_);
        unit* const block = unit_traits::allocate(units, units_for(capacity));
        ::new (static_cast<void*>(block)) size_type(capacity);
        return reinterpret_cast<T*>(block + header_units());
    }

    void deallocate_block(T* elements, size_type capacity) noexcept {
        unit_allocator units(allocator_);
        unit_traits::deallocate(units, block_of(elements), units_for(capacity));
    }

    void destroy(T* first, T* last) noexcept {
        for (; first != last; ++first) {
            alloc_traits::destroy(allocator_, first);
        }
    }

    void truncate(T* new_end) noexcept {
        destroy(new_end, end_);
        end_ = new_end;
    }

    void release() noexcept {
        if (begin_) {
            destroy(begin_, end_);
            deallocate_block(begin_, capacity());
        }
    }

    void reset() noexcept {
        release();
        begin_ = nullptr;
        end_ = nullptr;
    }

    void adopt(T* fresh, T* fresh_end) noexcept {
        release();
        begin_ = fresh;
        end_ = fresh_end;
    }

    template <class ConstructOne>
    T* construct_n(T* out, size_type count, ConstructOne construct_one) {
        T* const first = out;
        try {
            for (T* const last = out + count; out != last; ++out) {
                construct_one(out);
            }
        } catch (...) {
            destroy(first, out);
            throw;
        }
        return out;
    }

    template <class It>
    T* construct_range(T* out, It& first, size_type count) {
        return construct_n(out, count, [this, &first](T* p) {
            alloc_traits::construct(allocator_, p, *first);
            ++first;
        });
    }

    T* relocate(T* first, T* last, T* out) {
        if constexpr (std::is_nothrow_move_constructible_v<T> || !std::is_copy_constructible_v<T>) {
            auto source = std::make_move_iterator(first);
            return construct_range(out, source, static_cast<size_type>(last - first));
        } else {
            T const* source = first;
            return construct_range(out, source, static_cast<size_type>(last - first));
        }
    }

    // Builds a block of fresh_capacity with count elements at offset, made by construct_gap, and
    // the current elements around them. Strong guarantee. Returns the first new element.
    template <class ConstructGap>
    T* reallocate(size_type fresh_capacity, size_type offset, size_type count,
                  ConstructGap construct_gap) {
        T* const fresh = allocate_block(fresh_capacity);
        T* const gap = fresh + offset;
        T* const middle = begin_ + offset;
        T* built_first = gap;
        T* built_last = gap;
        try {
            construct_gap(gap);
            built_last = gap + count;
            relocate(begin_, middle, fresh);
            built_first = fresh;
            built_last = relocate(middle, end_, built_last);
        } catch (...) {
            destroy(built_first, built_last);
            deallocate_block(fresh, fresh_capacity);
            throw;
        }
        adopt(fresh, built_last);
        return gap;
    }

    size_type grown_capacity(size_type extra) const {
        size_type const limit = max_size();
        size_type const count = size();
        if (extra > limit - count) {
            throw std::length_error("bq::compact_vector");
        }
        size_type const current = capacity();
        size_type const required = count + extra;
        return std::clamp(growth_policy()(current, required - current, limit), required, limit);
    }

    // Inserts count elements from first before pos, without reallocating.
    template <class It>
    void insert_in_place(T* pos, It first, size_type count) {
        T* const old_end = end_;
        size_type const after = static_cast<size_type>(old_end - pos);
        if (after > count) {
            auto tail = std::make_move_iterator(old_end - count);
            end_ = construct_range(old_end, tail, count);
            std::move_backward(pos, old_end - count, old_end);
            std::ranges::copy_n(std::move(first), static_cast<difference_type>(count), pos);
        } else {
            It middle = std::ranges::next(first, static_cast<difference_type>(after));
            It rest = middle;
            end_ = construct_range(old_end, rest, count - after);
            try {
                auto moved = std::make_move_iterator(pos);
                end_ = construct_range(end_, moved, after);
            } catch (...) {
                truncate(old_end);
                throw;
            }
            std::ranges::copy(std::move(first), middle, pos);
        }
    }

    template <class It>
    T* insert_forward(T* pos, It first, size_type count) {
        if (count == 0) {
            return pos;
        }
        if (count <= spare()) {
            insert_in_place(pos, std::move(first), count);
            return pos;
        }
        return reallocate(grown_capacity(count), static_cast<size_type>(pos - begin_), count,
                          [&](T* gap) { construct_range(gap, first, count); });
    }

    template <class It, class Sentinel>
    T* insert_input(T* pos, It first, Sentinel last) {
        size_type const offset = static_cast<size_type>(pos - begin_);
        size_type const old_size = size();
        try {
            for (; first != last; ++first) {
                emplace_back(*first);
            }
        } catch (...) {
            truncate(begin_ + old_size);
            throw;
        }
        std::rotate(begin_ + offset, begin_ + old_size, end_);
        return begin_ + offset;
    }

    template <class It, class Sentinel>
    T* insert_iterators(T* pos, It first, Sentinel last) {
        if constexpr (std::forward_iterator<It>) {
            return insert_forward(pos, first,
                                  static_cast<size_type>(std::ranges::distance(first, last)));
        } else {
            return insert_input(pos, std::move(first), std::move(last));
        }
    }

    // Replaces the elements with count elements from first in an exact-fit block. Strong guarantee.
    template <class It>
    void adopt_fresh(It first, size_type count) {
        T* const fresh = allocate_block(count);
        try {
            construct_range(fresh, first, count);
        } catch (...) {
            deallocate_block(fresh, count);
            throw;
        }
        adopt(fresh, fresh + count);
    }

    template <class R>
    void initialize(R&& range) {
        if constexpr (std::ranges::forward_range<R>) {
            size_type const count = static_cast<size_type>(std::ranges::distance(range));
            if (count == 0) {
                return;
            }
            if (count > max_size()) {
                throw std::length_error("bq::compact_vector");
            }
            adopt_fresh(std::ranges::begin(range), count);
        } else {
            if constexpr (std::ranges::sized_range<R>) {
                reserve(static_cast<size_type>(std::ranges::size(range)));
            }
            insert_input(end_, std::ranges::begin(range), std::ranges::end(range));
        }
    }

    template <class It>
    void assign_forward(It first, size_type count) {
        size_type const old_size = size();
        if (count > capacity()) {
            if (count > max_size()) {
                throw std::length_error("bq::compact_vector::assign");
            }
            adopt_fresh(std::move(first), count);
        } else if (count <= old_size) {
            T* const new_end =
                std::ranges::copy_n(std::move(first), static_cast<difference_type>(count), begin_)
                    .out;
            truncate(new_end);
        } else {
            It rest = std::ranges::copy_n(std::move(first), static_cast<difference_type>(old_size),
                                          begin_)
                          .in;
            end_ = construct_range(end_, rest, count - old_size);
        }
    }

    template <class It, class Sentinel>
    void assign_input(It first, Sentinel last) {
        T* out = begin_;
        for (; first != last && out != end_; ++first, ++out) {
            *out = *first;
        }
        truncate(out);
        for (; first != last; ++first) {
            emplace_back(*first);
        }
    }

    template <class It, class Sentinel>
    void assign_iterators(It first, Sentinel last) {
        if constexpr (std::forward_iterator<It>) {
            assign_forward(first, static_cast<size_type>(std::ranges::distance(first, last)));
        } else {
            assign_input(std::move(first), std::move(last));
        }
    }

    template <class ConstructOne>
    void resize_with(size_type count, ConstructOne construct_one) {
        size_type const old_size = size();
        if (count <= old_size) {
            T* const new_end = begin_ + count;
            truncate(new_end);
        } else if (size_type const extra = count - old_size; extra <= spare()) {
            end_ = construct_n(end_, extra, construct_one);
        } else {
            reallocate(grown_capacity(extra), old_size, extra,
                       [&](T* gap) { construct_n(gap, extra, construct_one); });
        }
    }

    T* begin_ = nullptr;
    T* end_ = nullptr;
    BQ_NO_UNIQUE_ADDRESS Allocator allocator_;
};

template <class T, class Allocator, class Options>
bool operator==(compact_vector<T, Allocator, Options> const& a,
                compact_vector<T, Allocator, Options> const& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}

template <class T, class Allocator, class Options>
detail::compact::synth_three_way_result<T>
operator<=>(compact_vector<T, Allocator, Options> const& a,
            compact_vector<T, Allocator, Options> const& b) {
    return std::lexicographical_compare_three_way(a.begin(), a.end(), b.begin(), b.end(),
                                                  detail::compact::synth_three_way());
}

template <class T, class Allocator, class Options>
void swap(compact_vector<T, Allocator, Options>& a,
          compact_vector<T, Allocator, Options>& b) noexcept(noexcept(a.swap(b))) {
    a.swap(b);
}

template <class T, class Allocator, class Options, class Predicate>
typename compact_vector<T, Allocator, Options>::size_type
erase_if(compact_vector<T, Allocator, Options>& vector, Predicate predicate) {
    auto const removed = std::remove_if(vector.begin(), vector.end(), predicate);
    auto const count = static_cast<std::size_t>(vector.end() - removed);
    vector.erase(removed, vector.end());
    return count;
}

template <class T, class Allocator, class Options, class U = T>
typename compact_vector<T, Allocator, Options>::size_type
erase(compact_vector<T, Allocator, Options>& vector, U const& value) {
    return erase_if(vector, [&](auto const& element) { return element == value; });
}

template <detail::compact::legacy_input_iterator It,
          class Allocator = std::allocator<std::iter_value_t<It>>>
compact_vector(It, It, Allocator = Allocator())
    -> compact_vector<std::iter_value_t<It>, Allocator>;

template <std::ranges::input_range R,
          class Allocator = std::allocator<std::ranges::range_value_t<R>>>
compact_vector(std::from_range_t, R&&, Allocator = Allocator())
    -> compact_vector<std::ranges::range_value_t<R>, Allocator>;

namespace pmr {

template <class T, class Allocator, class Options>
inline constexpr bool releasable<bq::compact_vector<T, Allocator, Options>> =
    bq::detail::allocator::pmr_family<Allocator> && std::is_trivially_destructible_v<T>;

} // namespace pmr

} // namespace bq
