#pragma once

#include <bq/allocator.hpp>
#include <bq/detail/config.hpp>

#include <algorithm>
#include <bit>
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
concept byte_like =
    std::same_as<std::remove_cv_t<T>, std::byte> ||
    std::same_as<std::remove_cv_t<T>, unsigned char> || std::same_as<std::remove_cv_t<T>, char>;

// A byte-like glvalue may access any storage, so it needs no new lifetimes. MSVC does not elide
// the `memmove` fallback: it would read and write every Payload once more before it is filled.
template <class T>
T* start_lifetimes(void* storage, std::size_t count) noexcept {
    if constexpr (byte_like<T>) {
        return static_cast<T*>(storage);
    } else {
#if defined(__cpp_lib_start_lifetime_as)
        return std::start_lifetime_as_array<T>(storage, count);
#else
        return std::launder(static_cast<T*>(std::memmove(storage, storage, count * sizeof(T))));
#endif
    }
}

template <class T, class S>
T* typed_pointer(S* address) noexcept {
    if constexpr (byte_like<T>) {
        return reinterpret_cast<T*>(address);
    } else {
        return std::launder(reinterpret_cast<T*>(address));
    }
}

template <class ByteAllocator>
class storage {
    using traits = std::allocator_traits<ByteAllocator>;
    using pointer = traits::pointer;

    static_assert(std::endian::native == std::endian::little ||
                  std::endian::native == std::endian::big);

    static constexpr bool little_endian = std::endian::native == std::endian::little;
    static constexpr std::size_t word_bits = std::numeric_limits<std::size_t>::digits;
    static constexpr unsigned size_shift = little_endian ? 0 : 1;
    static constexpr std::size_t heap_flag = little_endian ? std::size_t{1} << (word_bits - 1) : 1;
    static constexpr unsigned heap_mode =
        static_cast<unsigned>(little_endian ? heap_flag >> (word_bits - 8) : heap_flag);
    static constexpr bool trivial_handle = std::is_trivially_copyable_v<pointer>;

    static constexpr std::size_t alignment = std::max(alignof(pointer), alignof(std::size_t));
    static constexpr std::size_t extent =
        (sizeof(pointer) + sizeof(std::size_t) + alignment - 1) / alignment * alignment;
    static constexpr std::size_t inline_bytes = extent - 1;
    static constexpr std::size_t max_bytes = std::numeric_limits<std::size_t>::max() >> 1;

    static_assert(inline_bytes <= 0x7f);

    template <class T>
    static constexpr std::size_t inline_capacity =
        alignof(T) <= alignment ? inline_bytes / sizeof(T) : 0;

public:
    template <class Source>
    static constexpr bool transfers_from =
        std::same_as<Source, storage> &&
        (traits::propagate_on_container_move_assignment::value || traits::is_always_equal::value);

    storage() = default;

    explicit storage(ByteAllocator const& allocator) noexcept : allocator_(allocator) {}

    storage(storage&& source) noexcept : allocator_(std::move(source.allocator_)) {
        move_buffer_from(source);
    }

    storage& operator=(storage const&) = delete;
    storage& operator=(storage&&) = delete;

    ~storage() { reset(); }

    ByteAllocator const& allocator() const noexcept { return allocator_; }

    template <class T>
    T* data() const noexcept {
        return empty() ? nullptr : typed_pointer<T>(address());
    }

    std::byte* address() const noexcept {
        if (on_heap()) {
            return std::to_address(handle());
        }
        return empty() ? nullptr : const_cast<std::byte*>(buffer_);
    }

    std::size_t bytes() const noexcept {
        return on_heap() ? decode_heap(size_word()) : decode_inline(mode_byte());
    }

    bool empty() const noexcept { return mode_byte() == 0; }

    template <class T>
    std::size_t size() const noexcept {
        return bytes() / sizeof(T);
    }

    template <class T>
    std::size_t max_size() const noexcept {
        return std::min({static_cast<std::size_t>(traits::max_size(allocator_)),
                         static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()),
                         max_bytes}) /
               sizeof(T);
    }

    template <class U>
    bool keeps_alignment_for() const noexcept {
        if (on_heap()) {
            return reinterpret_cast<std::uintptr_t>(address()) % alignof(U) == 0;
        }
        return alignof(U) <= alignment;
    }

    storage extract() noexcept {
        storage extracted(allocator_);
        extracted.take(*this);
        return extracted;
    }

    void reset() noexcept {
        if (on_heap()) {
            auto const allocated_bytes = bytes();
            traits::deallocate(allocator_, take_handle(), allocated_bytes);
        } else {
            set_inline(0);
        }
    }

    template <class T, class Source>
    void copy_from(Source const& source) {
        assign_elements<T>(source.address(), source.template size<T>());
    }

    template <class T>
    void take_or_copy(storage& source) {
        if constexpr (traits::is_always_equal::value) {
            take(source);
        } else if (allocator_ == source.allocator_) {
            take(source);
        } else {
            copy_from<T>(source);
        }
    }

    template <class T, class Source>
    void copy_assign(Source const& source) {
        if (is_same_object(source)) {
            return;
        }
        if constexpr (std::same_as<Source, storage> &&
                      traits::propagate_on_container_copy_assignment::value) {
            if (allocator_ != source.allocator_) {
                storage staged(source.allocator_);
                staged.template copy_from<T>(source);
                take_with_allocator(staged);
                return;
            }
            copy_from<T>(source);
            allocator_ = source.allocator_;
        } else {
            copy_from<T>(source);
        }
    }

    template <class T, class Source>
    void move_assign(Source& source) noexcept(transfers_from<Source>) {
        if (is_same_object(source)) {
            return;
        }
        if constexpr (!std::same_as<Source, storage>) {
            copy_from<T>(source);
        } else if constexpr (traits::propagate_on_container_move_assignment::value) {
            take_with_allocator(source);
        } else {
            take_or_copy<T>(source);
        }
    }

    void swap(storage& other) noexcept {
        if (this != &other) {
            swap_buffers(other);
        }
        if constexpr (traits::propagate_on_container_swap::value) {
            using std::swap;
            swap(allocator_, other.allocator_);
        }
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

    template <class Source>
    bool is_same_object(Source const& source) const noexcept {
        return static_cast<void const*>(&source) == static_cast<void const*>(this);
    }

    void take(storage& source) noexcept {
        reset();
        move_buffer_from(source);
    }

    void take_with_allocator(storage& source) noexcept {
        take(source);
        allocator_ = std::move(source.allocator_);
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
        if constexpr (inline_capacity<T> != 0) {
            if (count <= inline_capacity<T>) {
                alignas(alignment) std::byte staged[inline_bytes]{};
                write(start_lifetimes<T>(staged, count));
                reset();
                start_lifetimes<T>(install_inline(staged, new_bytes), count);
                return;
            }
        }
        auto new_handle = traits::allocate(allocator_, new_bytes);
        try {
            write(start_lifetimes<T>(std::to_address(new_handle), count));
        } catch (...) {
            traits::deallocate(allocator_, new_handle, new_bytes);
            throw;
        }
        reset();
        install_heap(std::move(new_handle), new_bytes);
    }

    // Precondition: empty(); bytes <= inline_bytes.
    std::byte* install_inline(void const* source, std::size_t bytes) noexcept {
        std::memcpy(buffer_, source, bytes);
        set_inline(bytes);
        return buffer_;
    }

    // Precondition: empty().
    void install_heap(pointer heap_handle, std::size_t bytes) noexcept {
        if constexpr (trivial_handle) {
            std::memcpy(buffer_, &heap_handle, sizeof(heap_handle));
        } else {
            std::construct_at(reinterpret_cast<pointer*>(buffer_), std::move(heap_handle));
        }
        set_size_word(encode_heap(bytes));
    }

    // Precondition: empty().
    void move_buffer_from(storage& source) noexcept {
        if (source.on_heap()) {
            auto const source_bytes = source.bytes();
            install_heap(source.take_handle(), source_bytes);
        } else {
            std::memcpy(buffer_, source.buffer_, extent);
            source.set_inline(0);
        }
    }

    void swap_buffers(storage& other) noexcept {
        if (on_heap()) {
            auto const held_bytes = bytes();
            auto held = take_handle();
            move_buffer_from(other);
            other.install_heap(std::move(held), held_bytes);
        } else {
            alignas(alignment) std::byte staged[extent];
            std::memcpy(staged, buffer_, extent);
            set_inline(0);
            move_buffer_from(other);
            std::memcpy(other.buffer_, staged, extent);
        }
    }

    bool on_heap() const noexcept { return (mode_byte() & heap_mode) != 0; }

    pointer handle() const noexcept {
        if constexpr (trivial_handle) {
            pointer held;
            std::memcpy(&held, buffer_, sizeof(held));
            return held;
        } else {
            return *std::launder(reinterpret_cast<pointer const*>(buffer_));
        }
    }

    pointer take_handle() noexcept {
        auto taken = [this] {
            if constexpr (trivial_handle) {
                return handle();
            } else {
                auto* held = std::launder(reinterpret_cast<pointer*>(buffer_));
                pointer moved = std::move(*held);
                std::destroy_at(held);
                return moved;
            }
        }();
        set_inline(0);
        return taken;
    }

    void set_inline(std::size_t bytes) noexcept {
        buffer_[inline_bytes] = std::byte(static_cast<unsigned char>(encode_inline(bytes)));
    }

    unsigned mode_byte() const noexcept { return std::to_integer<unsigned>(buffer_[inline_bytes]); }

    std::size_t size_word() const noexcept {
        std::size_t word;
        std::memcpy(&word, buffer_ + extent - sizeof(word), sizeof(word));
        return word;
    }

    void set_size_word(std::size_t word) noexcept {
        std::memcpy(buffer_ + extent - sizeof(word), &word, sizeof(word));
    }

    static constexpr unsigned encode_inline(std::size_t bytes) noexcept {
        return static_cast<unsigned>(bytes << size_shift);
    }

    static constexpr std::size_t decode_inline(unsigned mode) noexcept {
        return mode >> size_shift;
    }

    static constexpr std::size_t encode_heap(std::size_t bytes) noexcept {
        return (bytes << size_shift) | heap_flag;
    }

    static constexpr std::size_t decode_heap(std::size_t word) noexcept {
        return (word & ~heap_flag) >> size_shift;
    }

    alignas(alignment) std::byte buffer_[extent]{};
    BQ_NO_UNIQUE_ADDRESS ByteAllocator allocator_;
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
        return Owner(adopt_t{}, source.extract());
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
                                                   is_owner<std::remove_cvref_t<Self>>,
                                               typename std::remove_cvref_t<Self>::const_reference,
                                               typename std::remove_cvref_t<Self>::reference>>;

template <class Self>
using self_const_iterator_t = std::remove_cvref_t<Self>::const_iterator;

template <class Self>
concept writable_self = !std::is_const_v<self_element_t<Self>>;

template <class T, class Tag>
class element_access {
public:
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

    template <class Self>
    self_element_t<Self>& operator[](this Self&& self, std::size_t index) noexcept {
        return self.data()[index];
    }

    template <class Self>
    self_element_t<Self>& at(this Self&& self, std::size_t index) {
        if (index >= self.size()) {
            throw std::out_of_range("bq::flexarray: index out of range");
        }
        return self.data()[index];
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
    std::size_t size_bytes(this Self const& self) noexcept {
        return self.size() * sizeof(self_value_t<Self>);
    }

    template <class Self>
    bool empty(this Self const& self) noexcept {
        return self.size() == 0;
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
};

template <class T, class Tag>
class storage_array_base : public element_access<T, Tag> {
public:
    template <class Self>
    Self::allocator_type get_allocator(this Self const& self) noexcept {
        return typename Self::allocator_type(access::storage_of(self).allocator());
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
    std::size_t max_size(this Self const& self) noexcept {
        return access::storage_of(self).template max_size<self_value_t<Self>>();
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

template <class T, class Tag = void>
    requires detail::flexarray::element<std::remove_const_t<T>>
class flexarray_view;

template <class T, class Tag = void, class Allocator = aligned_allocator<T>>
    requires detail::flexarray::element<T> && type_agnostic_allocator<Allocator> &&
             std::same_as<typename Allocator::value_type, T>
class flexarray : public detail::flexarray::storage_array_base<T, Tag> {
    using byte_allocator = std::allocator_traits<Allocator>::template rebind_alloc<std::byte>;
    using storage_type = detail::flexarray::storage<byte_allocator>;

    friend detail::flexarray::access;

public:
    using allocator_type = Allocator;

    flexarray() = default;

    explicit flexarray(Allocator const& allocator) noexcept : storage_(byte_allocator(allocator)) {}

    explicit flexarray(std::size_t count, Allocator const& allocator = Allocator())
        : flexarray(allocator) {
        this->resize(count);
    }

    flexarray(std::size_t count, T const& value, Allocator const& allocator = Allocator())
        : flexarray(count, allocator) {
        std::fill_n(this->data(), count, value);
    }

    flexarray(flexarray const& other)
        : flexarray(other, std::allocator_traits<Allocator>::select_on_container_copy_construction(
                               other.get_allocator())) {}

    flexarray(flexarray const& other, std::type_identity_t<Allocator> const& allocator)
        : flexarray(allocator) {
        storage_.template copy_from<T>(other.storage_);
    }

    explicit flexarray(flexarray_view<T const, Tag> source,
                       Allocator const& allocator = Allocator())
        : flexarray(allocator) {
        storage_.template assign_elements<T>(source.data(), source.size());
    }

    template <class OtherAllocator>
        requires(!std::same_as<OtherAllocator, Allocator>)
    explicit flexarray(flexarray<T, Tag, OtherAllocator> const& source,
                       Allocator const& allocator = Allocator())
        : flexarray(allocator) {
        storage_.template copy_from<T>(detail::flexarray::access::storage_of(source));
    }

    flexarray(flexarray&& other) noexcept = default;

    flexarray(flexarray&& other, std::type_identity_t<Allocator> const& allocator)
        : flexarray(allocator) {
        storage_.template take_or_copy<T>(other.storage_);
    }

    template <detail::flexarray::source_range<T, Tag> R>
    flexarray(std::from_range_t, R&& range, Allocator const& allocator = Allocator())
        : flexarray(allocator) {
        this->assign_range(std::forward<R>(range));
    }

    flexarray& operator=(flexarray const& other) {
        storage_.template copy_assign<T>(other.storage_);
        return *this;
    }

    flexarray&
    operator=(flexarray&& other) noexcept(storage_type::template transfers_from<storage_type>) {
        storage_.template move_assign<T>(other.storage_);
        return *this;
    }

    template <class U, class SourceTag, class SourceAllocator>
        requires std::same_as<T, std::byte>
    void assign_storage(flexarray<U, SourceTag, SourceAllocator> const& source) {
        storage_.template copy_assign<T>(detail::flexarray::access::storage_of(source));
    }

    template <class U, class SourceTag, class SourceAllocator>
        requires std::same_as<T, std::byte>
    void assign_storage(flexarray<U, SourceTag, SourceAllocator>&& source) noexcept(
        storage_type::template transfers_from<detail::flexarray::storage_for<SourceAllocator>>) {
        storage_.template move_assign<T>(detail::flexarray::access::storage_of(source));
    }

    void swap(flexarray& other) noexcept { storage_.swap(other.storage_); }

    friend void swap(flexarray& a, flexarray& b) noexcept { a.swap(b); }

private:
    flexarray(detail::flexarray::adopt_t, storage_type&& extracted) noexcept
        : storage_(std::move(extracted)) {}

    storage_type& storage() noexcept { return storage_; }
    storage_type const& storage() const noexcept { return storage_; }

    storage_type storage_;
};

template <class T, class Tag = void, class Allocator = aligned_allocator<std::remove_const_t<T>>>
    requires detail::flexarray::element<std::remove_const_t<T>> &&
             type_agnostic_allocator<Allocator> &&
             std::same_as<typename Allocator::value_type, std::remove_const_t<T>>
class flexarray_ref : public detail::flexarray::storage_array_base<T, Tag> {
    using byte_allocator = std::allocator_traits<Allocator>::template rebind_alloc<std::byte>;
    using storage_type =
        std::conditional_t<std::is_const_v<T>, detail::flexarray::storage<byte_allocator> const,
                           detail::flexarray::storage<byte_allocator>>;
    using owner_type = bq::flexarray<std::remove_const_t<T>, Tag, Allocator>;

    friend detail::flexarray::access;

public:
    using element_type = T;
    using allocator_type = Allocator;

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
        requires std::is_const_v<T> && std::same_as<U, std::remove_const_t<T>>
    flexarray_ref(flexarray_ref<U, Tag, Allocator> other) noexcept
        : storage_(&detail::flexarray::access::storage_of(other)) {}

    owner_type extract() const noexcept
        requires(!std::is_const_v<T>)
    {
        storage_->template start_element_lifetimes<T>();
        return detail::flexarray::access::adopt<owner_type>(*storage_);
    }

private:
    flexarray_ref(detail::flexarray::bind_t, storage_type& storage) noexcept : storage_(&storage) {}

    storage_type& storage() const noexcept { return *storage_; }

    storage_type* storage_;
};

template <class T, class Tag>
    requires detail::flexarray::element<std::remove_const_t<T>>
class flexarray_view : public detail::flexarray::element_access<T, Tag> {
public:
    using element_type = T;

    flexarray_view() = default;

    explicit flexarray_view(T* data, std::size_t count) noexcept : data_(data), size_(count) {}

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
    std::size_t size() const noexcept { return size_; }

    flexarray_view first(std::size_t count) const noexcept { return flexarray_view(data_, count); }

    flexarray_view last(std::size_t count) const noexcept {
        return flexarray_view(data_ + (size_ - count), count);
    }

    flexarray_view subspan(std::size_t offset,
                           std::size_t count = std::dynamic_extent) const noexcept {
        return flexarray_view(data_ + offset,
                              count == std::dynamic_extent ? size_ - offset : count);
    }

private:
    T* data_ = nullptr;
    std::size_t size_ = 0;
};

static_assert(sizeof(flexarray_view<int>) == sizeof(int*) + sizeof(std::size_t));

namespace detail::flexarray {

template <class T, class Tag, class Allocator>
constexpr bool is_owner<bq::flexarray<T, Tag, Allocator>> = true;

template <class T, class Tag, class Allocator>
constexpr bool is_ref<flexarray_ref<T, Tag, Allocator>> = true;

template <class T, class Tag>
constexpr bool is_view<flexarray_view<T, Tag>> = true;

template <class A, class B>
concept same_tag_flexarrays = any_flexarray<A> && any_flexarray<B> &&
                              std::same_as<typename A::tag_type, typename B::tag_type>;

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
std::expected<std::size_t, flexarray_cast_failure> retyped_count(bool aligned,
                                                                 std::size_t bytes) noexcept {
    auto count = retyped_size<U>(bytes);
    if (count && *count != 0 && !aligned) {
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
concept shares_storage =
    has_storage<Source> &&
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
concept copy_cast = is_owner<Target> && any_flexarray<std::remove_cvref_t<Source>> &&
                    !transfer_cast<Target, Source>;

template <class Source>
std::size_t byte_size(Source& source) noexcept {
    if constexpr (has_storage<Source>) {
        return access::storage_of(source).bytes();
    } else {
        return source.size_bytes();
    }
}

template <class Target, class Source>
    requires transfer_cast<Target, Source>
std::expected<Target, flexarray_cast_failure> checked_cast(Source&& source) {
    using U = Target::value_type;
    auto& storage = access::storage_of(source);
    return retyped_count<U>(storage.template keeps_alignment_for<U>(), byte_size(source))
        .transform([&](std::size_t) {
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
        return typename Target::allocator_type(access::storage_of(source).allocator());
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
    using U = Target::value_type;
    return retyped_count<U>(storage.template keeps_alignment_for<U>(), byte_size(source))
        .transform([&](std::size_t) { return access::bind<Target>(storage); });
}

template <class Target, class Source>
    requires view_cast<Target, Source>
std::expected<Target, flexarray_cast_failure> checked_cast(Source&& source) {
    using U = Target::element_type;
    auto* data = borrowed_address(source);
    return retyped_count<U>(aligned_for<U>(data), byte_size(source))
        .transform([&](std::size_t count) { return Target(retyped_data<U>(data, count), count); });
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

namespace pmr {

template <class T, class Tag, class Allocator>
inline constexpr bool releasable<bq::flexarray<T, Tag, Allocator>> =
    bq::detail::allocator::pmr_family<Allocator> && std::is_trivially_destructible_v<T>;

} // namespace pmr

} // namespace bq

template <class T, class Tag>
constexpr bool std::ranges::enable_borrowed_range<bq::flexarray_view<T, Tag>> = true;

template <class T, class Tag, class Allocator>
constexpr bool std::ranges::enable_borrowed_range<bq::flexarray_ref<T, Tag, Allocator>> = true;

template <class T, class Tag>
constexpr bool std::ranges::enable_view<bq::flexarray_view<T, Tag>> = true;
