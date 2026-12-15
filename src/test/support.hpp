#pragma once

#include <bq/allocator.hpp>
#include <bq/codec.hpp>
#include <bq/compact_vector.hpp>
#include <bq/doc.hpp>
#include <bq/flexarray.hpp>
#include <bq/tree.hpp>

#include <boost/mpl/list.hpp>

#include <algorithm>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory_resource>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

namespace bq::test {

inline constexpr char const* non_decimal_number_texts[] = {"+1", " 1", "0x10", "1e", "-", "."};

// Counts calls to the global `operator new` and `operator delete` that `allocator.cpp` replaces.
struct operator_new_calls {
    std::size_t plain_new = 0;
    std::size_t aligned_new = 0;
    std::size_t plain_delete = 0;
    std::size_t aligned_delete = 0;
    std::size_t last_alignment = 0;

    friend bool operator==(operator_new_calls const&, operator_new_calls const&) = default;
};

extern thread_local operator_new_calls global_new_calls;

// Like `std::pmr::new_delete_resource()`, but its calls reach the replaced `operator new`.
// MSVC's resource lives in the STL DLL, which does not see the replacement.
class global_new_resource final : public std::pmr::memory_resource {
    static constexpr bool over_aligned(std::size_t alignment) noexcept {
        return alignment > __STDCPP_DEFAULT_NEW_ALIGNMENT__;
    }

    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        return over_aligned(alignment) ? ::operator new(bytes, std::align_val_t{alignment})
                                       : ::operator new(bytes);
    }

    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        if (over_aligned(alignment)) {
            ::operator delete(p, bytes, std::align_val_t{alignment});
        } else {
            ::operator delete(p, bytes);
        }
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }
};

inline std::pmr::memory_resource* global_new() noexcept {
    static global_new_resource resource;
    return &resource;
}

class new_calls_scope {
public:
    new_calls_scope() noexcept : before_(global_new_calls) {}

    operator_new_calls calls() const noexcept {
        return {global_new_calls.plain_new - before_.plain_new,
                global_new_calls.aligned_new - before_.aligned_new,
                global_new_calls.plain_delete - before_.plain_delete,
                global_new_calls.aligned_delete - before_.aligned_delete,
                global_new_calls.last_alignment};
    }

    std::size_t news() const noexcept {
        auto const counted = calls();
        return counted.plain_new + counted.aligned_new;
    }

private:
    operator_new_calls before_;
};

struct resource_call {
    std::size_t bytes;
    std::size_t alignment;

    friend bool operator==(resource_call const&, resource_call const&) = default;
};

constexpr std::size_t block_alignment(std::size_t bytes, std::size_t alignment = 64) {
    return bytes == 0 ? alignment : std::min(alignment, std::bit_floor(bytes));
}

constexpr resource_call block_call(std::size_t bytes, std::size_t alignment = 64) {
    return {bytes, block_alignment(bytes, alignment)};
}

class counting_resource : public std::pmr::memory_resource {
public:
    std::vector<resource_call> allocations;
    std::vector<resource_call> deallocations;

    std::size_t live() const noexcept { return allocations.size() - deallocations.size(); }

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        allocations.push_back({bytes, alignment});
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }

    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        deallocations.push_back({bytes, alignment});
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }
};

class switchable_resource : public std::pmr::memory_resource {
public:
    explicit switchable_resource(bool failing = false) noexcept : failing(failing) {}

    bool failing;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (failing) {
            throw std::bad_alloc();
        }
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }

    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }
};

class default_resource_scope {
public:
    explicit default_resource_scope(std::pmr::memory_resource* resource)
        : previous_(std::pmr::set_default_resource(resource)) {}

    default_resource_scope(default_resource_scope const&) = delete;
    default_resource_scope& operator=(default_resource_scope const&) = delete;

    ~default_resource_scope() { std::pmr::set_default_resource(previous_); }

private:
    std::pmr::memory_resource* previous_;
};

template <class T>
class misaligned_allocator {
public:
    using value_type = T;

    template <class U>
    struct rebind {
        using other = misaligned_allocator<U>;
    };

    misaligned_allocator() = default;

    template <class U>
    misaligned_allocator(misaligned_allocator<U> const&) noexcept {}

    T* allocate(std::size_t n) {
        auto* base = static_cast<std::byte*>(::operator new(n * sizeof(T) + 1));
        return reinterpret_cast<T*>(base + 1);
    }

    void deallocate(T* p, std::size_t) noexcept {
        ::operator delete(reinterpret_cast<std::byte*>(p) - 1);
    }

    template <class U>
    friend bool operator==(misaligned_allocator, misaligned_allocator<U>) noexcept {
        return true;
    }
};

inline std::string long_text(char c) {
    return std::string(64, c);
}

inline constexpr std::size_t inline_capacity_bytes = sizeof(void*) + sizeof(std::size_t) - 1;

template <class T>
inline constexpr std::size_t heap_count = inline_capacity_bytes / sizeof(T) + 1;

inline std::vector<int> counting_from(int first, std::size_t count) {
    std::vector<int> values(count);
    for (auto& value : values) {
        value = first++;
    }
    return values;
}

inline bool aligned_to(void const* address, std::size_t alignment) {
    return reinterpret_cast<std::uintptr_t>(address) % alignment == 0;
}

template <class Children, class... Args>
auto& add_child(Children& children, Args&&... args) {
    if constexpr (requires { children.emplace_back(std::forward<Args>(args)...); }) {
        return children.emplace_back(std::forward<Args>(args)...);
    } else if constexpr (requires { children.emplace_front(std::forward<Args>(args)...); }) {
        return children.emplace_front(std::forward<Args>(args)...);
    } else {
        auto key = std::to_string(std::distance(children.begin(), children.end()));
        return children.try_emplace(key.c_str(), std::forward<Args>(args)...).first->second;
    }
}

template <class Children>
std::size_t count(Children const& children) {
    return static_cast<std::size_t>(std::distance(children.begin(), children.end()));
}

template <class Children>
std::vector<std::string> keys_of(Children const& children) {
    std::vector<std::string> keys;
    for (auto const& [key, child] : children) {
        keys.push_back(key);
    }
    return keys;
}

struct no_default {
    explicit no_default(int) {}
};

using list_tree = bq::tree<int>;
using compact_list_tree = bq::tree<int, bq::compact_vector>;
using list_trees = std::tuple<list_tree, compact_list_tree>;

template <class Tree = list_tree>
Tree make_list_sample() {
    return Tree(0, {Tree(1), Tree(2, {Tree(21), Tree(22)}), Tree(3)});
}

template <class T>
using string_map = std::map<std::string, T>;

using map_tree = bq::tree<int, string_map>;

inline map_tree make_map_sample() {
    map_tree root(0);
    auto& net = root.children()["net"];
    net.payload() = 1;
    net.children()["timeout"].payload() = 30;
    root.children()["log"].payload() = 2;
    return root;
}

using config_tree = bq::assoc_tree<std::string, int>;

struct counted_key {
    int value;
    static inline int copies = 0;
    static inline int moves = 0;

    counted_key(int v) : value(v) {}

    counted_key(counted_key const& other) : value(other.value) { ++copies; }

    counted_key(counted_key&& other) noexcept : value(other.value) { ++moves; }

    counted_key& operator=(counted_key const&) = default;
    counted_key& operator=(counted_key&&) = default;

    friend bool operator==(counted_key const&, counted_key const&) = default;
};

struct counted_hash {
    std::size_t operator()(counted_key const& key) const noexcept {
        return static_cast<std::size_t>(key.value);
    }
};

using counted_tree = bq::assoc_tree<counted_key, int, counted_hash>;

inline counted_tree make_counted_sample() {
    counted_tree root(0);
    root.children().emplace_back(counted_key(1), counted_tree(7));
    root.children().emplace_back(counted_key(2), counted_tree(8));
    return root;
}

int copies_during(auto action) {
    counted_key::copies = 0;
    action();
    return counted_key::copies;
}

template <class Tree, class Payload>
concept tree_of = std::same_as<typename std::remove_cvref_t<Tree>::payload_type, Payload>;

template <class Tree, class T, class... Args>
concept readable_as = requires(Tree&& tree, Args&&... args) {
    std::forward<Tree>(tree).template as<T>(std::forward<Args>(args)...);
};

template <class Tree, class T, class... Path>
constexpr bool readable_under_no_policy =
    !readable_as<Tree, T, Path...> && !readable_as<Tree, T, Path..., std::nullopt_t> &&
    !readable_as<Tree, T, Path..., T> && !readable_as<Tree, T, Path..., std::nullptr_t>;

template <class Tree, class... Args>
concept writable = requires(Tree&& tree, Args&&... args) {
    std::forward<Tree>(tree).put(std::forward<Args>(args)...);
};

inline auto has_reason(bq::conversion_reason reason) {
    return [reason](bq::conversion_error const& error) { return error.reason() == reason; };
}

template <class Tag>
using byte_tree = bq::tree<bq::flexarray<std::byte, Tag>>;

template <class Tag>
using pmr_byte_tree = bq::tree<bq::pmr::flexarray<std::byte, Tag>>;

template <class Tag>
pmr_byte_tree<Tag> on_resource(std::pmr::memory_resource& resource) {
    return pmr_byte_tree<Tag>(
        bq::pmr::flexarray<std::byte, Tag>(bq::pmr::aligned_allocator<std::byte>(&resource)));
}

struct sensor_blob {};
using payload_tags = boost::mpl::list<void, sensor_blob>;

template <class Resolve>
bool fails_with(Resolve resolve, std::size_t depth, bq::resolution_errc reason) {
    try {
        resolve();
    } catch (bq::resolution_error const& error) {
        return error.depth() == depth && error.reason() == reason;
    }
    return false;
}

template <class Merge>
bool fails_with(Merge merge, std::size_t depth, bq::merge_errc reason) {
    try {
        merge();
    } catch (bq::merge_error const& error) {
        return error.depth() == depth && error.reason() == reason;
    }
    return false;
}

template <class T>
struct input_only_end {
    T const* end;
};

template <class T>
class basic_input_only_iterator {
public:
    using value_type = T;
    using difference_type = std::ptrdiff_t;

    basic_input_only_iterator() = default;
    explicit basic_input_only_iterator(T const* at) : at_(at) {}

    T operator*() const { return *at_; }

    basic_input_only_iterator& operator++() {
        ++at_;
        return *this;
    }

    void operator++(int) { ++at_; }

    friend bool operator==(basic_input_only_iterator const& it, input_only_end<T> end) {
        return it.at_ == end.end;
    }

private:
    T const* at_ = nullptr;
};

using input_only_iterator = basic_input_only_iterator<char>;

static_assert(std::input_iterator<input_only_iterator>);
static_assert(!std::forward_iterator<input_only_iterator>);

inline auto input_only(std::string_view text) {
    return std::ranges::subrange(input_only_iterator(text.data()),
                                 input_only_end<char>{text.data() + text.size()});
}

inline auto input_only(std::span<std::byte const> bytes) {
    return std::ranges::subrange(basic_input_only_iterator<std::byte>(bytes.data()),
                                 input_only_end<std::byte>{bytes.data() + bytes.size()});
}

} // namespace bq::test

template <class T>
struct bq::allocator_traits<bq::test::misaligned_allocator<T>>
    : std::allocator_traits<bq::test::misaligned_allocator<T>> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = 1;

    template <class U>
    static U* rebind_pointer(T* p) noexcept {
        return reinterpret_cast<U*>(p);
    }
};
