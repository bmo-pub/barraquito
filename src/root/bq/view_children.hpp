#pragma once

#include <bq/doc.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <new>
#include <ranges>
#include <string_view>
#include <utility>

namespace bq {

template <class Node>
class view_children;

namespace detail::view {

template <class Node>
struct children_access;

} // namespace detail::view

// A read-only flat Children container of the Document View.
template <class Node>
class view_children {
public:
    using key_type = std::string_view;
    using mapped_type = Node;
    using value_type = std::pair<std::string_view const, Node>;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using iterator = value_type const*;
    using const_iterator = value_type const*;
    using hasher = detail::doc::key_hash;
    using key_equal = detail::doc::key_equal;

    class key_iterator {
    public:
        using iterator_concept = std::forward_iterator_tag;
        using iterator_category = std::forward_iterator_tag;
        using value_type = view_children::value_type;
        using difference_type = std::ptrdiff_t;
        using pointer = value_type const*;
        using reference = value_type const&;

        key_iterator() = default;

        [[nodiscard]] reference operator*() const noexcept { return *at_; }
        [[nodiscard]] pointer operator->() const noexcept { return at_; }

        key_iterator& operator++() noexcept {
            while (++at_ != stop_ && at_->first != key_) {
            }
            if (at_ == stop_) {
                at_ = end_;
            }
            return *this;
        }

        key_iterator operator++(int) noexcept {
            auto previous = *this;
            ++*this;
            return previous;
        }

        [[nodiscard]] explicit operator view_children::iterator() const noexcept { return at_; }

        friend bool operator==(key_iterator const& lhs, key_iterator const& rhs) noexcept {
            return lhs.at_ == rhs.at_;
        }

    private:
        friend class view_children;

        key_iterator(pointer at, pointer stop, pointer end, std::string_view key) noexcept
            : at_(at), stop_(stop), end_(end), key_(key) {}

        pointer at_ = nullptr;
        pointer stop_ = nullptr;
        pointer end_ = nullptr;
        std::string_view key_;
    };
    using const_key_iterator = key_iterator;

    view_children() = default;

    [[nodiscard]] iterator begin() const noexcept { return data_; }
    [[nodiscard]] iterator end() const noexcept { return data_ + size_; }
    [[nodiscard]] value_type const* data() const noexcept { return data_; }
    [[nodiscard]] size_type size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    [[nodiscard]] value_type const& operator[](size_type i) const noexcept { return data_[i]; }
    [[nodiscard]] value_type const& front() const noexcept { return data_[0]; }
    [[nodiscard]] value_type const& back() const noexcept { return data_[size_ - 1]; }

    [[nodiscard]] iterator find(std::string_view key) const { return first(key).at; }

    [[nodiscard]] iterator find_nth(std::string_view key, difference_type index) const {
        auto const [at, repeats] = first(key);
        if (at == end() || !repeats) {
            return index == 0 || index == -1 ? at : end();
        }
        if (index >= 0) {
            for (auto it = at; it != end(); ++it) {
                if (it->first == key && index-- == 0) {
                    return it;
                }
            }
        } else {
            for (auto it = end(); it != at;) {
                if ((--it)->first == key && ++index == 0) {
                    return it;
                }
            }
        }
        return end();
    }

    [[nodiscard]] std::ranges::subrange<key_iterator> equal_range(std::string_view key) const {
        auto const [at, repeats] = first(key);
        auto const stop = repeats || at == end() ? end() : at + 1;
        return {key_iterator(at, stop, end(), key), key_iterator(end(), end(), end(), key)};
    }

    [[nodiscard]] size_type count(std::string_view key) const {
        auto const [at, repeats] = first(key);
        if (at == end() || !repeats) {
            return at == end() ? 0 : 1;
        }
        return static_cast<size_type>(std::ranges::count(at, end(), key, &value_type::first));
    }

    [[nodiscard]] bool contains(std::string_view key) const { return find(key) != end(); }

    [[nodiscard]] key_equal key_eq() const { return {}; }

    friend bool operator==(view_children const& lhs, view_children const& rhs) {
        return std::ranges::equal(lhs, rhs);
    }

private:
    friend struct detail::view::children_access<Node>;

    using slot = std::uint32_t;
    static constexpr std::size_t index_threshold = 16;
    static constexpr slot repeats_flag = slot{1} << 31;
    static constexpr std::size_t max_indexed_size = repeats_flag - 1;

    struct first_entry {
        iterator at;
        bool repeats;
    };

    [[nodiscard]] static constexpr bool indexed(size_type size) noexcept {
        return size > index_threshold && size <= max_indexed_size;
    }

    [[nodiscard]] static constexpr size_type slot_count(size_type size) noexcept {
        return std::bit_ceil(size * 2);
    }

    [[nodiscard]] static size_type home_slot(std::string_view key, size_type size) noexcept {
        return hasher{}(key) & (slot_count(size) - 1);
    }

    view_children(value_type const* data, size_type size) noexcept : data_(data), size_(size) {}

    [[nodiscard]] slot const* index() const noexcept {
        return std::launder(reinterpret_cast<slot const*>(data_ + size_));
    }

    [[nodiscard]] first_entry first(std::string_view key) const {
        if (!indexed(size_)) {
            return {std::ranges::find(begin(), end(), key, &value_type::first), true};
        }
        auto const* const table = index();
        auto const mask = slot_count(size_) - 1;
        for (auto i = home_slot(key, size_); table[i] != 0; i = (i + 1) & mask) {
            auto const* const entry = data_ + ((table[i] & ~repeats_flag) - 1);
            if (entry->first == key) {
                return {entry, (table[i] & repeats_flag) != 0};
            }
        }
        return {end(), false};
    }

    static void build_index(value_type* data, size_type size) noexcept {
        auto* const table = reinterpret_cast<slot*>(data + size);
        auto const slots = slot_count(size);
        std::memset(table, 0, slots * sizeof(slot));
        size_type i = 0;
        for (size_type position = 0; position < size; ++position) {
            auto const key = data[position].first;
            if (position != 0 && key == data[position - 1].first) {
                table[i] |= repeats_flag;
                continue;
            }
            i = home_slot(key, size);
            while (table[i] != 0 && data[(table[i] & ~repeats_flag) - 1].first != key) {
                i = (i + 1) & (slots - 1);
            }
            table[i] = table[i] == 0 ? static_cast<slot>(position + 1) : table[i] | repeats_flag;
        }
    }

    value_type const* data_ = nullptr;
    size_type size_ = 0;
};

namespace detail::view {

// The view builder's construction path: `bytes(size)` of arena storage hold the array, which
// `close` turns into Children.
template <class Node>
struct children_access {
    using children = view_children<Node>;
    using value_type = typename children::value_type;
    using slot = typename children::slot;

    [[nodiscard]] static constexpr std::size_t bytes(std::size_t size) noexcept {
        return size * sizeof(value_type) +
               (children::indexed(size) ? children::slot_count(size) * sizeof(slot) : 0);
    }

    [[nodiscard]] static children close(value_type* data, std::size_t size) noexcept {
        if (children::indexed(size)) {
            children::build_index(data, size);
        }
        return children(data, size);
    }
};

} // namespace detail::view

} // namespace bq
