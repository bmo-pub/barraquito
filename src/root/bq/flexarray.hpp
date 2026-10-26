#pragma once

#include <bq/allocator.hpp>
#include <bq/detail/config.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace bq {

enum class flexarray_cast_errc { incompatible_size, insufficient_alignment };

namespace detail {

struct flexarray_cast_failure {
    flexarray_cast_errc reason;
};

} // namespace detail

class flexarray_cast_error : public std::runtime_error {
public:
    explicit flexarray_cast_error(flexarray_cast_errc reason)
        : flexarray_cast_error(detail::flexarray_cast_failure{reason}) {}

    explicit flexarray_cast_error(detail::flexarray_cast_failure failure)
        : std::runtime_error(message(failure)), failure_(failure) {}

    [[nodiscard]] flexarray_cast_errc reason() const noexcept { return failure_.reason; }

private:
    static char const* name(flexarray_cast_errc reason) noexcept {
        switch (reason) {
        case flexarray_cast_errc::incompatible_size:
            return "incompatible_size";
        case flexarray_cast_errc::insufficient_alignment:
            return "insufficient_alignment";
        }
        return "unknown";
    }

    static std::string message(detail::flexarray_cast_failure failure) {
        return std::string("bq::flexarray_cast_error: ") + name(failure.reason);
    }

    detail::flexarray_cast_failure failure_;
};

namespace detail::flexarray {

template <class T>
concept element =
    std::is_object_v<T> && !std::is_const_v<T> && !std::is_volatile_v<T> && !std::is_array_v<T> &&
    std::is_trivially_copyable_v<T> && std::is_trivially_copy_constructible_v<T> &&
    std::is_trivially_copy_assignable_v<T> && std::is_trivially_destructible_v<T>
#if defined(__cpp_lib_is_implicit_lifetime)
    && std::is_implicit_lifetime_v<T>
#endif
    ;

template <class A>
constexpr bool is_owner = false;

template <class A>
constexpr bool is_ref = false;

template <class A>
constexpr bool is_view = false;

template <class A>
concept any_flexarray = is_owner<A> || is_ref<A> || is_view<A>;

template <class Source>
concept has_storage = is_owner<std::remove_cvref_t<Source>> || is_ref<std::remove_cvref_t<Source>>;

template <class R, class Tag>
concept tag_compatible_range = !any_flexarray<std::remove_cvref_t<R>> ||
                               std::same_as<typename std::remove_cvref_t<R>::tag_type, void> ||
                               std::same_as<typename std::remove_cvref_t<R>::tag_type, Tag>;

template <class R, class T, class Tag>
concept source_range = tag_compatible_range<R, Tag> && std::ranges::input_range<R> &&
                       (std::ranges::sized_range<R> || std::ranges::forward_range<R>) &&
                       std::convertible_to<std::ranges::range_reference_t<R>, T>;

template <class R>
std::size_t range_count(R& range) {
    if constexpr (std::ranges::sized_range<R>) {
        return static_cast<std::size_t>(std::ranges::size(range));
    } else {
        return static_cast<std::size_t>(std::ranges::distance(range));
    }
}

template <class R, class T, class Tag>
concept borrowable_range =
    tag_compatible_range<R, Tag> && std::ranges::contiguous_range<R> &&
    std::ranges::sized_range<R> &&
    (std::ranges::borrowed_range<R> || std::is_lvalue_reference_v<R>) &&
    std::is_convertible_v<std::remove_reference_t<std::ranges::range_reference_t<R>> (*)[],
                          T (*)[]>;

template <class Source>
using source_element_t = std::remove_pointer_t<decltype(std::declval<Source&>().data())>;

template <class Source>
concept borrowable_source =
    any_flexarray<std::remove_cvref_t<Source>> &&
    (!is_owner<std::remove_cvref_t<Source>> || std::is_lvalue_reference_v<Source>);

template <class Source, class T, class Tag>
concept implicitly_viewable = borrowable_source<Source> &&
                              std::same_as<typename std::remove_cvref_t<Source>::tag_type, Tag> &&
                              std::is_convertible_v<source_element_t<Source> (*)[], T (*)[]>;

template <class T>
T* start_lifetimes(void* storage, std::size_t count) noexcept {
#if defined(__cpp_lib_start_lifetime_as)
    return std::start_lifetime_as_array<T>(storage, count);
#else
    return std::launder(static_cast<T*>(std::memmove(storage, storage, count * sizeof(T))));
#endif
}

template <class T>
concept byte_like = std::same_as<std::remove_cv_t<T>, std::byte> ||
                    std::same_as<std::remove_cv_t<T>, unsigned char> ||
                    std::same_as<std::remove_cv_t<T>, char>;

template <class T, class S>
T* typed_pointer(S* address) noexcept {
    if constexpr (byte_like<T>) {
        return reinterpret_cast<T*>(address);
    } else {
        return std::launder(reinterpret_cast<T*>(address));
    }
}

template <class ByteAllocator>
struct storage {
    using traits = std::allocator_traits<ByteAllocator>;
    using pointer = traits::pointer;

    pointer handle{};
    std::size_t bytes = 0;
    BQ_NO_UNIQUE_ADDRESS ByteAllocator allocator;

    template <class T>
    T* data() const noexcept {
        return bytes == 0 ? nullptr : typed_pointer<T>(address());
    }

    std::byte* address() const noexcept { return bytes == 0 ? nullptr : std::to_address(handle); }

    template <class T>
    std::size_t size() const noexcept {
        return bytes / sizeof(T);
    }

    template <class T>
    std::size_t max_size() const noexcept {
        return std::min<std::size_t>(traits::max_size(allocator),
                                     std::numeric_limits<std::ptrdiff_t>::max()) /
               sizeof(T);
    }

    template <class T>
    std::size_t check_index(std::size_t index) const {
        if (index >= size<T>()) {
            throw std::out_of_range("bq::flexarray: index out of range");
        }
        return index;
    }

    void release() noexcept {
        if (bytes != 0) {
            traits::deallocate(allocator, handle, bytes);
        }
    }

    void reset() noexcept { replace({}, 0); }

    void take(storage& source) noexcept {
        release();
        handle = std::exchange(source.handle, {});
        bytes = std::exchange(source.bytes, 0);
    }

    void take_with_allocator(storage& source) noexcept {
        take(source);
        allocator = std::move(source.allocator);
    }

    template <class T>
    void resize(std::size_t count) {
        auto const old_size = size<T>();
        if (count != old_size) {
            rebuild<T>(count, [&](T* out) {
                copy_representations(address(), std::min(count, old_size) * sizeof(T), out);
            });
        }
    }

    template <class T>
    void resize(std::size_t count, T const& value) {
        T const fill_value = value;
        auto const old_size = size<T>();
        resize<T>(count);
        if (count > old_size) {
            std::fill(data<T>() + old_size, data<T>() + count, fill_value);
        }
    }

    template <class T>
    void assign(std::size_t count, T const& value) {
        T const fill_value = value;
        rebuild<T>(count, [&](T* out) { std::fill_n(out, count, fill_value); });
    }

    template <class T, class R>
    void assign_range(R& range) {
        auto const count = range_count(range);
        rebuild<T>(count, [&](T* out) {
            auto it = std::ranges::begin(range);
            for (std::size_t i = 0; i != count; ++i, ++it) {
                out[i] = *it;
            }
        });
    }

    template <class T>
    void assign_elements(void const* source, std::size_t count) {
        rebuild<T>(count, [&](T* out) { copy_representations(source, count * sizeof(T), out); });
    }

    template <class T>
    void assign_overlapping(void const* source, std::size_t count) {
        rebuild<T>(count, [&](T* out) {
            if (count != 0) {
                std::memmove(out, source, count * sizeof(T));
            }
        });
    }

    template <class T>
    void start_element_lifetimes() noexcept {
        if (auto const count = size<T>(); count != 0) {
            start_lifetimes<T>(address(), count);
        }
    }

private:
    static void copy_representations(void const* source, std::size_t count, void* out) noexcept {
        if (count != 0) {
            std::memcpy(out, source, count);
        }
    }

    void replace(pointer new_handle, std::size_t new_bytes) noexcept {
        release();
        handle = new_handle;
        bytes = new_bytes;
    }

    template <class T, class Write>
    void rebuild(std::size_t count, Write write) {
        if (count > max_size<T>()) {
            throw std::length_error("bq::flexarray: element count exceeds max_size()");
        }
        if (count == size<T>()) {
            if (count != 0) {
                write(start_lifetimes<T>(address(), count));
            }
            return;
        }
        if (count == 0) {
            reset();
            return;
        }
        auto const new_bytes = count * sizeof(T);
        auto new_handle = traits::allocate(allocator, new_bytes);
        try {
            write(start_lifetimes<T>(std::to_address(new_handle), count));
        } catch (...) {
            traits::deallocate(allocator, new_handle, new_bytes);
            throw;
        }
        replace(new_handle, new_bytes);
    }
};

template <class Allocator>
using storage_for =
    storage<typename std::allocator_traits<Allocator>::template rebind_alloc<std::byte>>;

struct adopt_t {};
struct bind_t {};

struct access {
    template <has_storage Source>
    static auto& storage_of(Source& source) noexcept {
        return source.storage();
    }

    template <class Ref, class Storage>
    static Ref bind(Storage& storage) noexcept {
        return Ref(bind_t{}, storage);
    }

    template <class Owner, class Storage>
    static Owner adopt(Storage& source) noexcept {
        return Owner(adopt_t{}, source);
    }
};

template <class Self>
using self_value_t = std::remove_cvref_t<Self>::value_type;

template <class R, class T>
constexpr bool matching_span = false;

template <class T, std::size_t Extent>
constexpr bool matching_span<std::span<T, Extent>, T> = true;

template <class T, std::size_t Extent>
constexpr bool matching_span<std::span<T const, Extent>, T> = true;

template <class Self>
using self_element_t =
    std::remove_reference_t<std::conditional_t<std::is_const_v<std::remove_reference_t<Self>> &&
                                                   !is_ref<std::remove_cvref_t<Self>>,
                                               typename std::remove_cvref_t<Self>::const_reference,
                                               typename std::remove_cvref_t<Self>::reference>>;

template <class Self>
using self_const_iterator_t = std::remove_cvref_t<Self>::const_iterator;

template <class Self>
concept writable_self = !std::is_const_v<self_element_t<Self>>;

class storage_array_base {
public:
    template <class Self>
    Self::allocator_type get_allocator(this Self const& self) noexcept {
        return typename Self::allocator_type(access::storage_of(self).allocator);
    }

    template <class Self>
    self_element_t<Self>& operator[](this Self&& self, std::size_t index) noexcept {
        return self.data()[index];
    }

    template <class Self>
    self_element_t<Self>& at(this Self&& self, std::size_t index) {
        return self.data()[access::storage_of(self).template check_index<self_value_t<Self>>(index)];
    }

    template <class Self>
    self_element_t<Self>& front(this Self&& self) noexcept {
        return self.data()[0];
    }

    template <class Self>
    self_element_t<Self>& back(this Self&& self) noexcept {
        return self.data()[self.size() - 1];
    }

    template <class Self>
    self_element_t<Self>* data(this Self&& self) noexcept {
        return access::storage_of(self).template data<self_element_t<Self>>();
    }

    template <class Self>
    std::size_t size(this Self const& self) noexcept {
        return access::storage_of(self).template size<self_value_t<Self>>();
    }

    template <class Self>
    std::size_t size_bytes(this Self const& self) noexcept {
        return self.size() * sizeof(self_value_t<Self>);
    }

    template <class Self>
    bool empty(this Self const& self) noexcept {
        return access::storage_of(self).bytes == 0;
    }

    template <class Self>
    std::size_t max_size(this Self const& self) noexcept {
        return access::storage_of(self).template max_size<self_value_t<Self>>();
    }

    template <class Self>
    self_element_t<Self>* begin(this Self&& self) noexcept {
        return self.data();
    }

    template <class Self>
    self_element_t<Self>* end(this Self&& self) noexcept {
        return self.data() + self.size();
    }

    template <class Self>
    self_const_iterator_t<Self> cbegin(this Self const& self) noexcept {
        return self.begin();
    }

    template <class Self>
    self_const_iterator_t<Self> cend(this Self const& self) noexcept {
        return self.end();
    }

    template <class Self>
    std::reverse_iterator<self_element_t<Self>*> rbegin(this Self&& self) noexcept {
        return std::reverse_iterator(self.end());
    }

    template <class Self>
    std::reverse_iterator<self_element_t<Self>*> rend(this Self&& self) noexcept {
        return std::reverse_iterator(self.begin());
    }

    template <class Self>
    std::reverse_iterator<self_const_iterator_t<Self>> crbegin(this Self const& self) noexcept {
        return std::reverse_iterator(self.cend());
    }

    template <class Self>
    std::reverse_iterator<self_const_iterator_t<Self>> crend(this Self const& self) noexcept {
        return std::reverse_iterator(self.cbegin());
    }

    template <writable_self Self>
    void resize(this Self&& self, std::size_t count) {
        access::storage_of(self).template resize<self_value_t<Self>>(count);
    }

    template <writable_self Self>
    void resize(this Self&& self, std::size_t count, self_value_t<Self> const& value) {
        access::storage_of(self).template resize<self_value_t<Self>>(count, value);
    }

    template <writable_self Self>
    void assign(this Self&& self, std::size_t count, self_value_t<Self> const& value) {
        access::storage_of(self).template assign<self_value_t<Self>>(count, value);
    }

    template <writable_self Self, class R>
        requires source_range<R, self_value_t<Self>, typename std::remove_cvref_t<Self>::tag_type>
    void assign_range(this Self&& self, R&& range) {
        if constexpr (matching_span<std::remove_cvref_t<R>, self_value_t<Self>>) {
            access::storage_of(self).template assign_overlapping<self_value_t<Self>>(range.data(),
                                                                                     range.size());
        } else {
            access::storage_of(self).template assign_range<self_value_t<Self>>(range);
        }
    }

    template <writable_self Self>
    void fill(this Self&& self, self_value_t<Self> const& value) {
        std::fill(self.begin(), self.end(), value);
    }

    template <writable_self Self>
    void clear(this Self&& self) noexcept {
        access::storage_of(self).reset();
    }
};

template <class B>
concept boolean_testable = std::convertible_to<B, bool> && requires(B&& b) {
    { !std::forward<B>(b) } -> std::convertible_to<bool>;
};

template <class A, class B>
concept comparable_elements =
    requires(typename A::value_type const& a, typename B::value_type const& b) {
        { a == b } -> boolean_testable;
    };

} // namespace detail::flexarray

template <class T, class Tag = void, class Allocator = aligned_allocator<T>>
    requires detail::flexarray::element<T> && type_agnostic_allocator<Allocator> &&
             std::same_as<typename Allocator::value_type, T>
class flexarray : public detail::flexarray::storage_array_base {
    using byte_allocator = std::allocator_traits<Allocator>::template rebind_alloc<std::byte>;
    using byte_traits = std::allocator_traits<byte_allocator>;
    using storage_type = detail::flexarray::storage<byte_allocator>;

    friend detail::flexarray::access;

public:
    using value_type = T;
    using tag_type = Tag;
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

    flexarray() = default;

    explicit flexarray(Allocator const& allocator) noexcept
        : storage_{.allocator = byte_allocator(allocator)} {}

    explicit flexarray(size_type count, Allocator const& allocator = Allocator())
        : flexarray(allocator) {
        resize(count);
    }

    flexarray(size_type count, T const& value, Allocator const& allocator = Allocator())
        : flexarray(count, allocator) {
        std::fill_n(data(), count, value);
    }

    flexarray(flexarray const& other)
        : flexarray(other, std::allocator_traits<Allocator>::select_on_container_copy_construction(
                              other.get_allocator())) {}

    flexarray(flexarray const& other, std::type_identity_t<Allocator> const& allocator)
        : flexarray(allocator) {
        copy_from(other.storage_);
    }

    flexarray(flexarray&& other) noexcept : storage_{.allocator = std::move(other.storage_.allocator)} {
        storage_.take(other.storage_);
    }

    flexarray(flexarray&& other, std::type_identity_t<Allocator> const& allocator)
        : flexarray(allocator) {
        if (storage_.allocator == other.storage_.allocator) {
            storage_.take(other.storage_);
        } else {
            copy_from(other.storage_);
        }
    }

    template <detail::flexarray::source_range<T, Tag> R>
    flexarray(std::from_range_t, R&& range, Allocator const& allocator = Allocator())
        : flexarray(allocator) {
        assign_range(std::forward<R>(range));
    }

    ~flexarray() { storage_.release(); }

    flexarray& operator=(flexarray const& other) {
        copy_assign_storage(other.storage_);
        return *this;
    }

    flexarray& operator=(flexarray&& other) noexcept(transfers_from<storage_type>) {
        move_assign_storage(other.storage_);
        return *this;
    }

    template <class U, class SourceTag, class SourceAllocator>
        requires std::same_as<T, std::byte>
    void assign_storage(flexarray<U, SourceTag, SourceAllocator> const& source) {
        copy_assign_storage(detail::flexarray::access::storage_of(source));
    }

    template <class U, class SourceTag, class SourceAllocator>
        requires std::same_as<T, std::byte>
    void assign_storage(flexarray<U, SourceTag, SourceAllocator>&& source) noexcept(
        transfers_from<detail::flexarray::storage_for<SourceAllocator>>) {
        move_assign_storage(detail::flexarray::access::storage_of(source));
    }

    void swap(flexarray& other) noexcept {
        using std::swap;
        swap(storage_.handle, other.storage_.handle);
        swap(storage_.bytes, other.storage_.bytes);
        if constexpr (byte_traits::propagate_on_container_swap::value) {
            swap(storage_.allocator, other.storage_.allocator);
        }
    }

    friend void swap(flexarray& a, flexarray& b) noexcept { a.swap(b); }

private:
    flexarray(detail::flexarray::adopt_t, storage_type& source) noexcept
        : storage_{.allocator = source.allocator} {
        storage_.take(source);
    }

    storage_type& storage() noexcept { return storage_; }
    storage_type const& storage() const noexcept { return storage_; }

    template <class Source>
    static constexpr bool transfers_from =
        std::same_as<Source, storage_type> &&
        (byte_traits::propagate_on_container_move_assignment::value ||
         byte_traits::is_always_equal::value);

    template <class Source>
    bool is_own_storage(Source const& source) const noexcept {
        return static_cast<void const*>(&source) == static_cast<void const*>(&storage_);
    }

    template <class Source>
    void copy_from(Source const& source) {
        storage_.template assign_elements<T>(source.address(), source.template size<T>());
    }

    template <class Source>
    void copy_assign_storage(Source const& source) {
        if (is_own_storage(source)) {
            return;
        }
        if constexpr (std::same_as<Source, storage_type> &&
                      byte_traits::propagate_on_container_copy_assignment::value) {
            if (storage_.allocator != source.allocator) {
                storage_type staged{.allocator = source.allocator};
                staged.template assign_elements<T>(source.address(), source.template size<T>());
                storage_.take_with_allocator(staged);
                return;
            }
            copy_from(source);
            storage_.allocator = source.allocator;
        } else {
            copy_from(source);
        }
    }

    template <class Source>
    void move_assign_storage(Source& source) noexcept(transfers_from<Source>) {
        if (is_own_storage(source)) {
            return;
        }
        if constexpr (!std::same_as<Source, storage_type>) {
            copy_from(source);
        } else if constexpr (byte_traits::propagate_on_container_move_assignment::value) {
            storage_.take_with_allocator(source);
        } else if (byte_traits::is_always_equal::value || storage_.allocator == source.allocator) {
            storage_.take(source);
        } else {
            copy_from(source);
        }
    }

    storage_type storage_;
};

template <class T, class Tag = void, class Allocator = aligned_allocator<std::remove_const_t<T>>>
    requires detail::flexarray::element<std::remove_const_t<T>> &&
             type_agnostic_allocator<Allocator> &&
             std::same_as<typename Allocator::value_type, std::remove_const_t<T>>
class flexarray_ref : public detail::flexarray::storage_array_base {
    using byte_allocator = std::allocator_traits<Allocator>::template rebind_alloc<std::byte>;
    using storage_type =
        std::conditional_t<std::is_const_v<T>, detail::flexarray::storage<byte_allocator> const,
                           detail::flexarray::storage<byte_allocator>>;
    using owner_type = bq::flexarray<std::remove_const_t<T>, Tag, Allocator>;

    friend detail::flexarray::access;

public:
    using element_type = T;
    using value_type = std::remove_const_t<T>;
    using tag_type = Tag;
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

    flexarray_ref(owner_type& owner) noexcept
        : storage_(&detail::flexarray::access::storage_of(owner)) {}

    flexarray_ref(owner_type const& owner) noexcept
        requires std::is_const_v<T>
        : storage_(&detail::flexarray::access::storage_of(owner)) {}

    flexarray_ref(owner_type&&) = delete;
    flexarray_ref(owner_type const&&) = delete;

    flexarray_ref& operator=(owner_type&) = delete;
    flexarray_ref& operator=(owner_type const&) = delete;
    flexarray_ref& operator=(owner_type&&) = delete;
    flexarray_ref& operator=(owner_type const&&) = delete;

    template <class U>
        requires std::is_const_v<T> && std::same_as<U, value_type>
    flexarray_ref(flexarray_ref<U, Tag, Allocator> other) noexcept
        : storage_(&detail::flexarray::access::storage_of(other)) {}

    owner_type extract() const noexcept
        requires(!std::is_const_v<T>)
    {
        storage_->template start_element_lifetimes<value_type>();
        return detail::flexarray::access::adopt<owner_type>(*storage_);
    }

private:
    flexarray_ref(detail::flexarray::bind_t, storage_type& storage) noexcept : storage_(&storage) {}

    storage_type& storage() const noexcept { return *storage_; }

    storage_type* storage_;
};

template <class T, class Tag = void>
    requires detail::flexarray::element<std::remove_const_t<T>>
class flexarray_view {
public:
    using element_type = T;
    using value_type = std::remove_const_t<T>;
    using tag_type = Tag;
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

    flexarray_view() = default;

    explicit flexarray_view(T* data, size_type count) noexcept : data_(data), size_(count) {}

    template <detail::flexarray::borrowable_range<T, Tag> R>
        requires(!std::same_as<std::remove_cvref_t<R>, flexarray_view>) &&
                    (!detail::flexarray::implicitly_viewable<R, T, Tag>)
    explicit flexarray_view(R&& range) noexcept(noexcept(std::ranges::data(range)) &&
                                                noexcept(std::ranges::size(range)))
        : data_(std::ranges::data(range)), size_(std::ranges::size(range)) {}

    template <class Source>
        requires(!std::same_as<std::remove_cvref_t<Source>, flexarray_view>) &&
                    detail::flexarray::implicitly_viewable<Source, T, Tag>
    flexarray_view(Source&& source) noexcept : data_(source.data()), size_(source.size()) {}

    T* data() const noexcept { return data_; }
    size_type size() const noexcept { return size_; }
    size_type size_bytes() const noexcept { return size_ * sizeof(T); }
    bool empty() const noexcept { return size_ == 0; }

    reference operator[](size_type index) const noexcept { return data_[index]; }

    reference at(size_type index) const {
        if (index >= size_) {
            throw std::out_of_range("bq::flexarray_view: index out of range");
        }
        return data_[index];
    }

    reference front() const noexcept { return data_[0]; }
    reference back() const noexcept { return data_[size_ - 1]; }

    flexarray_view first(size_type count) const noexcept { return flexarray_view(data_, count); }

    flexarray_view last(size_type count) const noexcept {
        return flexarray_view(data_ + (size_ - count), count);
    }

    flexarray_view subspan(size_type offset, size_type count = std::dynamic_extent) const noexcept {
        return flexarray_view(data_ + offset, count == std::dynamic_extent ? size_ - offset : count);
    }

    iterator begin() const noexcept { return data_; }
    iterator end() const noexcept { return data_ + size_; }
    const_iterator cbegin() const noexcept { return begin(); }
    const_iterator cend() const noexcept { return end(); }
    reverse_iterator rbegin() const noexcept { return reverse_iterator(end()); }
    reverse_iterator rend() const noexcept { return reverse_iterator(begin()); }
    const_reverse_iterator crbegin() const noexcept { return const_reverse_iterator(cend()); }
    const_reverse_iterator crend() const noexcept { return const_reverse_iterator(cbegin()); }

private:
    T* data_ = nullptr;
    size_type size_ = 0;
};

namespace detail::flexarray {

template <class T, class Tag, class Allocator>
constexpr bool is_owner<bq::flexarray<T, Tag, Allocator>> = true;

template <class T, class Tag, class Allocator>
constexpr bool is_ref<flexarray_ref<T, Tag, Allocator>> = true;

template <class T, class Tag>
constexpr bool is_view<flexarray_view<T, Tag>> = true;

template <class A, class B>
concept same_tag_flexarrays =
    any_flexarray<A> && any_flexarray<B> && std::same_as<typename A::tag_type, typename B::tag_type>;

template <class R>
using range_element_t = std::remove_reference_t<std::ranges::range_reference_t<R>>;

template <class R>
concept deducible_range = !any_flexarray<std::remove_cvref_t<R>> &&
                          std::ranges::contiguous_range<R> && std::ranges::sized_range<R> &&
                          (std::ranges::borrowed_range<R> || std::is_lvalue_reference_v<R>) &&
                          element<std::remove_const_t<range_element_t<R>>>;

} // namespace detail::flexarray

template <class Source>
    requires detail::flexarray::borrowable_source<Source>
flexarray_view(Source&&) -> flexarray_view<detail::flexarray::source_element_t<Source>,
                                           typename std::remove_cvref_t<Source>::tag_type>;

template <detail::flexarray::deducible_range R>
flexarray_view(R&&) -> flexarray_view<detail::flexarray::range_element_t<R>>;

template <class T, class Tag, class Allocator>
flexarray_ref(bq::flexarray<T, Tag, Allocator>&) -> flexarray_ref<T, Tag, Allocator>;

template <class T, class Tag, class Allocator>
flexarray_ref(bq::flexarray<T, Tag, Allocator> const&) -> flexarray_ref<T const, Tag, Allocator>;

template <class A, class B>
    requires detail::flexarray::same_tag_flexarrays<A, B> &&
             detail::flexarray::comparable_elements<A, B>
bool operator==(A const& a, B const& b) {
    return std::ranges::equal(a, b, [](auto const& x, auto const& y) { return x == y; });
}

namespace detail::flexarray {

template <class U>
std::expected<std::size_t, flexarray_cast_failure> retyped_size(std::size_t bytes) noexcept {
    if (bytes % sizeof(U) != 0) {
        return std::unexpected(flexarray_cast_failure{flexarray_cast_errc::incompatible_size});
    }
    return bytes / sizeof(U);
}

template <class U>
bool aligned_for(void const* data) noexcept {
    return reinterpret_cast<std::uintptr_t>(data) % alignof(U) == 0;
}

template <class U>
std::expected<std::size_t, flexarray_cast_failure> retyped_count(void const* data,
                                                                std::size_t bytes) noexcept {
    auto count = retyped_size<U>(bytes);
    if (count && *count != 0 && !aligned_for<U>(data)) {
        return std::unexpected(flexarray_cast_failure{flexarray_cast_errc::insufficient_alignment});
    }
    return count;
}

template <class U, class S>
U* retyped_data(S* data, std::size_t count) noexcept {
    if (count != 0) {
        return typed_pointer<U>(data);
    }
    return aligned_for<U>(data) ? reinterpret_cast<U*>(data) : nullptr;
}

template <class U, class Source>
concept keeps_constness = std::is_const_v<U> || !std::is_const_v<source_element_t<Source>>;

template <class Target, class Source>
concept view_cast = is_view<Target> && borrowable_source<Source> &&
                    keeps_constness<typename Target::element_type, Source>;

template <class Source>
using storage_t = std::remove_cvref_t<decltype(access::storage_of(std::declval<Source&>()))>;

template <class Target, class Source>
concept shares_storage = has_storage<Source> &&
                        std::same_as<storage_t<Source>, storage_for<typename Target::allocator_type>>;

template <class Target, class Source>
concept keeps_owner_granularity =
    std::is_const_v<typename Target::element_type> ||
    sizeof(typename Target::value_type) %
            sizeof(typename std::remove_cvref_t<Source>::value_type) ==
        0;

template <class Target, class Source>
concept ref_cast = is_ref<Target> && borrowable_source<Source> &&
                   keeps_constness<typename Target::element_type, Source> &&
                   shares_storage<Target, Source> && keeps_owner_granularity<Target, Source>;

template <class Target, class Source>
concept transfer_cast =
    is_owner<Target> && is_owner<std::remove_cvref_t<Source>> && !std::is_reference_v<Source> &&
    !std::is_const_v<Source> && shares_storage<Target, Source>;

template <class Target, class Source>
concept copy_cast =
    is_owner<Target> && any_flexarray<std::remove_cvref_t<Source>> && !transfer_cast<Target, Source>;

template <class Source>
std::size_t byte_size(Source& source) noexcept {
    if constexpr (has_storage<Source>) {
        return access::storage_of(source).bytes;
    } else {
        return source.size_bytes();
    }
}

template <class Target, class Source>
    requires transfer_cast<Target, Source>
std::expected<Target, flexarray_cast_failure> checked_cast(Source&& source) {
    using U = Target::value_type;
    auto& storage = access::storage_of(source);
    return retyped_count<U>(storage.address(), byte_size(source)).transform([&](std::size_t) {
        storage.template start_element_lifetimes<U>();
        return access::adopt<Target>(storage);
    });
}

template <class Source>
auto* borrowed_address(Source& source) noexcept {
    if constexpr (has_storage<Source>) {
        return access::storage_of(source).address();
    } else {
        return source.data();
    }
}

template <class Target, class Source>
Target::allocator_type cast_allocator(Source& source) {
    if constexpr (shares_storage<Target, Source&>) {
        return typename Target::allocator_type(access::storage_of(source).allocator);
    } else {
        return {};
    }
}

template <class Target, class Source>
    requires copy_cast<Target, Source>
std::expected<Target, flexarray_cast_failure> checked_cast(Source&& source) {
    auto const bytes = byte_size(source);
    return retyped_size<typename Target::value_type>(bytes).transform([&](std::size_t count) {
        Target target(count, cast_allocator<Target>(source));
        if (bytes != 0) {
            std::memcpy(target.data(), borrowed_address(source), bytes);
        }
        return target;
    });
}

template <class Target, class Source>
    requires ref_cast<Target, Source>
std::expected<Target, flexarray_cast_failure> checked_cast(Source&& source) {
    auto& storage = access::storage_of(source);
    return retyped_count<typename Target::value_type>(storage.address(), byte_size(source))
        .transform([&](std::size_t) { return access::bind<Target>(storage); });
}

template <class Target, class Source>
    requires view_cast<Target, Source>
std::expected<Target, flexarray_cast_failure> checked_cast(Source&& source) {
    using U = Target::element_type;
    auto* data = borrowed_address(source);
    return retyped_count<U>(data, byte_size(source)).transform([&](std::size_t count) {
        return Target(retyped_data<U>(data, count), count);
    });
}

} // namespace detail::flexarray

template <class Target, class Source>
    requires requires(Source&& source) {
        detail::flexarray::checked_cast<Target>(std::forward<Source>(source));
    }
Target flexarray_cast(Source&& source) {
    auto result = detail::flexarray::checked_cast<Target>(std::forward<Source>(source));
    if (!result) {
        throw flexarray_cast_error(result.error());
    }
    return *std::move(result);
}

namespace pmr {

template <class T, class Tag = void>
using flexarray = bq::flexarray<T, Tag, aligned_allocator<T>>;

template <class T, class Tag = void>
using flexarray_ref = bq::flexarray_ref<T, Tag, aligned_allocator<std::remove_const_t<T>>>;

} // namespace pmr

} // namespace bq

template <class T, class Tag>
constexpr bool std::ranges::enable_borrowed_range<bq::flexarray_view<T, Tag>> = true;

template <class T, class Tag, class Allocator>
constexpr bool std::ranges::enable_borrowed_range<bq::flexarray_ref<T, Tag, Allocator>> = true;

template <class T, class Tag>
constexpr bool std::ranges::enable_view<bq::flexarray_view<T, Tag>> = true;
