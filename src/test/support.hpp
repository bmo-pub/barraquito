#pragma once

#include <bq/assoc_tree.hpp>
#include <bq/tree.hpp>

#include <cstddef>
#include <iterator>
#include <map>
#include <memory_resource>
#include <string>

namespace bq::test {

class counting_resource : public std::pmr::memory_resource {
public:
    std::size_t allocations = 0;
    std::size_t live = 0;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        ++allocations;
        ++live;
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }

    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        --live;
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }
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

using config_tree = bq::assoc_tree<int, std::string>;

template <class Resolve>
bool fails_with(Resolve resolve, std::size_t depth, bq::path_reason reason) {
    try {
        resolve();
    } catch (bq::path_error const& error) {
        return error.depth() == depth && error.reason() == reason;
    }
    return false;
}

} // namespace bq::test
