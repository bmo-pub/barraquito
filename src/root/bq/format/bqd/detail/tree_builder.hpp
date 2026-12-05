#pragma once

#include <bq/format/detail/document.hpp>

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace bq::format::bqd::detail {

// Spec "Builders": the Children's `emplace_back` builds the Key and the child with the root's
// allocator for an allocator-aware Tree.
template <format::detail::document Tree>
class tree_builder {
public:
    explicit tree_builder(Tree& root) : entry_(&root) {}

    void payload(std::span<std::byte const> bytes) { entry_->payload().assign_range(bytes); }

    void open(std::size_t count) {
        entry_->children().reserve(count);
        open_marked();
    }

    void open_marked() { parents_.push_back(entry_); }

    void add(std::string_view key) {
        entry_ = &parents_.back()->children().emplace_back(key).second;
    }

    void close() { close_marked(); }

    void close_marked() {
        entry_ = parents_.back();
        parents_.pop_back();
    }

private:
    Tree* entry_;
    std::vector<Tree*> parents_;
};

} // namespace bq::format::bqd::detail
