#pragma once

#include <bq/assoc_tree.hpp>
#include <bq/tree.hpp>

#include <cstddef>
#include <iterator>
#include <map>
#include <memory_resource>
#include <string>
#include <vector>

namespace bq::test {

struct resource_call {
    std::size_t bytes;
    std::size_t alignment;

    friend bool operator==(resource_call const&, resource_call const&) = default;
};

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

inline std::string long_text(char c) {
    return std::string(64, c);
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

using list_tree = bq::tree<int>;

inline list_tree make_list_sample() {
    return list_tree(0, {list_tree(1), list_tree(2, {list_tree(21), list_tree(22)}), list_tree(3)});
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

template <class Resolve>
bool fails_with(Resolve resolve, std::size_t depth, bq::resolution_errc reason) {
    try {
        resolve();
    } catch (bq::resolution_error const& error) {
        return error.depth() == depth && error.reason() == reason;
    }
    return false;
}

} // namespace bq::test
