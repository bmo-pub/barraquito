#pragma once

#include <bq/doc_view.hpp>
#include <bq/view_children.hpp>

#include <cstddef>
#include <cstring>
#include <memory>
#include <memory_resource>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

namespace bq::format::bqd::detail {

// Spec "Builders": counted levels are built in place in the arena; end-marked levels collect on
// a scratch stack and are copied into the arena at their end.
class view_builder {
    using node = doc_view_node;
    using access = bq::detail::view::children_access<node>;
    using value_type = access::value_type;

    static_assert(std::is_trivially_copy_constructible_v<value_type> &&
                  std::is_trivially_destructible_v<value_type>);

    // An Entry in the arena (or the root) has a stable address; one on the scratch stack does not.
    struct entry_ref {
        node* stable = nullptr;
        std::size_t scratch = 0;
    };

    struct level {
        entry_ref parent;
        value_type* data;
        std::size_t base;
        std::size_t size;
    };

public:
    view_builder(std::pmr::memory_resource& arena, std::pmr::memory_resource* upstream)
        : arena_(arena), scratch_(upstream), levels_(upstream) {}

    [[nodiscard]] node const& root() const noexcept { return root_; }

    void payload(std::span<std::byte const> bytes) {
        get(entry_).payload() = flexarray_view<std::byte const>(bytes.data(), bytes.size());
    }

    void open(std::size_t count) { levels_.push_back({entry_, allocate(count), 0, 0}); }

    void open_marked() { levels_.push_back({entry_, nullptr, scratch_.size(), 0}); }

    void add(std::string_view key) {
        auto& top = levels_.back();
        if (top.data != nullptr) {
            entry_ = {&std::construct_at(top.data + top.size++, key, node())->second, 0};
        } else {
            scratch_.emplace_back(key, node());
            entry_ = {nullptr, scratch_.size() - 1};
        }
    }

    void close() {
        auto const top = levels_.back();
        levels_.pop_back();
        finish(top, top.data);
    }

    void close_marked() {
        auto const top = levels_.back();
        levels_.pop_back();
        auto const size = scratch_.size() - top.base;
        auto* const data = allocate(size);
        if (size != 0) {
            std::memcpy(static_cast<void*>(data), scratch_.data() + top.base,
                        size * sizeof(value_type));
        }
        scratch_.resize(top.base);
        finish({top.parent, data, top.base, size}, data);
    }

private:
    value_type* allocate(std::size_t count) {
        if (count == 0) {
            return nullptr;
        }
        return static_cast<value_type*>(arena_.allocate(access::bytes(count), alignof(value_type)));
    }

    void finish(level const& done, value_type* data) {
        entry_ = done.parent;
        if (done.size != 0) {
            get(entry_).children() = access::close(data, done.size);
        }
    }

    node& get(entry_ref ref) noexcept {
        return ref.stable != nullptr ? *ref.stable : scratch_[ref.scratch].second;
    }

    std::pmr::memory_resource& arena_;
    node root_;
    entry_ref entry_{&root_, 0};
    std::pmr::vector<value_type> scratch_;
    std::pmr::vector<level> levels_;
};

} // namespace bq::format::bqd::detail
